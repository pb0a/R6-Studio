#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QMutex>
#include <QString>
#include <optional>

namespace r6 {

struct BackupEntry
{
    QString id;
    QString originalPath;
    QString backupPath;
    QDateTime created;
    QString reason;
    QString sha256;
    qint64 size = 0;
    QString transactionId;
    QString label() const; ///< account folder name of the original file
};

/// Stores byte-exact copies of configuration files before R6 STUDIO modifies them,
/// keeps an index (backups.json) and restores them on request. Thread-safe.
class BackupManager
{
public:
    BackupManager(QString indexPath, QString backupDir);

    void setBackupDir(const QString &dir);
    QString backupDir() const;

    /// Copies `bytes` (the exact content that was read from `originalPath`) into the
    /// backup folder, verifies the copy and records it. Returns nullopt on failure.
    std::optional<BackupEntry> createFromBytes(const QString &originalPath, const QByteArray &bytes,
                                               const QString &reason, const QString &transactionId, QString *error);
    std::optional<BackupEntry> createFromFile(const QString &originalPath, const QString &reason, QString *error);

    /// Restores a backup over its original path (atomically). If `backupCurrentFirst`
    /// the current file is backed up first so the restore itself can be undone.
    bool restore(const QString &backupId, QString *error, bool backupCurrentFirst = true, bool allowReadOnly = true);
    bool restoreTo(const BackupEntry &entry, const QString &destination, QString *error);
    bool remove(const QString &backupId, QString *error);

    QList<BackupEntry> entries() const;
    QList<BackupEntry> entriesFor(const QString &originalPath) const;
    std::optional<BackupEntry> find(const QString &backupId) const;
    QByteArray readBackup(const QString &backupId, QString *error) const;
    qint64 totalSize() const;

    /// Deletes the oldest backups of each file beyond `maxPerFile` (0 = keep all).
    int prune(int maxPerFile);

    bool reload();

private:
    bool saveIndexLocked(QString *error = nullptr) const;
    QString m_indexPath;
    QString m_backupDir;
    QList<BackupEntry> m_entries;
    mutable QMutex m_mutex;
};

} // namespace r6
