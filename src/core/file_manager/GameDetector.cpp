#include "core/file_manager/GameDetector.h"

#include "core/file_manager/ConfigDiscovery.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace r6 {

namespace {

const QString kGameFolderName = QStringLiteral("Tom Clancy's Rainbow Six Siege");

QStringList steamLibraries()
{
    QStringList steamRoots;
#ifdef Q_OS_WIN
    QSettings hkcu(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
    steamRoots << hkcu.value(QStringLiteral("SteamPath")).toString();
    QSettings hklm(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QSettings::NativeFormat);
    steamRoots << hklm.value(QStringLiteral("InstallPath")).toString();
#endif
    QStringList libs;
    for (const QString &root : steamRoots) {
        if (root.isEmpty())
            continue;
        const QString cleanRoot = QDir::cleanPath(QDir::fromNativeSeparators(root));
        libs << cleanRoot;
        QFile vdf(cleanRoot + QStringLiteral("/steamapps/libraryfolders.vdf"));
        if (!vdf.open(QIODevice::ReadOnly))
            continue;
        static const QRegularExpression re(QStringLiteral("\"path\"\\s+\"([^\"]+)\""));
        const QString text = QString::fromUtf8(vdf.readAll());
        auto it = re.globalMatch(text);
        while (it.hasNext()) {
            QString p = it.next().captured(1);
            p.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
            libs << QDir::cleanPath(QDir::fromNativeSeparators(p));
        }
    }
    return libs;
}

} // namespace

bool GameDetector::looksLikeGameFolder(const QString &dir, QString *exe)
{
    QDir d(dir);
    if (!d.exists())
        return false;
    const QStringList exes = d.entryList({QStringLiteral("RainbowSix*.exe")}, QDir::Files);
    if (exes.isEmpty())
        return false;
    if (exe) {
        // Prefer the main executable name if present.
        QString pick = exes.first();
        for (const QString &e : exes)
            if (e.compare(QStringLiteral("RainbowSix.exe"), Qt::CaseInsensitive) == 0)
                pick = e;
        *exe = d.filePath(pick);
    }
    return true;
}

bool GameDetector::isGameInstallation(const QString &dir)
{
    if (dir.isEmpty())
        return false;
    QDir d(dir);
    if (!d.exists())
        return false;
    if (looksLikeGameFolder(dir))
        return true;
    // Siege's data archives (datapc64_*.forge ...) sit next to the executable.
    return !d.entryList({QStringLiteral("*.forge")}, QDir::Files).isEmpty();
}

QString GameDetector::installationContaining(const QString &path)
{
    QDir dir = QFileInfo(path).absoluteDir();
    for (int guard = 0; guard < 64; ++guard) {
        if (isGameInstallation(dir.absolutePath()))
            return QDir::cleanPath(dir.absolutePath());
        if (!dir.cdUp())
            break;
    }
    return {};
}

QList<GameInstall> GameDetector::detect(const QString &manualDir)
{
    if (manualDir.isEmpty() && qEnvironmentVariableIsSet("R6STUDIO_SIMULATE_CLEAN_PC"))
        return {}; // testing: a PC without the game installed
    QList<GameInstall> out;
    QSet<QString> seen;
    auto consider = [&](const QString &path, const QString &source, bool requireExe) {
        if (path.isEmpty())
            return;
        const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
        const QString key = fileutil::normalizedPath(clean);
        if (seen.contains(key) || !QDir(clean).exists())
            return;
        QString exe;
        const bool hasExe = looksLikeGameFolder(clean, &exe);
        if (requireExe && !hasExe)
            return;
        seen.insert(key);
        out.append({clean, source, exe});
    };

    // A manually chosen folder counts as an installation unless it is the user's Siege
    // *settings* folder (Documents\My Games\Rainbow Six - Siege): that is not the game and
    // must never be treated (or protected) as one.
    if (!manualDir.isEmpty() && !ConfigDiscovery::isSettingsFolder(manualDir))
        consider(manualDir, QStringLiteral("Manual"), false);

    for (const QString &lib : steamLibraries())
        consider(lib + QStringLiteral("/steamapps/common/") + kGameFolderName, QStringLiteral("Steam"), true);

#ifdef Q_OS_WIN
    // Ubisoft Connect records every installed game under Launcher\Installs\<id>\InstallDir.
    for (const QString &base : {QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Ubisoft\\Launcher\\Installs"),
                                QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Ubisoft\\Launcher\\Installs")}) {
        QSettings installs(base, QSettings::NativeFormat);
        for (const QString &id : installs.childGroups()) {
            const QString dir = installs.value(id + QStringLiteral("/InstallDir")).toString();
            if (!dir.isEmpty())
                consider(dir, QStringLiteral("Ubisoft Connect"), true);
        }
    }
#endif

    // Common default locations on every fixed drive.
    for (const QStorageInfo &vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady() || vol.isReadOnly())
            continue;
        const QString r = QDir::cleanPath(vol.rootPath());
        const QString root = r.endsWith(QLatin1Char('/')) ? r.chopped(1) : r;
        const QStringList candidates = {
            root + QStringLiteral("/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/") + kGameFolderName,
            root + QStringLiteral("/Program Files/Ubisoft/Ubisoft Game Launcher/games/") + kGameFolderName,
            root + QStringLiteral("/Program Files (x86)/Steam/steamapps/common/") + kGameFolderName,
            root + QStringLiteral("/SteamLibrary/steamapps/common/") + kGameFolderName,
            root + QStringLiteral("/Program Files/Epic Games/") + kGameFolderName,
            root + QStringLiteral("/Games/") + kGameFolderName,
        };
        for (const QString &c : candidates)
            consider(c, QStringLiteral("Common location"), true);
    }
    return out;
}

QStringList GameDetector::runningGameProcesses()
{
    if (qEnvironmentVariableIsSet("R6STUDIO_SIMULATE_CLEAN_PC"))
        return {};
    // For tests: Siege counts as running while this file exists.
    if (const QString flag = qEnvironmentVariable("R6STUDIO_SIMULATE_SIEGE"); !flag.isEmpty())
        return QFileInfo::exists(flag) ? QStringList{QStringLiteral("RainbowSix.exe")} : QStringList();
    QStringList names;
#ifdef Q_OS_WIN
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return names;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const QString name = QString::fromWCharArray(pe.szExeFile);
            if (name.startsWith(QStringLiteral("RainbowSix"), Qt::CaseInsensitive) && name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
                names << name;
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
#endif
    names.removeDuplicates();
    return names;
}

} // namespace r6
