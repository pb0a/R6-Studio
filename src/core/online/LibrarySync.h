#pragma once

#include "core/online/OnlineSession.h"
#include "core/presets/PresetStore.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

namespace r6::online {

// ----------------------------------------------------------------------------- planning (pure)

/// What this PC knew about an item after the last successful sync.
struct SyncRecord
{
    qint64 revision = 0;  ///< server revision at that time
    QByteArray hash;      ///< syncHash() of the local preset at that time
};

struct ServerItem
{
    QString clientId;
    QString name;
    QJsonObject payload;
    qint64 revision = 0;
};

enum class SyncOp {
    Push,         ///< upload the local preset (baseRevision set = only if the server still has it)
    Pull,         ///< take the server version
    DeleteRemote, ///< deleted on this PC since the last sync
    DeleteLocal,  ///< deleted on another device, unchanged here
    Conflict,     ///< changed on both sides: keep both
    Adopt,        ///< identical on both sides, just remember it
    Forget,       ///< gone everywhere
};

struct SyncAction
{
    SyncOp op;
    QString id;
    std::optional<qint64> baseRevision;
};

/// Decides what to do for every preset. `local` maps preset id -> syncHash; `serverHashes` maps
/// clientId -> syncHash of the server version as a local preset (only used before the first sync).
/// Nothing is ever lost: a preset changed on this PC is never deleted, and when both sides
/// changed, both versions are kept.
QList<SyncAction> planSync(const QHash<QString, QByteArray> &local, const QHash<QString, ServerItem> &server,
                           const QHash<QString, QByteArray> &serverHashes, const QHash<QString, SyncRecord> &state);

/// Safety net: if a pass would delete most synced presets on one side at once (e.g. presets.json
/// was removed by hand, or the account was emptied), it restores them instead of deleting.
/// Returns how many deletions were turned into restores.
int protectAgainstMassDeletion(QList<SyncAction> &actions, int syncedCount);

// ----------------------------------------------------------------------------- engine

/// Keeps the local presets (presets.json) and the account's "My Library" presets in step.
/// The local file stays the source of everything the app does offline; sync only runs when
/// signed in and never blocks the UI.
class LibrarySync : public QObject
{
    Q_OBJECT
public:
    LibrarySync(OnlineSession &session, PresetStore &presets, QString stateFile, QObject *parent = nullptr);

    /// Called after sync changed local presets (so pages can refresh).
    void setLocalChangedHandler(std::function<void()> fn) { m_localChanged = std::move(fn); }

    void sync();
    bool running() const { return m_running; }
    QDateTime lastSync() const { return m_lastSync; }
    QString lastError() const { return m_lastError; }
    /// Presets the server refused (name: reason), from the last run.
    QStringList skipped() const { return m_skipped; }
    /// Sync refuses to run when the local presets could not be read (it would look like deletions).
    void setLocalStoreHealthy(bool ok) { m_localHealthy = ok; }
    /// True while sync itself is writing presets (pages should not schedule another sync).
    bool applying() const { return m_applying; }

Q_SIGNALS:
    void started();
    void finished(bool ok, const QString &summary);

private:
    struct Run;
    void startPass();
    void loadState();
    void saveState() const;
    void step(const std::shared_ptr<Run> &run);
    void done(const std::shared_ptr<Run> &run, bool ok, const QString &error);
    void putLocal(const Preset &p);
    void removeLocal(const QString &id);

    OnlineSession &m_session;
    PresetStore &m_presets;
    QString m_stateFile;
    QString m_stateUser;
    QHash<QString, SyncRecord> m_state;
    std::function<void()> m_localChanged;
    bool m_running = false;
    bool m_applying = false;
    bool m_again = false;
    int m_passes = 0;
    bool m_localHealthy = true;
    QDateTime m_lastSync;
    QString m_lastError;
    QStringList m_skipped;
};

} // namespace r6::online
