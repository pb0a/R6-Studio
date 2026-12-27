#include "core/utilities/FileUtil.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace r6::fileutil {

QString sha256Hex(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool readAll(const QString &path, QByteArray *out, QString *error, qint64 maxSize)
{
    QFileInfo info(path);
    if (!info.exists()) {
        if (error) *error = QStringLiteral("File does not exist: %1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    if (!info.isFile()) {
        if (error) *error = QStringLiteral("Not a regular file: %1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    if (info.size() > maxSize) {
        if (error) *error = QStringLiteral("File is too large (%1) to be a Siege configuration file.").arg(humanSize(info.size()));
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
        return false;
    }
    *out = f.readAll();
    return true;
}

bool writeAtomic(const QString &path, const QByteArray &data, QString *error)
{
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Cannot open for writing: %1").arg(f.errorString());
        return false;
    }
    if (f.write(data) != data.size()) {
        if (error) *error = QStringLiteral("Write failed: %1").arg(f.errorString());
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) {
        if (error) *error = QStringLiteral("Could not replace the file: %1").arg(f.errorString());
        return false;
    }
    return true;
}

ControlledFolderAccess controlledFolderAccess()
{
#ifdef Q_OS_WIN
    // Group policy wins over the local setting. 0 = off, 1 = block, 2 = audit only (others: block variants).
    static const QStringList keys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Policies\\Microsoft\\Windows Defender\\Windows Defender Exploit Guard\\Controlled Folder Access"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Defender\\Windows Defender Exploit Guard\\Controlled Folder Access")};
    for (const QString &key : keys) {
        QSettings reg(key, QSettings::NativeFormat);
        const QVariant v = reg.value(QStringLiteral("EnableControlledFolderAccess"));
        if (!v.isValid())
            continue;
        switch (v.toInt()) {
        case 0: return ControlledFolderAccess::Off;
        case 2: return ControlledFolderAccess::Audit;
        default: return ControlledFolderAccess::Block;
        }
    }
    return ControlledFolderAccess::Unknown;
#else
    return ControlledFolderAccess::Off;
#endif
}

QString explainWriteError(const QString &path, unsigned long code, ControlledFolderAccess cfa)
{
    const QString file = QDir::toNativeSeparators(path);
    const QString folder = QDir::toNativeSeparators(QFileInfo(path).absolutePath());
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString system;
#ifdef Q_OS_WIN
    wchar_t *buf = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, DWORD(code), 0,
                                   reinterpret_cast<wchar_t *>(&buf), 0, nullptr);
    if (n && buf)
        system = QString::fromWCharArray(buf, int(n)).trimmed();
    while (system.endsWith(QLatin1Char('.')))
        system.chop(1);
    if (buf)
        LocalFree(buf);
    switch (code) {
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_USER_MAPPED_FILE:
        return QStringLiteral("%1 is in use. Close Siege and Ubisoft Connect, then try again.")
            .arg(file);
    case ERROR_ACCESS_DENIED:
        if (cfa == ControlledFolderAccess::Block)
            return QStringLiteral("Windows Security blocked the change to %1. Open Windows Security > Virus & threat protection > Manage ransomware "
                                  "protection > Allow an app through Controlled folder access, and add %2.")
                .arg(folder, exe);
        if (isReadOnly(path))
            return QStringLiteral("%1 is read-only. Tick \"Allow read-only files\" to change it.")
                .arg(file);
        return QStringLiteral("Windows does not let R6 Studio change files in %1 (%2). Check the folder's permissions, or allow %3 in Windows Security "
                              "under Ransomware protection.")
            .arg(folder, system.isEmpty() ? QStringLiteral("access denied") : system, exe);
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return QStringLiteral("The drive that holds %1 is full.").arg(file);
    case ERROR_WRITE_PROTECT:
        return QStringLiteral("The drive that holds %1 is write-protected.").arg(file);
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return QStringLiteral("%1 is gone. Scan again.").arg(file);
    default:
        break;
    }
#endif
    return QStringLiteral("Windows could not write %1: %2 (error %3).")
        .arg(file, system.isEmpty() ? QStringLiteral("unknown error") : system)
        .arg(code);
}

bool checkWritable(const QString &path, QString *explanation, bool ignoreReadOnly)
{
#ifdef Q_OS_WIN
    const std::wstring native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    auto failWith = [&](DWORD code) {
        if (explanation)
            *explanation = explainWriteError(path, code, code == ERROR_ACCESS_DENIED ? controlledFolderAccess() : ControlledFolderAccess::Unknown);
        return false;
    };
    // a) The file itself: write + delete (replace) access, failing if another program holds it open for writing.
    if (!(ignoreReadOnly && isReadOnly(path))) {
        HANDLE h = CreateFileW(native.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return failWith(GetLastError());
        CloseHandle(h); // opened without truncation: nothing was changed
    }
    // b) The folder: a temporary file (deleted on close) like the one used for the atomic write.
    const QString dir = QDir::toNativeSeparators(QFileInfo(path).absolutePath());
    const std::wstring probe = (dir + QStringLiteral("\\.r6studio-write-check-%1.tmp").arg(GetCurrentProcessId())).toStdWString();
    HANDLE t = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (t == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err != ERROR_FILE_EXISTS)
            return failWith(err);
    } else {
        CloseHandle(t);
    }
    return true;
#else
    if (QFileInfo(path).isWritable() || ignoreReadOnly)
        return true;
    if (explanation)
        *explanation = QStringLiteral("%1 is not writable.").arg(QDir::toNativeSeparators(path));
    return false;
#endif
}

bool isReadOnly(const QString &path)
{
#ifdef Q_OS_WIN
    const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()));
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY);
#else
    return !QFileInfo(path).isWritable();
#endif
}

bool isCloudPlaceholder(const QString &path)
{
#ifdef Q_OS_WIN
    const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()));
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return false;
    constexpr DWORD kRecallOnDataAccess = 0x00400000; // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
    constexpr DWORD kRecallOnOpen = 0x00040000;       // FILE_ATTRIBUTE_RECALL_ON_OPEN
    return (attrs & (kRecallOnDataAccess | kRecallOnOpen | FILE_ATTRIBUTE_OFFLINE)) != 0;
#else
    Q_UNUSED(path)
    return false;
#endif
}

bool setReadOnly(const QString &path, bool readOnly)
{
#ifdef Q_OS_WIN
    const auto native = reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16());
    DWORD attrs = GetFileAttributesW(native);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return false;
    attrs = readOnly ? (attrs | FILE_ATTRIBUTE_READONLY) : (attrs & ~DWORD(FILE_ATTRIBUTE_READONLY));
    if (attrs == 0)
        attrs = FILE_ATTRIBUTE_NORMAL;
    return SetFileAttributesW(native, attrs) != 0;
#else
    auto perms = QFile::permissions(path);
    if (readOnly)
        perms &= ~(QFile::WriteOwner | QFile::WriteUser);
    else
        perms |= QFile::WriteOwner | QFile::WriteUser;
    return QFile::setPermissions(path, perms);
#endif
}

QString normalizedPath(const QString &path)
{
    QString p = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    p = p.toLower();
#endif
    return p;
}

bool samePath(const QString &a, const QString &b) { return normalizedPath(a) == normalizedPath(b); }

bool isWithin(const QString &child, const QString &parent)
{
    const QString c = normalizedPath(child);
    const QString p = normalizedPath(parent);
    if (p.isEmpty())
        return false;
    return c == p || c.startsWith(p.endsWith(QLatin1Char('/')) ? p : p + QLatin1Char('/'));
}

QString humanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

QString sanitizeFileName(QString name)
{
    static const QString bad = QStringLiteral("<>:\"/\\|?*");
    for (QChar &c : name) {
        if (bad.contains(c) || c.unicode() < 32)
            c = QLatin1Char('_');
    }
    name = name.trimmed();
    if (name.isEmpty())
        name = QStringLiteral("untitled");
    return name.left(80);
}

} // namespace r6::fileutil
