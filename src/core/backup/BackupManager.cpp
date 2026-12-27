#include "core/backup/BackupManager.h"

#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace r6 {

QString BackupEntry::label() const { return QFileInfo(QFileInfo(originalPath).absolutePath()).fileName(); }

BackupManager::BackupManager(QString indexPath, QString backupDir)
    : m_indexPath(std::move(indexPath)), m_backupDir(std::move(backupDir))
{
    reload();
}

void BackupManager::setBackupDir(const QString &dir)
{
    QMutexLocker lock(&m_mutex);
    m_backupDir = dir;
}

QString BackupManager::backupDir() const
{
    QMutexLocker lock(&m_mutex);
    return m_backupDir;
}

bool BackupManager::reload()
{
    QMutexLocker lock(&m_mutex);
    m_entries.clear();
    QFile f(m_indexPath);
    if (!f.exists())
        return true;
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("backups")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        BackupEntry e;
        e.id = o.value(QStringLiteral("id")).toString();
        e.originalPath = o.value(QStringLiteral("originalPath")).toString();
        e.backupPath = o.value(QStringLiteral("backupPath")).toString();
        e.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODateWithMs);
        e.reason = o.value(QStringLiteral("reason")).toString();
        e.sha256 = o.value(QStringLiteral("sha256")).toString();
        e.size = o.value(QStringLiteral("size")).toInteger();
        e.transactionId = o.value(QStringLiteral("transactionId")).toString();
        if (!e.id.isEmpty())
            m_entries.append(e);
    }
    return true;
}

bool BackupManager::saveIndexLocked(QString *error) const
{
    QJsonArray arr;
    for (const BackupEntry &e : m_entries) {
        arr.append(QJsonObject{
            {QStringLiteral("id"), e.id},
            {QStringLiteral("originalPath"), e.originalPath},
            {QStringLiteral("backupPath"), e.backupPath},
            {QStringLiteral("created"), e.created.toString(Qt::ISODateWithMs)},
            {QStringLiteral("reason"), e.reason},
            {QStringLiteral("sha256"), e.sha256},
            {QStringLiteral("size"), e.size},
            {QStringLiteral("transactionId"), e.transactionId},
        });
    }
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-backups")}, {QStringLiteral("version"), 1}, {QStringLiteral("backups"), arr}};
    QDir().mkpath(QFileInfo(m_indexPath).absolutePath());
    return fileutil::writeAtomic(m_indexPath, QJsonDocument(root).toJson(QJsonDocument::Indented), error);
}

std::optional<BackupEntry> BackupManager::createFromBytes(const QString &originalPath, const QByteArray &bytes,
                                                          const QString &reason, const QString &transactionId, QString *error)
{
    QMutexLocker lock(&m_mutex);
    const QFileInfo info(originalPath);
    const QString account = fileutil::sanitizeFileName(QFileInfo(info.absolutePath()).fileName());
    const QString pathHash = fileutil::sha256Hex(fileutil::normalizedPath(originalPath).toUtf8()).left(8);
    const QString folder = QDir(m_backupDir).filePath(account + QLatin1Char('_') + pathHash);
    if (!QDir().mkpath(folder)) {
        if (error) *error = QStringLiteral("Cannot create backup folder %1").arg(QDir::toNativeSeparators(folder));
        return std::nullopt;
    }
    const QDateTime now = QDateTime::currentDateTime();
    QString fileName = now.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('_') + info.fileName();
    QString target = QDir(folder).filePath(fileName);
    int n = 1;
    while (QFile::exists(target))
        target = QDir(folder).filePath(QStringLiteral("%1_%2").arg(n++).arg(fileName));

    QString writeError;
    if (!fileutil::writeAtomic(target, bytes, &writeError)) {
        if (error) *error = QStringLiteral("Backup failed: %1").arg(writeError);
        return std::nullopt;
    }
    // Verify the backup is byte-identical before anything is allowed to modify the original.
    QByteArray check;
    if (!fileutil::readAll(target, &check, &writeError) || check != bytes) {
        QFile::remove(target);
        if (error) *error = QStringLiteral("Backup verification failed for %1").arg(QDir::toNativeSeparators(target));
        return std::nullopt;
    }

    BackupEntry e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.originalPath = QDir::cleanPath(info.absoluteFilePath());
    e.backupPath = target;
    e.created = now;
    e.reason = reason;
    e.sha256 = fileutil::sha256Hex(bytes);
    e.size = bytes.size();
    e.transactionId = transactionId;
    m_entries.append(e);
    if (!saveIndexLocked(&writeError)) {
        // The backup file exists, but without an index entry it can't be found later.
        m_entries.removeLast();
        QFile::remove(target);
        if (error) *error = QStringLiteral("Could not update the backup index: %1").arg(writeError);
        return std::nullopt;
    }
    return e;
}

std::optional<BackupEntry> BackupManager::createFromFile(const QString &originalPath, const QString &reason, QString *error)
{
    QByteArray bytes;
    if (!fileutil::readAll(originalPath, &bytes, error))
        return std::nullopt;
    return createFromBytes(originalPath, bytes, reason, QString(), error);
}

QByteArray BackupManager::readBackup(const QString &backupId, QString *error) const
{
    const auto e = find(backupId);
    if (!e) {
        if (error) *error = QStringLiteral("Backup not found.");
        return {};
    }
    QByteArray bytes;
    if (!fileutil::readAll(e->backupPath, &bytes, error))
        return {};
    if (!e->sha256.isEmpty() && fileutil::sha256Hex(bytes) != e->sha256) {
        if (error) *error = QStringLiteral("Backup file is corrupted (checksum mismatch).");
        return {};
    }
    return bytes;
}

bool BackupManager::restoreTo(const BackupEntry &entry, const QString &destination, QString *error)
{
    QString err;
    const QByteArray bytes = readBackup(entry.id, &err);
    if (!err.isEmpty()) {
        if (error) *error = err;
        return false;
    }
    return fileutil::writeAtomic(destination, bytes, error);
}

bool BackupManager::restore(const QString &backupId, QString *error, bool backupCurrentFirst, bool allowReadOnly)
{
    const auto e = find(backupId);
    if (!e) {
        if (error) *error = QStringLiteral("Backup not found.");
        return false;
    }
    QString err;
    const QByteArray bytes = readBackup(backupId, &err);
    if (!err.isEmpty()) {
        if (error) *error = err;
        return false;
    }
    if (backupCurrentFirst && QFile::exists(e->originalPath)) {
        QByteArray current;
        if (fileutil::readAll(e->originalPath, &current, &err) && current != bytes) {
            if (!createFromBytes(e->originalPath, current, QStringLiteral("Before restore"), QString(), &err)) {
                if (error) *error = QStringLiteral("Could not back up the current file before restoring: %1").arg(err);
                return false;
            }
        }
    }
    QDir().mkpath(QFileInfo(e->originalPath).absolutePath());
    const bool wasReadOnly = QFile::exists(e->originalPath) && fileutil::isReadOnly(e->originalPath);
    if (wasReadOnly) {
        if (!allowReadOnly) {
            if (error) *error = QStringLiteral("The file is read-only.");
            return false;
        }
        fileutil::setReadOnly(e->originalPath, false);
    }
    const bool ok = fileutil::writeAtomic(e->originalPath, bytes, error);
    if (wasReadOnly)
        fileutil::setReadOnly(e->originalPath, true);
    return ok;
}

bool BackupManager::remove(const QString &backupId, QString *error)
{
    QMutexLocker lock(&m_mutex);
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].id == backupId) {
            if (QFile::exists(m_entries[i].backupPath) && !QFile::remove(m_entries[i].backupPath)) {
                if (error) *error = QStringLiteral("Could not delete %1").arg(QDir::toNativeSeparators(m_entries[i].backupPath));
                return false;
            }
            m_entries.removeAt(i);
            return saveIndexLocked(error);
        }
    }
    if (error) *error = QStringLiteral("Backup not found.");
    return false;
}

QList<BackupEntry> BackupManager::entries() const
{
    QMutexLocker lock(&m_mutex);
    QList<BackupEntry> out = m_entries;
    std::sort(out.begin(), out.end(), [](const BackupEntry &a, const BackupEntry &b) { return a.created > b.created; });
    return out;
}

QList<BackupEntry> BackupManager::entriesFor(const QString &originalPath) const
{
    QList<BackupEntry> out;
    for (const BackupEntry &e : entries())
        if (fileutil::samePath(e.originalPath, originalPath))
            out.append(e);
    return out;
}

std::optional<BackupEntry> BackupManager::find(const QString &backupId) const
{
    QMutexLocker lock(&m_mutex);
    for (const BackupEntry &e : m_entries)
        if (e.id == backupId)
            return e;
    return std::nullopt;
}

qint64 BackupManager::totalSize() const
{
    QMutexLocker lock(&m_mutex);
    qint64 total = 0;
    for (const BackupEntry &e : m_entries)
        total += e.size;
    return total;
}

int BackupManager::prune(int maxPerFile)
{
    if (maxPerFile <= 0)
        return 0;
    QHash<QString, QList<BackupEntry>> byFile;
    for (const BackupEntry &e : entries()) // newest first
        byFile[fileutil::normalizedPath(e.originalPath)].append(e);
    int removed = 0;
    for (auto it = byFile.cbegin(); it != byFile.cend(); ++it) {
        const auto &list = it.value();
        for (int i = maxPerFile; i < list.size(); ++i)
            removed += remove(list[i].id, nullptr) ? 1 : 0;
    }
    return removed;
}

} // namespace r6
