#pragma once

#include <QString>

namespace r6 {

/// Central place for every on-disk location R6 STUDIO uses.
///
/// User data lives in %APPDATA%\R6 STUDIO (outside the install folder) so
/// presets, backups and settings survive application updates.
class Paths
{
public:
    /// Redirects all user data to another directory (used by the test suite).
    static void setDataDirOverride(const QString &dir);
    static bool hasDataDirOverride();

    static QString dataDir();
    static QString settingsFile();
    static QString presetsFile();
    static QString userProDbFile();
    static QString backupIndexFile();
    static QString defaultBackupDir();
    static QString journalDir();
    static QString backgroundsDir();
    static QString cacheDir();
    /// Folder next to the executable holding the shipped pro database (*.json).
    static QString bundledProDbDir();
    /// Shipped data folders next to the executable: data/creators, data/recommended.
    static QString bundledDataDir(const QString &name);
    /// The user's own profile folders (players / recommended added in the app) and edits.
    static QString userProfilesDir(const QString &name);
    static QString profileOverridesFile();

    /// Creates the directory if needed and returns it.
    static QString ensure(const QString &dir);
};

} // namespace r6
