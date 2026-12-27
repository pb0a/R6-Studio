#include "core/online/CommunityClient.h"

#include "core/ini/IniDocument.h"
#include "core/ini/SiegeKeys.h"
#include "core/online/OnlineFormat.h"
#include "core/utilities/FileUtil.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QRegularExpression>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>

namespace r6::online {

namespace {
constexpr int kPixmapCacheKb = 8 * 1024;
constexpr int kFileCacheKb = 2 * 1024;
constexpr int kMaxOwnPosts = 500;
/// Pictures from others are at most kPictureSide wide; refuse anything that claims to be far larger.
constexpr int kMaxDecodeSide = 4096;
} // namespace

namespace rules {

QString nameProblem(const QString &name)
{
    const QString n = name.simplified();
    if (n.size() < kNameMin)
        return QStringLiteral("Type a username.");
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._-]*$"));
    if (n.size() > kNameMax || !ok.match(n).hasMatch())
        return QStringLiteral("Usernames use letters, numbers, spaces and . _ -");
    return {};
}

std::optional<QUrl> shopLink(const QString &text)
{
    QString t = text.trimmed();
    if (t.isEmpty() || t.size() > kLinkMax || t.contains(QRegularExpression(QStringLiteral("\\s"))))
        return std::nullopt;
    if (!t.contains(QStringLiteral("://")))
        t.prepend(QStringLiteral("https://"));
    const QUrl u(t, QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http")) || !u.userInfo().isEmpty())
        return std::nullopt;
    // A real site name: no "localhost", no numeric addresses on someone's own network.
    static const QRegularExpression site(QStringLiteral("^([a-z0-9]([a-z0-9-]*[a-z0-9])?\\.)+[a-z][a-z0-9-]*[a-z0-9]$"));
    if (!site.match(u.host(QUrl::FullyEncoded).toLower()).hasMatch())
        return std::nullopt;
    return u;
}

QString linkSite(const QUrl &url)
{
    const QString h = url.host(QUrl::FullyEncoded).toLower(); // encoded, so look-alike letters show
    return h.startsWith(QLatin1String("www.")) ? h.mid(4) : h;
}

QByteArray shareableIni(const IniDocument &doc)
{
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_]{1,64}$"));
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9 .,+_-]{0,64}$"));
    QByteArray out;
    QString section;
    for (const auto &e : doc.entries()) {
        if (!word.match(e.section).hasMatch() || !word.match(e.key).hasMatch() || !plain.match(e.value).hasMatch())
            continue;
        if (categorize(e.section, e.key) == Category::System || e.section.compare(QLatin1String("ONLINE"), Qt::CaseInsensitive) == 0)
            continue;
        if (e.section != section) {
            section = e.section;
            out += (out.isEmpty() ? "[" : "\r\n[") + section.toLatin1() + "]\r\n";
        }
        out += e.key.toLatin1() + '=' + e.value.toLatin1() + "\r\n";
    }
    return out;
}

QByteArray shareablePicture(const QString &path, QString *error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setDecideFormatFromContent(true);
    QSize size = reader.size();
    if (size.isValid() && std::max(size.width(), size.height()) > kPictureSide)
        reader.setScaledSize(size.scaled(kPictureSide, kPictureSide, Qt::KeepAspectRatio)); // never holds the full photo
    const QImage image = reader.read();
    if (image.isNull()) {
        if (error)
            *error = QStringLiteral("That picture can't be opened. Try a PNG or JPG.");
        return {};
    }
    QImage scaled = std::max(image.width(), image.height()) > kPictureSide
                        ? image.scaled(kPictureSide, kPictureSide, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                        : image;
    QImage flat(scaled.size(), QImage::Format_RGB32); // a new image carries none of the file's hidden text
    flat.fill(Qt::white);
    QPainter p(&flat);
    p.drawImage(0, 0, scaled);
    p.end();
    for (int quality : {85, 70, 50, 30}) {
        QByteArray out;
        QBuffer buffer(&out);
        buffer.open(QIODevice::WriteOnly);
        if (flat.save(&buffer, "JPG", quality) && out.size() <= kPictureBytes)
            return out;
    }
    if (error)
        *error = QStringLiteral("That picture is too big.");
    return {};
}

} // namespace rules

CommunityClient::CommunityClient(OnlineSession &session, const QUrl &server, QString identityFile, QObject *parent)
    : QObject(parent), m_session(session), m_server(server), m_file(std::move(identityFile)), m_pixmaps(kPixmapCacheKb), m_files(kFileCacheKb)
{
    const Identity i = load();
    m_mine = QSet<QString>(i.posts.begin(), i.posts.end());
}

bool CommunityClient::isId(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    return re.match(s).hasMatch();
}

QUrl CommunityClient::url(const QString &path) const { return QUrl(m_server.toString() + QStringLiteral("/v1/community/") + path); }

// ----------------------------------------------------------------------------- who this PC is

CommunityClient::Identity CommunityClient::load() const
{
    Identity i;
    QByteArray bytes;
    if (!fileutil::readAll(m_file, &bytes, nullptr))
        return i;
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();
    i.key = o.value(QStringLiteral("key")).toString().toLatin1();
    i.username = o.value(QStringLiteral("username")).toString().left(rules::kNameMax);
    for (const QJsonValue &v : o.value(QStringLiteral("posts")).toArray())
        if (isId(v.toString()))
            i.posts << v.toString();
    return i;
}

bool CommunityClient::save(const Identity &i, QString *error) const
{
    const QJsonObject o{{QStringLiteral("key"), QString::fromLatin1(i.key)},
                        {QStringLiteral("username"), i.username},
                        {QStringLiteral("posts"), QJsonArray::fromStringList(i.posts)}};
    return fileutil::writeAtomic(m_file, QJsonDocument(o).toJson(QJsonDocument::Compact), error);
}

QString CommunityClient::username() const { return load().username; }

// ----------------------------------------------------------------------------- requests

void CommunityClient::list(Kind kind, const QString &search, const QString &before, int limit, Callback cb)
{
    QUrl u = url(name(kind));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("limit"), QString::number(limit));
    if (!search.isEmpty())
        q.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(search)));
    if (!before.isEmpty())
        q.addQueryItem(QStringLiteral("before"), QString::fromLatin1(QUrl::toPercentEncoding(before)));
    u.setQuery(q);
    m_session.getUrl(u, std::move(cb), this);
}

void CommunityClient::pulse(Callback cb) { m_session.getUrl(url(QStringLiteral("pulse")), std::move(cb), this); }

void CommunityClient::ini(const QString &id, Callback cb)
{
    if (isId(id))
        m_session.getUrl(url(QStringLiteral("settings/%1/ini").arg(id)), std::move(cb), this);
}

void CommunityClient::post(Kind kind, QJsonObject body, Callback cb)
{
    Identity i = load();
    i.username = body.value(QStringLiteral("username")).toString();
    if (i.key.isEmpty())
        i.key = randomToken(32).toLatin1();
    // Saved before sending: a post whose key was lost could never be deleted, and its name never used again.
    QString err;
    if (!save(i, &err)) {
        ApiResult r;
        r.message = err;
        QTimer::singleShot(0, this, [cb = std::move(cb), r] { cb(r); });
        return;
    }
    m_session.requestUrl("POST", url(name(kind)), body, {{"X-R6-Key", i.key}}, [this, cb = std::move(cb)](const ApiResult &r) {
        const QString id = r.json.value(QStringLiteral("id")).toString();
        if (r.ok() && isId(id)) {
            Identity now = load();
            now.posts << id;
            if (now.posts.size() > kMaxOwnPosts)
                now.posts.removeFirst();
            save(now, nullptr);
            m_mine.insert(id);
        }
        cb(r);
    }, this);
}

void CommunityClient::remove(Kind kind, const QString &id, Callback cb)
{
    if (isId(id))
        m_session.requestUrl("DELETE", url(name(kind) + QLatin1Char('/') + id), {}, {{"X-R6-Key", load().key}}, std::move(cb), this);
}

void CommunityClient::report(Kind kind, const QString &id, Callback cb)
{
    if (isId(id))
        m_session.requestUrl("POST", url(QStringLiteral("%1/%2/report").arg(name(kind), id)), {}, {}, std::move(cb), this);
}

void CommunityClient::checkModerator(std::function<void()> changed)
{
    const QByteArray key = load().key;
    if (key.isEmpty())
        return;
    m_session.requestUrl("GET", url(QStringLiteral("me")), {}, {{"X-R6-Key", key}}, [this, changed = std::move(changed)](const ApiResult &r) {
        const bool now = r.ok() && r.json.value(QStringLiteral("moderator")).toBool();
        if (now != m_moderator) {
            m_moderator = now;
            changed();
        }
    }, this);
}

// ----------------------------------------------------------------------------- pictures

QPixmap CommunityClient::picture(const QString &id, const QSize &pixels)
{
    if (!isId(id) || pixels.isEmpty() || m_broken.contains(id))
        return {};
    const QString key = QStringLiteral("%1/%2x%3").arg(id).arg(pixels.width()).arg(pixels.height());
    if (const QPixmap *p = m_pixmaps.object(key))
        return *p;
    if (const QByteArray *bytes = m_files.object(id)) {
        QBuffer buffer;
        buffer.setData(*bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "jpg");
        const QSize full = reader.size();
        if (!full.isValid() || std::max(full.width(), full.height()) > kMaxDecodeSide) {
            m_broken.insert(id);
            return {};
        }
        // Decoded straight at the size it is shown.
        if (const QSize fit = full.scaled(pixels, Qt::KeepAspectRatio); fit.width() < full.width() || fit.height() < full.height())
            reader.setScaledSize(fit.expandedTo(QSize(1, 1)));
        const QPixmap pix = QPixmap::fromImageReader(&reader);
        if (pix.isNull()) {
            m_broken.insert(id);
            return {};
        }
        m_pixmaps.insert(key, new QPixmap(pix), std::max(1, pix.width() * pix.height() * 4 / 1024));
        return pix;
    }
    if (m_loading.contains(id))
        return {};
    m_loading.insert(id);
    QNetworkRequest req(url(QStringLiteral("pictures/%1.jpg").arg(id)));
    req.setHeader(QNetworkRequest::UserAgentHeader, m_session.userAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = m_session.network()->get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > rules::kPictureBytes * 2)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        m_loading.remove(id);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = status == 200 && reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        if (bytes.isEmpty()) {
            if (status == 404)
                m_broken.insert(id);
            return; // anything else: asked again the next time the card is drawn
        }
        m_files.insert(id, new QByteArray(bytes), int(bytes.size() / 1024 + 1));
        Q_EMIT pictureReady(id);
    });
    return {};
}

} // namespace r6::online
