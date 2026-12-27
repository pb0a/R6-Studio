#include "core/utilities/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

namespace r6 {

namespace {
QString &overrideDir()
{
    static QString dir;
    return dir;
}
} // namespace

void Paths::setDataDirOverride(const QString &dir)
{
    // Always forward slashes: paths end up in style-sheet url()s where '\' is an escape character.
    overrideDir() = dir.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(QDir(dir).absolutePath()));
}

bool Paths::hasDataDirOverride() { return !overrideDir().isEmpty(); }

QString Paths::ensure(const QString &dir)
{
    QDir().mkpath(dir);
    return dir;
}

QString Paths::dataDir()
{
    if (!overrideDir().isEmpty())
        return ensure(overrideDir());
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    // GenericDataLocation is %LOCALAPPDATA% on Windows; prefer roaming %APPDATA%.
    const QString roaming = qEnvironmentVariable("APPDATA");
    if (!roaming.isEmpty())
        base = roaming;
    return ensure(QDir::cleanPath(base + QStringLiteral("/R6 STUDIO")));
}

QString Paths::settingsFile() { return dataDir() + QStringLiteral("/settings.json"); }
QString Paths::presetsFile() { return dataDir() + QStringLiteral("/presets.json"); }
QString Paths::userProDbFile() { return ensure(dataDir() + QStringLiteral("/pro_players")) + QStringLiteral("/community_players.json"); }
QString Paths::backupIndexFile() { return dataDir() + QStringLiteral("/backups.json"); }
QString Paths::defaultBackupDir() { return dataDir() + QStringLiteral("/backups"); }
QString Paths::journalDir() { return ensure(dataDir() + QStringLiteral("/journal")); }
QString Paths::backgroundsDir() { return ensure(dataDir() + QStringLiteral("/backgrounds")); }
QString Paths::cacheDir() { return ensure(dataDir() + QStringLiteral("/cache")); }

QString Paths::bundledDataDir(const QString &name)
{
    const QString appDir = QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QDir::currentPath();
    return appDir + QStringLiteral("/data/") + name;
}

QString Paths::userProfilesDir(const QString &name) { return ensure(dataDir() + QStringLiteral("/profiles/") + name); }

QString Paths::profileOverridesFile() { return ensure(dataDir() + QStringLiteral("/profiles")) + QStringLiteral("/overrides.json"); }

QString Paths::bundledProDbDir()
{
    const QString appDir = QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QDir::currentPath();
    return appDir + QStringLiteral("/data/pro_players");
}

} // namespace r6
