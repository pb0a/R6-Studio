#include "core/backup/LastChange.h"

#include "core/backup/BackupManager.h"
#include "core/ini/SiegeKeys.h"
#include "core/utilities/FileUtil.h"

#include <QFile>
#include <algorithm>

namespace r6 {

std::optional<LastChange> LastChange::find(const BackupManager &backups)
{
    // Only backups taken by an apply carry a transaction id; manual backups and restores do not.
    const QList<BackupEntry> entries = backups.entries();
    const BackupEntry *newest = nullptr;
    for (const BackupEntry &e : entries)
        if (!e.transactionId.isEmpty() && (!newest || e.created > newest->created))
            newest = &e;
    if (!newest)
        return std::nullopt;

    LastChange c;
    c.when = newest->created;
    c.undone = true;
    for (const BackupEntry &e : entries) {
        if (e.transactionId != newest->transactionId || !QFile::exists(e.originalPath))
            continue;
        QString error;
        QByteArray now;
        const QByteArray before = backups.readBackup(e.id, &error);
        if (!error.isEmpty() || !fileutil::readAll(e.originalPath, &now, &error))
            continue;
        c.files << e.originalPath;
        c.backupIds << e.id;
        if (now == before)
            continue;
        c.undone = false;
        for (const ChangeEntry &x : IniDiff::changes(IniDocument::fromBytes(before), IniDiff::valuesOf(IniDocument::fromBytes(now)))) {
            const bool listed = std::any_of(c.changes.cbegin(), c.changes.cend(), [&x](const ChangeEntry &y) { return y.section == x.section && y.key == x.key; });
            if (x.kind != ChangeEntry::Kind::Unchanged && !listed)
                c.changes << x;
        }
    }
    if (c.files.isEmpty())
        return std::nullopt;
    return c;
}

QString LastChange::summary() const
{
    if (changes.isEmpty())
        return QStringLiteral("The files were rewritten");
    const ChangeEntry &c = changes.first();
    const QString name = readableKey(c.key);
    const QString to = readableValue(c.key, c.newValue);
    const QString from = c.oldValue ? readableValue(c.key, *c.oldValue) : QString();
    if (changes.size() == 1)
        return from.isEmpty() ? QStringLiteral("%1 was set to %2").arg(name, to) : QStringLiteral("%1 went from %2 to %3").arg(name, from, to);
    return from.isEmpty() ? QStringLiteral("%1 settings changed, such as %2 (now %3)").arg(changes.size()).arg(name, to)
                          : QStringLiteral("%1 settings changed, such as %2 (%3 to %4)").arg(changes.size()).arg(name, from, to);
}

} // namespace r6
