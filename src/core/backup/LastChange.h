#pragma once

#include "core/ini/IniDiff.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace r6 {

class BackupManager;

/// The most recent time settings were written into the game's files, worked out from the
/// backups taken just before, so it can be described and undone from the Home page.
struct LastChange
{
    QDateTime when;
    QStringList files;          ///< files that were written and still exist
    QStringList backupIds;      ///< the backup of each file, same order
    QList<ChangeEntry> changes; ///< before -> now, each setting once even if several files have it
    bool undone = false;        ///< every file is already back to how it was before

    static std::optional<LastChange> find(const BackupManager &backups);
    /// "Mouse multiplier went from 0.020000 to 0.021000" / "5 settings changed, such as ...".
    QString summary() const;
};

} // namespace r6
