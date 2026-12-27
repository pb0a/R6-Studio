#include "core/online/LibrarySync.h"

#include "core/online/OnlineFormat.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QUuid>

namespace r6::online {

namespace {
constexpr int kServerPageLimit = 1000; // the server returns at most this many library items
constexpr int kMaxPasses = 3;
constexpr int kMaxRateWaits = 8;
} // namespace

// ----------------------------------------------------------------------------- planning

QList<SyncAction> planSync(const QHash<QString, QByteArray> &local, const QHash<QString, ServerItem> &server,
                           const QHash<QString, QByteArray> &serverHashes, const QHash<QString, SyncRecord> &state)
{
    QSet<QString> ids;
    for (auto it = local.begin(); it != local.end(); ++it) ids.insert(it.key());
    for (auto it = server.begin(); it != server.end(); ++it) ids.insert(it.key());
    for (auto it = state.begin(); it != state.end(); ++it) ids.insert(it.key());
    QStringList sorted(ids.begin(), ids.end());
    sorted.sort(); // deterministic order

    QList<SyncAction> out;
    for (const QString &id : sorted) {
        const bool L = local.contains(id);
        const bool S = server.contains(id);
        const bool T = state.contains(id);
        if (L && S && T) {
            const bool localChanged = local.value(id) != state.value(id).hash;
            const bool remoteChanged = server.value(id).revision != state.value(id).revision;
            if (localChanged && remoteChanged)
                out.append({SyncOp::Conflict, id, {}});
            else if (localChanged)
                out.append({SyncOp::Push, id, state.value(id).revision});
            else if (remoteChanged)
                out.append({SyncOp::Pull, id, {}});
        } else if (L && S) { // never synced from this PC, but the server has the same id
            out.append({local.value(id) == serverHashes.value(id) ? SyncOp::Adopt : SyncOp::Conflict, id, {}});
        } else if (L && T) { // the server no longer has it: deleted on another device
            out.append({local.value(id) != state.value(id).hash ? SyncOp::Push : SyncOp::DeleteLocal, id, {}});
        } else if (L) {
            out.append({SyncOp::Push, id, {}});
        } else if (S && T) { // deleted on this PC
            if (server.value(id).revision != state.value(id).revision)
                out.append({SyncOp::Pull, id, {}}); // edited elsewhere after: keep it
            else
                out.append({SyncOp::DeleteRemote, id, state.value(id).revision});
        } else if (S) {
            out.append({SyncOp::Pull, id, {}});
        } else {
            out.append({SyncOp::Forget, id, {}});
        }
    }
    return out;
}

int protectAgainstMassDeletion(QList<SyncAction> &actions, int syncedCount)
{
    int remote = 0, local = 0;
    for (const SyncAction &a : actions) {
        remote += a.op == SyncOp::DeleteRemote;
        local += a.op == SyncOp::DeleteLocal;
    }
    auto massive = [syncedCount](int n) { return n > 3 && n * 2 > syncedCount; };
    int restored = 0;
    for (SyncAction &a : actions) {
        if (a.op == SyncOp::DeleteRemote && massive(remote)) {
            a = {SyncOp::Pull, a.id, {}}; // bring them back to this PC
            ++restored;
        } else if (a.op == SyncOp::DeleteLocal && massive(local)) {
            a = {SyncOp::Push, a.id, {}}; // put them back online
            ++restored;
        }
    }
    return restored;
}

// ----------------------------------------------------------------------------- engine

struct LibrarySync::Run
{
    QHash<QString, ServerItem> server;
    QList<SyncAction> actions;
    int index = 0;
    bool truncated = false;
    bool localChanged = false;
    int rateWaits = 0;
    int pushed = 0, pulled = 0, deletedHere = 0, deletedThere = 0, conflicts = 0;
};

LibrarySync::LibrarySync(OnlineSession &session, PresetStore &presets, QString stateFile, QObject *parent)
    : QObject(parent), m_session(session), m_presets(presets), m_stateFile(std::move(stateFile))
{
}

void LibrarySync::loadState()
{
    m_state.clear();
    m_stateUser.clear();
    QFile f(m_stateFile);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.read(8 * 1024 * 1024)).object();
    // The record belongs to one account on one server. Another account starts fresh.
    if (o.value(QStringLiteral("user")).toString() != m_session.user().id || o.value(QStringLiteral("server")).toString() != m_session.server().toString())
        return;
    m_stateUser = m_session.user().id;
    m_lastSync = QDateTime::fromString(o.value(QStringLiteral("lastSync")).toString(), Qt::ISODate);
    const QJsonObject items = o.value(QStringLiteral("items")).toObject();
    for (auto it = items.begin(); it != items.end(); ++it) {
        const QJsonObject r = it.value().toObject();
        if (isValidClientId(it.key()))
            m_state.insert(it.key(), {static_cast<qint64>(r.value(QStringLiteral("rev")).toDouble()), r.value(QStringLiteral("hash")).toString().toLatin1()});
    }
}

void LibrarySync::saveState() const
{
    QJsonObject items;
    for (auto it = m_state.begin(); it != m_state.end(); ++it)
        items.insert(it.key(), QJsonObject{{QStringLiteral("rev"), static_cast<double>(it.value().revision)}, {QStringLiteral("hash"), QString::fromLatin1(it.value().hash)}});
    const QJsonObject o{{QStringLiteral("format"), QStringLiteral("r6studio-sync")},
                        {QStringLiteral("version"), 1},
                        {QStringLiteral("server"), m_session.server().toString()},
                        {QStringLiteral("user"), m_session.user().id},
                        {QStringLiteral("lastSync"), m_lastSync.isValid() ? m_lastSync.toString(Qt::ISODate) : QString()},
                        {QStringLiteral("items"), items}};
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    fileutil::writeAtomic(m_stateFile, QJsonDocument(o).toJson(QJsonDocument::Compact), nullptr);
}

void LibrarySync::sync()
{
    if (m_running) {
        m_again = true;
        return;
    }
    m_passes = 0;
    startPass();
}

void LibrarySync::startPass()
{
    if (!m_session.signedIn()) {
        Q_EMIT finished(false, QStringLiteral("Sign in to sync."));
        return;
    }
    if (!m_localHealthy) {
        m_lastError = QStringLiteral("Sync is paused because presets.json could not be read. Fix or restore the file, then restart R6 STUDIO.");
        Q_EMIT finished(false, m_lastError);
        return;
    }
    ++m_passes;
    m_running = true;
    m_again = false;
    m_skipped.clear();
    loadState();
    Q_EMIT started();
    auto run = std::make_shared<Run>();
    m_session.get(QStringLiteral("/v1/library?kind=preset"), OnlineSession::Auth::Required, [this, run](const ApiResult &r) {
        if (!r.ok()) {
            done(run, false, r.message);
            return;
        }
        const QJsonArray items = r.json.value(QStringLiteral("items")).toArray();
        run->truncated = items.size() >= kServerPageLimit;
        QHash<QString, QByteArray> serverHashes;
        for (const QJsonValue &v : items) {
            const QJsonObject o = v.toObject();
            ServerItem s{o.value(QStringLiteral("clientId")).toString(), o.value(QStringLiteral("name")).toString(),
                         o.value(QStringLiteral("payload")).toObject(), static_cast<qint64>(o.value(QStringLiteral("revision")).toDouble())};
            if (o.value(QStringLiteral("kind")).toString() != QLatin1String("preset") || o.value(QStringLiteral("deleted")).toBool() || !isValidClientId(s.clientId))
                continue;
            if (const auto p = presetFromLibrary(s.clientId, s.name, s.payload))
                serverHashes.insert(s.clientId, syncHash(*p));
            run->server.insert(s.clientId, s);
        }
        QHash<QString, QByteArray> local;
        for (const Preset &p : m_presets.presets()) {
            if (isValidClientId(p.id))
                local.insert(p.id, syncHash(p));
            else
                m_skipped << QStringLiteral("%1: its id cannot be synced").arg(p.name);
        }
        run->actions = planSync(local, run->server, serverHashes, m_state);
        if (const int restored = protectAgainstMassDeletion(run->actions, m_state.size()))
            m_skipped << QStringLiteral("%1 presets were missing on one side all at once, so they were restored instead of deleted. "
                                        "Delete them again (a few at a time) if that was intended.")
                             .arg(restored);
        step(run);
    }, this);
}

void LibrarySync::putLocal(const Preset &p)
{
    m_presets.putSynced(p);
}

void LibrarySync::removeLocal(const QString &id)
{
    m_presets.remove(id);
}

void LibrarySync::step(const std::shared_ptr<Run> &run)
{
    if (!m_session.signedIn()) {
        done(run, false, QStringLiteral("Signed out during sync."));
        return;
    }
    while (run->index < run->actions.size()) {
        const SyncAction a = run->actions.at(run->index++);
        const QString path = QStringLiteral("/v1/library/preset/") + QString::fromLatin1(QUrl::toPercentEncoding(a.id));
        switch (a.op) {
        case SyncOp::Adopt:
            if (const Preset *p = m_presets.find(a.id))
                m_state.insert(a.id, {run->server.value(a.id).revision, syncHash(*p)});
            continue;
        case SyncOp::Forget:
            m_state.remove(a.id);
            continue;
        case SyncOp::DeleteLocal:
            if (run->truncated)
                continue; // the list may be incomplete: never delete on that basis
            removeLocal(a.id);
            m_state.remove(a.id);
            run->localChanged = true;
            ++run->deletedHere;
            continue;
        case SyncOp::Pull:
        case SyncOp::Conflict: {
            const ServerItem s = run->server.value(a.id);
            const auto incoming = presetFromLibrary(s.clientId, s.name, s.payload);
            if (!incoming) {
                m_skipped << QStringLiteral("%1: the server copy could not be read").arg(s.name);
                continue;
            }
            if (a.op == SyncOp::Conflict) {
                // Both sides changed: keep this PC's version as a separate preset (uploaded next pass).
                if (const Preset *mine = m_presets.find(a.id)) {
                    Preset copy = *mine;
                    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    copy.name = mine->name.left(66) + QStringLiteral(" (this PC)");
                    putLocal(copy);
                    m_again = true;
                    ++run->conflicts;
                }
            }
            Preset merged = *incoming;
            if (const Preset *existing = m_presets.find(a.id))
                merged.origin = existing->origin;
            putLocal(merged);
            if (const Preset *now = m_presets.find(a.id))
                m_state.insert(a.id, {s.revision, syncHash(*now)});
            run->localChanged = true;
            ++run->pulled;
            continue;
        }
        case SyncOp::Push: {
            const Preset *p = m_presets.find(a.id);
            if (!p)
                continue;
            if (!hasAnySensitivity(p->settings)) {
                m_skipped << QStringLiteral("%1: has no sensitivity values").arg(p->name);
                continue;
            }
            QJsonObject body{{QStringLiteral("name"), libraryName(*p)}, {QStringLiteral("payload"), libraryPayload(*p)}};
            if (a.baseRevision)
                body.insert(QStringLiteral("baseRevision"), static_cast<double>(*a.baseRevision));
            const QByteArray hash = syncHash(*p);
            const QString name = p->name;
            m_session.request("PUT", path, body, OnlineSession::Auth::Required, [this, run, a, hash, name](const ApiResult &r) {
                if (r.ok()) {
                    m_state.insert(a.id, {static_cast<qint64>(r.json.value(QStringLiteral("item")).toObject().value(QStringLiteral("revision")).toDouble()), hash});
                    saveState();
                    ++run->pushed;
                } else if (r.status == 409) {
                    m_again = true; // changed elsewhere meanwhile: the next pass keeps both versions
                } else if (r.status == 429 && run->rateWaits < kMaxRateWaits) {
                    ++run->rateWaits;
                    --run->index;
                    QTimer::singleShot(15000, this, [this, run] { step(run); });
                    return;
                } else if (r.status == 400 || r.status == 413) {
                    m_skipped << QStringLiteral("%1: %2").arg(name, r.message);
                } else {
                    done(run, false, r.message);
                    return;
                }
                step(run);
            }, this);
            return;
        }
        case SyncOp::DeleteRemote: {
            QString p = path;
            if (a.baseRevision)
                p += QStringLiteral("?baseRevision=%1").arg(*a.baseRevision);
            m_session.request("DELETE", p, {}, OnlineSession::Auth::Required, [this, run, a](const ApiResult &r) {
                if (r.ok() || r.status == 404) {
                    m_state.remove(a.id);
                    saveState();
                    ++run->deletedThere;
                } else if (r.status == 409) {
                    m_again = true; // edited elsewhere after: the next pass downloads it again
                } else if (r.status == 429 && run->rateWaits < kMaxRateWaits) {
                    ++run->rateWaits;
                    --run->index;
                    QTimer::singleShot(15000, this, [this, run] { step(run); });
                    return;
                } else {
                    done(run, false, r.message);
                    return;
                }
                step(run);
            }, this);
            return;
        }
        }
    }
    done(run, true, {});
}

void LibrarySync::done(const std::shared_ptr<Run> &run, bool ok, const QString &error)
{
    m_running = false;
    if (ok)
        m_lastSync = QDateTime::currentDateTime();
    saveState();
    if (run->localChanged && m_localChanged) {
        m_applying = true;
        m_localChanged();
        m_applying = false;
    }
    m_lastError = ok ? QString() : error;
    QString summary;
    if (!ok) {
        summary = error;
    } else {
        QStringList parts;
        if (run->pushed) parts << QStringLiteral("%1 uploaded").arg(run->pushed);
        if (run->pulled) parts << QStringLiteral("%1 downloaded").arg(run->pulled);
        if (run->deletedHere) parts << QStringLiteral("%1 removed here").arg(run->deletedHere);
        if (run->deletedThere) parts << QStringLiteral("%1 removed online").arg(run->deletedThere);
        if (run->conflicts) parts << QStringLiteral("%1 edited on two devices (both kept)").arg(run->conflicts);
        summary = parts.isEmpty() ? QStringLiteral("Everything is up to date.") : parts.join(QStringLiteral(", ")) + QLatin1Char('.');
    }
    if (ok && m_again && m_passes < kMaxPasses) {
        Q_EMIT finished(true, summary);
        QTimer::singleShot(0, this, &LibrarySync::startPass);
        return;
    }
    Q_EMIT finished(ok, summary);
}

} // namespace r6::online
