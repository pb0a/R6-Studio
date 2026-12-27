#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace r6 {

struct GameInstall
{
    QString path;       ///< install folder
    QString source;     ///< "Steam", "Ubisoft Connect", "Manual", "Common location"
    QString executable; ///< detected RainbowSix*.exe, empty if not found
};

/// Detects Rainbow Six Siege installations (read-only: game files are never modified).
class GameDetector
{
public:
    static QList<GameInstall> detect(const QString &manualDir = QString());
    /// True if the folder contains a RainbowSix*.exe; fills `exe` with its path.
    static bool looksLikeGameFolder(const QString &dir, QString *exe = nullptr);
    /// True if `dir` is an actual Rainbow Six Siege installation: it contains the game
    /// executable (RainbowSix*.exe) or the game's .forge data archives.
    static bool isGameInstallation(const QString &dir);
    /// The installation folder that contains `path` (checked on every parent folder, whether or
    /// not it was detected), or an empty string. Files inside an installation are never modified.
    static QString installationContaining(const QString &path);
    /// Names of running Siege processes (the game may overwrite settings when it exits).
    static QStringList runningGameProcesses();
};

} // namespace r6
