#include "core/file_manager/ConfigDiscovery.h"

#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <shlobj.h>
#include <windows.h>
#endif

namespace r6 {

namespace {

const QString kSiegeFolder = QStringLiteral("My Games/Rainbow Six - Siege");

QString profileOf(const QString &path)
{
    // C:/Users/<name>/... -> <name>
    const QStringList parts = QDir::fromNativeSeparators(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (int i = 0; i + 1 < parts.size(); ++i)
        if (parts[i].compare(QStringLiteral("Users"), Qt::CaseInsensitive) == 0)
            return parts[i + 1];
    return {};
}

#ifdef Q_OS_WIN
QString knownDocumentsFolder()
{
    PWSTR raw = nullptr;
    QString out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &raw)) && raw)
        out = QDir::fromNativeSeparators(QString::fromWCharArray(raw));
    if (raw)
        CoTaskMemFree(raw);
    return out;
}
#endif

QStringList profileDirectories()
{
    QStringList dirs;
#ifdef Q_OS_WIN
    // Every profile registered with Windows.
    QSettings profiles(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList"),
                       QSettings::NativeFormat);
    for (const QString &sid : profiles.childGroups()) {
        if (!sid.startsWith(QStringLiteral("S-1-5-21")))
            continue; // skip system/service accounts
        QString p = profiles.value(sid + QStringLiteral("/ProfileImagePath")).toString();
        if (p.contains(QLatin1Char('%'))) {
            wchar_t expanded[MAX_PATH * 2] = {};
            if (ExpandEnvironmentStringsW(reinterpret_cast<LPCWSTR>(p.utf16()), expanded, MAX_PATH * 2) > 0)
                p = QString::fromWCharArray(expanded);
        }
        if (!p.isEmpty())
            dirs << QDir::cleanPath(QDir::fromNativeSeparators(p));
    }
    // Fallback: folders under <SystemDrive>\Users.
    QString drive = qEnvironmentVariable("SystemDrive");
    if (drive.isEmpty())
        drive = QStringLiteral("C:");
    QDir users(drive + QStringLiteral("/Users"));
    for (const QString &name : users.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name.compare(QStringLiteral("Public"), Qt::CaseInsensitive) == 0
            || name.compare(QStringLiteral("Default"), Qt::CaseInsensitive) == 0
            || name.compare(QStringLiteral("Default User"), Qt::CaseInsensitive) == 0
            || name.compare(QStringLiteral("All Users"), Qt::CaseInsensitive) == 0)
            continue;
        dirs << QDir::cleanPath(users.filePath(name));
    }
#endif
    dirs << QDir::cleanPath(QDir::homePath());
    return dirs;
}

} // namespace

QString ConfigTarget::displayName() const
{
    if (!accountId.isEmpty())
        return accountId;
    return QFileInfo(dirPath).fileName();
}

namespace {
/// Path components of an absolute, cleaned path ("C:", "Users", ...).
QStringList pathParts(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath())).split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

/// parts[i] is a settings root: "Rainbow Six - Siege" directly inside "My Games" (names the game creates; not localised).
bool isSettingsRootAt(const QStringList &parts, qsizetype i)
{
    return i >= 1 && i < parts.size() && parts[i].compare(QStringLiteral("Rainbow Six - Siege"), Qt::CaseInsensitive) == 0
           && parts[i - 1].compare(QStringLiteral("My Games"), Qt::CaseInsensitive) == 0;
}
} // namespace

bool ConfigDiscovery::isSettingsFolder(const QString &dir)
{
    if (dir.isEmpty())
        return false;
    const QStringList parts = pathParts(dir);
    for (qsizetype i = 1; i < parts.size(); ++i)
        if (isSettingsRootAt(parts, i))
            return true;
    return false;
}

bool ConfigDiscovery::isProfileSettingsFile(const QString &path)
{
    // ...\My Games\Rainbow Six - Siege\<profile>\GameSettings.ini
    const QStringList parts = pathParts(path);
    const qsizetype n = parts.size();
    return n >= 4 && parts[n - 1].compare(QStringLiteral("GameSettings.ini"), Qt::CaseInsensitive) == 0 && isSettingsRootAt(parts, n - 3);
}

QStringList ConfigDiscovery::candidateRoots()
{
    if (qEnvironmentVariableIsSet("R6STUDIO_SIMULATE_CLEAN_PC"))
        return {}; // testing: a PC without any Siege configuration folders
    QStringList documentDirs;
#ifdef Q_OS_WIN
    const QString known = knownDocumentsFolder();
    if (!known.isEmpty())
        documentDirs << known;
#endif
    documentDirs << QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    static const QStringList docNames = {
        QStringLiteral("Documents"), QStringLiteral("Dokumente"), QStringLiteral("Documentos"), QStringLiteral("Documenti"),
        QStringLiteral("Dokumenty"), QStringLiteral("Documenten"), QStringLiteral("Belgeler"), QStringLiteral("Dokumenter")};
    // ("My Documents" is a legacy junction to Documents; canonical paths below also remove such duplicates.)

    for (const QString &profile : profileDirectories()) {
        QDir p(profile);
        for (const QString &d : docNames)
            documentDirs << p.filePath(d);
        // OneDrive (personal and business: "OneDrive", "OneDrive - Company")
        for (const QString &od : p.entryList({QStringLiteral("OneDrive*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
            for (const QString &d : docNames)
                documentDirs << QDir(p.filePath(od)).filePath(d);
        }
    }

    QStringList roots;
    QSet<QString> seen;
    for (const QString &docs : documentDirs) {
        if (docs.isEmpty())
            continue;
        const QString root = QDir::cleanPath(QDir(docs).filePath(kSiegeFolder));
        const QString key = fileutil::normalizedPath(root);
        if (seen.contains(key))
            continue;
        seen.insert(key);
        roots << root;
    }
    return roots;
}

QList<ConfigTarget> ConfigDiscovery::scanFolder(const QString &folder, int depth, bool manual)
{
    QList<ConfigTarget> out;
    QDir dir(folder);
    if (!dir.exists())
        return out;

    auto addIfPresent = [&](const QString &d) {
        const QString file = QDir(d).filePath(QStringLiteral("GameSettings.ini"));
        QFileInfo fi(file);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink())
            return;
        ConfigTarget t;
        t.filePath = QDir::cleanPath(fi.absoluteFilePath());
        t.dirPath = QDir::cleanPath(fi.absolutePath());
        t.accountId = QFileInfo(t.dirPath).fileName();
        t.profileName = profileOf(t.filePath);
        t.rootPath = QDir::cleanPath(folder);
        t.manual = manual;
        t.size = fi.size();
        t.modified = fi.lastModified();
        t.readOnly = fileutil::isReadOnly(t.filePath);
        t.cloudOnly = fileutil::isCloudPlaceholder(t.filePath);
        out.append(t);
    };

    addIfPresent(folder);
    if (depth <= 0)
        return out;
    for (const QFileInfo &sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        addIfPresent(sub.absoluteFilePath());
        if (depth > 1) {
            QDir subDir(sub.absoluteFilePath());
            for (const QFileInfo &sub2 : subDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
                addIfPresent(sub2.absoluteFilePath());
        }
    }
    return out;
}

DiscoveryResult ConfigDiscovery::discover(const QStringList &manualDirs)
{
    DiscoveryResult result;
    result.scannedAt = QDateTime::currentDateTime();
    QSet<QString> seenFiles;

    auto addAll = [&](const QList<ConfigTarget> &list) {
        for (const ConfigTarget &t : list) {
            // Canonical path resolves junctions/symlinks (e.g. "My Documents" -> "Documents"),
            // so the same file reachable through two paths is listed once.
            const QString canonical = QFileInfo(t.filePath).canonicalFilePath();
            const QString key = fileutil::normalizedPath(canonical.isEmpty() ? t.filePath : canonical);
            if (seenFiles.contains(key))
                continue;
            seenFiles.insert(key);
            result.targets.append(t);
        }
    };

    for (const QString &root : candidateRoots()) {
        result.searchedRoots << root;
        if (QDir(root).exists()) {
            result.foundRoots << root;
            addAll(scanFolder(root, 1, false));
        }
    }
    for (const QString &manual : manualDirs) {
        result.searchedRoots << manual;
        if (QDir(manual).exists()) {
            result.foundRoots << manual;
            addAll(scanFolder(manual, 2, true));
        }
    }
    return result;
}

} // namespace r6
