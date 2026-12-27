#include "core/online/AppClient.h"

#include "core/online/CommunityClient.h"
#include "core/online/OnlineFormat.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimer>
#include <QUrlQuery>
#include <chrono>

namespace r6::online {

namespace {
using namespace std::chrono_literals;
constexpr auto kEvery = 2min;
constexpr int kContentTurns = 15; ///< without pings, look for changes every half hour
constexpr int kMaxPlayers = 2000;
constexpr qint64 kMaxContentFile = 8 * 1024 * 1024;

QString line(const QJsonValue &v, int max) { return v.toString().simplified().left(max); }
} // namespace

AppContent AppContent::fromJson(const QJsonObject &o)
{
    // Ids the server gives to added players; they can't be mistaken for one that came with the app.
    static const QRegularExpression ours(QStringLiteral("^(pro|creator):web-[0-9a-f-]{36}$"));
    AppContent c;
    c.rev = line(o.value(QStringLiteral("rev")), 40);
    for (const QJsonValue &v : o.value(QStringLiteral("hidden")).toArray())
        if (v.isString())
            c.hidden << v.toString().left(200);
    for (const QJsonValue &v : o.value(QStringLiteral("players")).toArray()) {
        ProPlayer p = ProPlayer::fromJson(v.toObject());
        // Only the two public lists; everything else in Best settings belongs to the person.
        if (p.name.isEmpty() || !ours.match(p.id).hasMatch() || (p.category != profilecat::Pro && p.category != profilecat::Creator))
            continue;
        p.userAdded = p.deletable = false;
        p.filePath.clear();
        if (!rules::shopLink(p.sourceUrl))
            p.sourceUrl.clear();
        c.players << p;
        if (c.players.size() >= kMaxPlayers)
            break;
    }
    const QJsonObject n = o.value(QStringLiteral("news")).toObject();
    if (News news{line(n.value(QStringLiteral("id")), 60), line(n.value(QStringLiteral("title")), 80), line(n.value(QStringLiteral("text")), 300),
                  rules::shopLink(n.value(QStringLiteral("url")).toString())};
        !news.title.isEmpty())
        c.news = news;
    return c;
}

AppClient::AppClient(OnlineSession &session, const QUrl &server, const QString &folder, QObject *parent)
    : QObject(parent), m_session(session), m_server(server), m_idFile(QDir(folder).filePath(QStringLiteral("app-id.txt"))),
      m_contentFile(QDir(folder).filePath(QStringLiteral("app-content.json"))),
      m_communityFile(QDir(folder).filePath(QStringLiteral("community.json"))), m_timer(new QTimer(this))
{
    QByteArray bytes;
    if (fileutil::readAll(m_contentFile, &bytes, nullptr, kMaxContentFile))
        m_content = AppContent::fromJson(QJsonDocument::fromJson(bytes).object());
    connect(m_timer, &QTimer::timeout, this, &AppClient::tick);
}

void AppClient::start(bool sharing)
{
    if (!m_server.isValid() || m_server.isEmpty())
        return;
    m_sharing = sharing;
    m_timer->start(kEvery);
    m_sinceContent = kContentTurns; // not sharing: ask for the content now
    tick();
}

void AppClient::setSharing(bool on)
{
    if (m_sharing == on)
        return;
    m_sharing = on;
    m_opened = false;
    if (on && m_timer->isActive())
        tick();
}

void AppClient::tick()
{
    if (m_sharing) {
        ping();
    } else if (++m_sinceContent >= kContentTurns) {
        m_sinceContent = 0;
        fetchContent();
    }
}

void AppClient::ping()
{
    const QByteArray mine = id();
    if (mine.isEmpty())
        return;
    OnlineSession::Headers headers;
    if (const QByteArray key = communityKey(); !key.isEmpty())
        headers.append({"X-R6-Key", key});
    const QJsonObject body{{QStringLiteral("id"), QString::fromLatin1(mine)}, {QStringLiteral("version"), QStringLiteral(R6_VERSION)}, {QStringLiteral("start"), !m_opened}};
    m_session.requestUrl("POST", QUrl(m_server.toString() + QStringLiteral("/v1/app/ping")), body, headers, [this](const ApiResult &r) {
        if (!r.ok())
            return; // quiet: the next turn tries again
        m_opened = true;
        const QString rev = r.json.value(QStringLiteral("content")).toString();
        if (!rev.isEmpty() && rev != m_content.rev)
            fetchContent();
    }, this);
}

void AppClient::fetchContent()
{
    if (m_fetching)
        return;
    m_fetching = true;
    QUrl url(m_server.toString() + QStringLiteral("/v1/app/content"));
    url.setQuery(QUrlQuery{{QStringLiteral("rev"), m_content.rev}});
    m_session.getUrl(url, [this](const ApiResult &r) {
        m_fetching = false;
        // An answer with only "rev" means: nothing changed.
        if (!r.ok() || !r.json.contains(QStringLiteral("players")))
            return;
        m_content = AppContent::fromJson(r.json);
        fileutil::writeAtomic(m_contentFile, QJsonDocument(r.json).toJson(QJsonDocument::Compact), nullptr);
        Q_EMIT contentChanged();
    }, this);
}

/// Made at the first start and used for nothing else. If it can't be kept, nothing is sent: a new id
/// at every start would count one person many times.
QByteArray AppClient::id()
{
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_-]{43}$"));
    QByteArray bytes;
    if (fileutil::readAll(m_idFile, &bytes, nullptr) && ok.match(QString::fromLatin1(bytes.trimmed())).hasMatch())
        return bytes.trimmed();
    bytes = randomToken(32).toLatin1();
    return fileutil::writeAtomic(m_idFile, bytes, nullptr) ? bytes : QByteArray();
}

QByteArray AppClient::communityKey() const
{
    QByteArray bytes;
    if (!fileutil::readAll(m_communityFile, &bytes, nullptr))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();
    return o.value(QStringLiteral("posts")).toArray().isEmpty() ? QByteArray() : o.value(QStringLiteral("key")).toString().toLatin1();
}

} // namespace r6::online
