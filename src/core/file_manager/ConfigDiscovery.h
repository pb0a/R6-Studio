#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace r6 {

/// One GameSettings.ini found on this PC.
struct ConfigTarget
{
    QString filePath;
    QString dirPath;
    QString accountId;   ///< name of the folder holding the file (the Ubisoft account id folder)
    QString profileName; ///< Windows user profile the file belongs to, if known
    QString rootPath;    ///< the "Rainbow Six - Siege" folder (or manual folder) it was found under
    bool manual = false; ///< found under a user-added folder
    bool readOnly = false;
    bool cloudOnly = false; ///< OneDrive online-only placeholder: not readable until downloaded
    qint64 size = 0;
    QDateTime modified;

    QString displayName() const;
};

struct DiscoveryResult
{
    QList<ConfigTarget> targets;
    QStringList searchedRoots; ///< every folder that was checked
    QStringList foundRoots;    ///< folders that exist
    QDateTime scannedAt;
};

/// Finds Rainbow Six Siege configuration files.
///
/// Siege stores one GameSettings.ini per Ubisoft account in
/// <Documents>\My Games\Rainbow Six - Siege\<account id>\GameSettings.ini.
/// Every Windows profile on the PC is checked (including OneDrive-redirected
/// Documents folders), plus any folders the user added manually.
class ConfigDiscovery
{
public:
    static DiscoveryResult discover(const QStringList &manualDirs);

    /// Candidate "Rainbow Six - Siege" folders for all profiles (exists or not).
    static QStringList candidateRoots();
    /// Scans a folder: the folder itself and up to `depth` levels of subfolders.
    static QList<ConfigTarget> scanFolder(const QString &folder, int depth, bool manual);

    /// True if `dir` is, or is inside, a Rainbow Six Siege settings folder
    /// ("<Documents>\My Games\Rainbow Six - Siege", for any user, OneDrive or redirected Documents).
    static bool isSettingsFolder(const QString &dir);
    /// True if `path` is a profile's settings file: "...\My Games\Rainbow Six - Siege\<profile>\GameSettings.ini".
    static bool isProfileSettingsFile(const QString &path);
};

} // namespace r6
