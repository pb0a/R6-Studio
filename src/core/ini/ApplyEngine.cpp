#include "core/ini/ApplyEngine.h"

#include "core/backup/BackupManager.h"
#include "core/ini/IniDocument.h"
#include "core/ini/IniValidator.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace r6 {

bool ApplyPlan::allOk() const
{
    if (!errors.isEmpty() || targets.isEmpty())
        return false;
    for (const auto &t : targets)
        if (!t.ok)
            return false;
    return true;
}

int ApplyPlan::totalChanges() const
{
    int n = 0;
    for (const auto &t : targets)
        n += t.effectiveChanges;
    return n;
}

int ApplyPlan::filesToModify() const
{
    int n = 0;
    for (const auto &t : targets)
        n += t.effectiveChanges > 0;
    return n;
}

QString ApplyFileResult::statusName(Status s)
{
    switch (s) {
    case Status::Applied: return QStringLiteral("Applied");
    case Status::Unchanged: return QStringLiteral("Already up to date");
    case Status::Failed: return QStringLiteral("Failed");
    case Status::RolledBack: return QStringLiteral("Rolled back");
    case Status::NotAttempted: return QStringLiteral("Not modified");
    }
    return {};
}

ApplyEngine::ApplyEngine(BackupManager *backups, QString journalDir)
    : m_backups(backups), m_journalDir(std::move(journalDir))
{
}

ApplyPlan ApplyEngine::plan(const QList<IniValue> &values, const QStringList &targets, const ApplyOptions &options)
{
    ApplyPlan plan;

    // Filter values by category / explicit exclusions and validate them.
    for (const IniValue &v : values) {
        const Category c = categorize(v.section, v.key);
        if (!options.categories.isEmpty() && !options.categories.contains(c))
            continue;
        const QString id = v.section.toLower() + QLatin1Char('/') + v.key.toLower();
        if (options.excludedChangeIds.contains(id))
            continue;
        bool isError = false;
        const QString msg = IniValidator::checkValue(v.key, v.value, &isError);
        if (isError)
            plan.errors << msg;
        plan.values.append(v);
    }
    if (plan.values.isEmpty())
        plan.errors << QStringLiteral("No settings are selected to apply.");

    for (const QString &path : targets) {
        ApplyTargetPlan t;
        t.path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        QString reason;
        if (!IniValidator::isSafeTargetPath(t.path, options.protectedDirs, &reason)) {
            t.error = reason;
            plan.targets.append(t);
            continue;
        }
        if (!fileutil::readAll(t.path, &t.original, &reason)) {
            t.error = reason;
            plan.targets.append(t);
            continue;
        }
        t.originalHash = fileutil::sha256Hex(t.original);
        IniDocument doc = IniDocument::fromBytes(t.original);
        const ValidationReport report = IniValidator::validateTarget(doc, t.path);
        if (!report.ok()) {
            for (const auto &i : report.issues)
                if (i.severity == ValidationIssue::Severity::Error) {
                    t.error = i.message;
                    break;
                }
            plan.targets.append(t);
            continue;
        }
        for (const auto &i : report.issues)
            if (i.severity == ValidationIssue::Severity::Warning)
                t.warnings << i.message;

        t.changes = IniDiff::changes(doc, plan.values);
        for (ChangeEntry &c : t.changes) {
            if (c.kind == ChangeEntry::Kind::Added && options.onlyExistingKeys) {
                c.skipped = true;
                continue;
            }
            if (c.kind != ChangeEntry::Kind::Unchanged) {
                doc.setValue(c.section, c.key, c.newValue);
                ++t.effectiveChanges;
            }
        }
        t.updated = doc.serialize();
        t.updatedHash = fileutil::sha256Hex(t.updated);
        t.readOnly = fileutil::isReadOnly(t.path);
        if (t.readOnly && t.effectiveChanges > 0 && !options.allowReadOnly) {
            t.error = QStringLiteral("The file is read-only. Tick \"Allow read-only files\" to change it.");
            plan.targets.append(t);
            continue;
        }
        t.ok = true;
        plan.targets.append(t);
    }
    return plan;
}

bool ApplyEngine::writeJournal(const QString &path, const QJsonObject &obj, QString *error) const
{
    QDir().mkpath(m_journalDir);
    return fileutil::writeAtomic(path, QJsonDocument(obj).toJson(QJsonDocument::Indented), error);
}

ApplyResult ApplyEngine::execute(const ApplyPlan &plan, const ApplyOptions &options)
{
    ApplyResult result;
    result.transactionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    for (const auto &t : plan.targets) {
        ApplyFileResult fr;
        fr.path = t.path;
        fr.changed = t.effectiveChanges;
        fr.status = ApplyFileResult::Status::NotAttempted;
        fr.message = t.ok ? QString() : t.error;
        if (!t.ok)
            fr.status = ApplyFileResult::Status::Failed;
        result.files.append(fr);
    }

    if (!plan.allOk()) {
        result.message = plan.errors.isEmpty()
                             ? QStringLiteral("A file can't be changed safely. Nothing was changed.")
                             : plan.errors.join(QLatin1Char('\n')) + QStringLiteral("\nNothing was changed.");
        return result;
    }

    // 1) Make sure nothing changed on disk since the preview the user confirmed.
    for (int i = 0; i < plan.targets.size(); ++i) {
        const auto &t = plan.targets[i];
        QByteArray now;
        QString err;
        if (!fileutil::readAll(t.path, &now, &err) || fileutil::sha256Hex(now) != t.originalHash) {
            result.files[i].status = ApplyFileResult::Status::Failed;
            result.files[i].message = err.isEmpty() ? QStringLiteral("The file changed in the meantime. Try again.") : err;
            result.message = QStringLiteral("A file changed in the meantime. Nothing was changed.");
            return result;
        }
    }

    // 1b) Make sure Windows will let us replace every file before anything is backed up or written,
    //     so a blocked file (in use, access denied, Controlled folder access...) changes nothing.
    for (int i = 0; i < plan.targets.size(); ++i) {
        const auto &t = plan.targets[i];
        if (t.effectiveChanges == 0)
            continue;
        QString why;
        if (!fileutil::checkWritable(t.path, &why, t.readOnly && options.allowReadOnly)) {
            result.files[i].status = ApplyFileResult::Status::Failed;
            result.files[i].message = why;
            result.message = QStringLiteral("Windows did not allow %1 to be changed:\n%2\nNothing was changed.").arg(QDir::toNativeSeparators(t.path), why);
            return result;
        }
    }

    // 2) Back up every file that will be modified.
    QJsonArray journalFiles;
    for (int i = 0; i < plan.targets.size(); ++i) {
        const auto &t = plan.targets[i];
        if (t.effectiveChanges == 0) {
            result.files[i].status = ApplyFileResult::Status::Unchanged;
            continue;
        }
        QString err;
        const auto backup = m_backups->createFromBytes(t.path, t.original, options.reason, result.transactionId, &err);
        if (!backup) {
            result.files[i].status = ApplyFileResult::Status::Failed;
            result.files[i].message = err;
            result.message = QStringLiteral("Could not create a backup of %1. Nothing was changed.").arg(QDir::toNativeSeparators(t.path));
            return result;
        }
        result.files[i].backupId = backup->id;
        journalFiles.append(QJsonObject{{QStringLiteral("path"), t.path},
                                        {QStringLiteral("backupId"), backup->id},
                                        {QStringLiteral("originalSha256"), t.originalHash},
                                        {QStringLiteral("newSha256"), t.updatedHash}});
    }

    if (journalFiles.isEmpty()) {
        result.success = true;
        result.message = QStringLiteral("Your game already has these settings.");
        return result;
    }

    // 3) Journal so an interrupted run can be recovered on the next start.
    const QString journalPath = QDir(m_journalDir).filePath(result.transactionId + QStringLiteral(".json"));
    QJsonObject journal{{QStringLiteral("id"), result.transactionId},
                        {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                        {QStringLiteral("reason"), options.reason},
                        {QStringLiteral("files"), journalFiles}};
    QString journalError;
    if (!writeJournal(journalPath, journal, &journalError)) {
        result.message = QStringLiteral("Could not write the safety journal (%1). Nothing was changed.").arg(journalError);
        return result;
    }

    // 4) Write every file atomically and verify it; roll back everything on the first failure.
    QList<int> written;
    int failedIndex = -1;
    QString failure;
    for (int i = 0; i < plan.targets.size(); ++i) {
        const auto &t = plan.targets[i];
        if (t.effectiveChanges == 0)
            continue;
        bool clearedReadOnly = false;
        if (t.readOnly) {
            clearedReadOnly = fileutil::setReadOnly(t.path, false);
        }
        QString err;
        bool ok = true;
        if (options.simulateFailureAt == i) {
            ok = false;
            err = QStringLiteral("Simulated write failure (test).");
        } else {
            ok = fileutil::writeAtomic(t.path, t.updated, &err);
        }
        if (ok) {
            QByteArray verify;
            if (!fileutil::readAll(t.path, &verify, &err) || fileutil::sha256Hex(verify) != t.updatedHash) {
                ok = false;
                if (err.isEmpty())
                    err = QStringLiteral("The written file does not match.");
                written.append(i); // content may be wrong: include it in the rollback
            }
        }
        if (clearedReadOnly)
            fileutil::setReadOnly(t.path, true);
        if (!ok && options.simulateFailureAt != i) {
            // Say what actually blocked the write (the Qt message alone is often just "Access is denied").
            QString why;
            if (!fileutil::checkWritable(t.path, &why, t.readOnly))
                err = why;
        }
        if (!ok) {
            failedIndex = i;
            failure = err;
            break;
        }
        written.append(i);
        result.files[i].status = ApplyFileResult::Status::Applied;
        result.files[i].message = (t.effectiveChanges == 1 ? QStringLiteral("1 setting changed") : QStringLiteral("%1 settings changed").arg(t.effectiveChanges));
    }

    if (failedIndex >= 0) {
        result.rolledBack = true;
        result.files[failedIndex].status = ApplyFileResult::Status::Failed;
        result.files[failedIndex].message = failure;
        bool rollbackOk = true;
        for (int i : written) {
            const auto &t = plan.targets[i];
            QString err;
            const bool wasRo = fileutil::isReadOnly(t.path);
            if (wasRo)
                fileutil::setReadOnly(t.path, false);
            const bool ok = fileutil::writeAtomic(t.path, t.original, &err);
            if (wasRo)
                fileutil::setReadOnly(t.path, true);
            if (ok) {
                if (i != failedIndex) {
                    result.files[i].status = ApplyFileResult::Status::RolledBack;
                    result.files[i].message = QStringLiteral("Put back, because another file failed.");
                }
            } else {
                rollbackOk = false;
                result.files[i].status = ApplyFileResult::Status::Failed;
                result.files[i].message = QStringLiteral("Rollback failed: %1. Restore it from the Backups tab.").arg(err);
            }
        }
        for (int i = failedIndex + 1; i < plan.targets.size(); ++i)
            if (result.files[i].status == ApplyFileResult::Status::NotAttempted)
                result.files[i].message = QStringLiteral("Not changed, because an earlier file failed.");
        if (rollbackOk) {
            QFile::remove(journalPath);
            result.message = QStringLiteral("Could not write %1: %2\nNothing was changed.")
                                 .arg(QDir::toNativeSeparators(plan.targets[failedIndex].path), failure);
        } else {
            result.message = QStringLiteral("Some files could not be put back. Use the Backups tab, or start R6 Studio again.");
        }
        return result;
    }

    QFile::remove(journalPath);
    result.success = true;
    int applied = 0;
    for (const auto &f : result.files)
        applied += f.status == ApplyFileResult::Status::Applied;
    result.message = (applied == 1 ? QStringLiteral("1 file changed.") : QStringLiteral("%1 files changed.").arg(applied));
    return result;
}

QList<ApplyEngine::PendingTransaction> ApplyEngine::pendingTransactions() const
{
    QList<PendingTransaction> out;
    QDir dir(m_journalDir);
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        PendingTransaction tx;
        tx.id = o.value(QStringLiteral("id")).toString();
        tx.journalPath = fi.absoluteFilePath();
        tx.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODate);
        tx.reason = o.value(QStringLiteral("reason")).toString();
        for (const QJsonValue &v : o.value(QStringLiteral("files")).toArray())
            tx.files << v.toObject().value(QStringLiteral("path")).toString();
        out.append(tx);
    }
    return out;
}

bool ApplyEngine::recover(const PendingTransaction &tx, QStringList *report)
{
    QFile f(tx.journalPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    bool allOk = true;
    for (const QJsonValue &v : o.value(QStringLiteral("files")).toArray()) {
        const QJsonObject fo = v.toObject();
        const QString path = fo.value(QStringLiteral("path")).toString();
        const QString backupId = fo.value(QStringLiteral("backupId")).toString();
        const QString originalSha = fo.value(QStringLiteral("originalSha256")).toString();
        QByteArray current;
        QString err;
        if (fileutil::readAll(path, &current, &err) && fileutil::sha256Hex(current) == originalSha) {
            if (report) *report << QStringLiteral("Unchanged: %1").arg(QDir::toNativeSeparators(path));
            continue;
        }
        const auto entry = m_backups->find(backupId);
        if (!entry) {
            allOk = false;
            if (report) *report << QStringLiteral("Backup missing for %1").arg(QDir::toNativeSeparators(path));
            continue;
        }
        const bool wasRo = QFile::exists(path) && fileutil::isReadOnly(path);
        if (wasRo)
            fileutil::setReadOnly(path, false);
        const bool ok = m_backups->restoreTo(*entry, path, &err);
        if (wasRo)
            fileutil::setReadOnly(path, true);
        if (ok) {
            if (report) *report << QStringLiteral("Restored: %1").arg(QDir::toNativeSeparators(path));
        } else {
            allOk = false;
            if (report) *report << QStringLiteral("Failed to restore %1: %2").arg(QDir::toNativeSeparators(path), err);
        }
    }
    if (allOk)
        QFile::remove(tx.journalPath);
    return allOk;
}

bool ApplyEngine::discard(const PendingTransaction &tx) { return QFile::remove(tx.journalPath); }

} // namespace r6
