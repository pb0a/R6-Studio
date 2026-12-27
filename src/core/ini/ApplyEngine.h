#pragma once

#include "core/ini/IniDiff.h"
#include "core/ini/SiegeKeys.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace r6 {

class BackupManager;

struct ApplyOptions
{
    QSet<Category> categories;       ///< empty = every category
    QSet<QString> excludedChangeIds; ///< ChangeEntry::id() values the user unticked
    bool allowReadOnly = false;      ///< temporarily clear the read-only flag (restored afterwards)
    bool onlyExistingKeys = false;   ///< never add keys a target does not already contain
    QString reason = QStringLiteral("Apply to All");
    QStringList protectedDirs;       ///< game install folders: never written
    int simulateFailureAt = -1;      ///< test hook: make the write of this file index fail
};

struct ApplyTargetPlan
{
    QString path;
    bool ok = false;
    QString error;
    QStringList warnings;
    QList<ChangeEntry> changes; ///< every requested value, including unchanged ones
    QByteArray original;
    QString originalHash;
    QByteArray updated;
    QString updatedHash;
    int effectiveChanges = 0;
    bool readOnly = false;
};

struct ApplyPlan
{
    QList<IniValue> values;
    QList<ApplyTargetPlan> targets;
    QStringList errors; ///< problems with the values themselves

    bool allOk() const;
    int totalChanges() const;
    int filesToModify() const;
};

struct ApplyFileResult
{
    enum class Status { Applied, Unchanged, Failed, RolledBack, NotAttempted };
    QString path;
    Status status = Status::NotAttempted;
    QString message;
    QString backupId;
    int changed = 0;
    static QString statusName(Status s);
};

struct ApplyResult
{
    bool success = false;
    bool rolledBack = false;
    QString transactionId;
    QString message;
    QList<ApplyFileResult> files;
};

/// Applies a set of INI values to several GameSettings.ini files as one transaction:
///
///  1. plan()     - read-only: validate every target, compute the merged content and the change list.
///  2. execute()  - re-check that nothing changed on disk, back up every target (verified copies),
///                  write a journal, write each file atomically, verify it, and if any file fails
///                  roll every already-written file back from its backup. The journal lets an
///                  interrupted run (crash / power loss) be recovered on the next start.
///
/// Only keys present in the values are touched; every other line of each target
/// (unknown entries, comments, ordering) is preserved.
class ApplyEngine
{
public:
    ApplyEngine(BackupManager *backups, QString journalDir);

    static ApplyPlan plan(const QList<IniValue> &values, const QStringList &targets, const ApplyOptions &options);
    ApplyResult execute(const ApplyPlan &plan, const ApplyOptions &options);

    struct PendingTransaction
    {
        QString id;
        QString journalPath;
        QDateTime created;
        QString reason;
        QStringList files;
    };
    QList<PendingTransaction> pendingTransactions() const;
    /// Restores every file of an interrupted transaction to its pre-apply state.
    bool recover(const PendingTransaction &tx, QStringList *report);
    bool discard(const PendingTransaction &tx);

private:
    bool writeJournal(const QString &path, const QJsonObject &obj, QString *error) const;
    BackupManager *m_backups;
    QString m_journalDir;
};

} // namespace r6
