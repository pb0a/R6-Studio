#include "core/online/OnlineFormat.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <cmath>

namespace r6::online {

namespace {
bool isLoopbackHost(const QString &host)
{
    if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        return true;
    const QHostAddress a(host);
    return !a.isNull() && a.isLoopback();
}

bool checkUrl(const QUrl &u, QString *error)
{
    auto fail = [&](const QString &m) {
        if (error)
            *error = m;
        return false;
    };
    if (!u.isValid() || u.host().isEmpty())
        return fail(QStringLiteral("Enter an address like https://api.example.com"));
    if (!u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment() || (!u.path().isEmpty() && u.path() != QLatin1String("/")))
        return fail(QStringLiteral("Enter only the server address, without a path."));
    const QString scheme = u.scheme().toLower();
    if (scheme == QLatin1String("https"))
        return true;
    if (scheme == QLatin1String("http") && isLoopbackHost(u.host()))
        return true; // local development server on this PC
    return fail(QStringLiteral("The address must start with https:// (plain http is only allowed for localhost)."));
}

bool inRange(const std::optional<double> &v, double lo, double hi) { return !v || (std::isfinite(*v) && *v >= lo && *v <= hi); }
bool multiplierOk(const std::optional<double> &v) { return !v || (std::isfinite(*v) && *v > 0 && *v <= 1); }

QString clip(QString s, int n)
{
    s = s.trimmed();
    // Control characters (and bidi overrides) are refused by the server; strip them.
    static const QRegularExpression ctl(QStringLiteral("[\\x{0000}-\\x{0008}\\x{000B}-\\x{001F}\\x{007F}\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}]"));
    s.remove(ctl);
    return s.left(n);
}
} // namespace

std::optional<QUrl> normalizeServerUrl(const QString &text, QString *error)
{
    QString t = text.trimmed();
    while (t.endsWith(QLatin1Char('/')))
        t.chop(1);
    const QUrl u(t, QUrl::StrictMode);
    if (!checkUrl(u, error))
        return std::nullopt;
    QUrl out;
    out.setScheme(u.scheme().toLower());
    out.setHost(u.host().toLower());
    if (u.port() > 0)
        out.setPort(u.port());
    return out;
}

bool isAllowedWebUrl(const QUrl &url)
{
    QUrl origin = url;
    origin.setPath(QString());
    origin.setQuery(QString());
    origin.setFragment(QString());
    return url.userInfo().isEmpty() && checkUrl(origin, nullptr);
}

QString randomToken(int bytes)
{
    QByteArray buf(bytes, Qt::Uninitialized);
    // QRandomGenerator::system() reads the operating system's cryptographic generator.
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(buf.data()), bytes / 4);
    if (const int rest = bytes % 4) {
        const quint32 extra = QRandomGenerator::system()->generate();
        memcpy(buf.data() + bytes - rest, &extra, rest);
    }
    return QString::fromLatin1(buf.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString pkceChallenge(const QString &verifier)
{
    const QByteArray digest = QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QStringList sanitizeProfile(SensitivityProfile &p)
{
    QStringList removed;
    auto check = [&](auto &field, bool ok, const char *name) {
        if (!ok) {
            field.reset();
            removed << QString::fromLatin1(name);
        }
    };
    check(p.dpi, !p.dpi || (*p.dpi >= 50 && *p.dpi <= 64000), "dpi");
    check(p.horizontal, inRange(p.horizontal, 1, 100), "horizontal");
    check(p.vertical, inRange(p.vertical, 1, 100), "vertical");
    check(p.multiplier, multiplierOk(p.multiplier), "multiplier");
    check(p.fov, inRange(p.fov, 60, 90), "fov");
    check(p.adsGlobal, inRange(p.adsGlobal, 0, 200), "adsGlobal");
    check(p.adsMultiplier, multiplierOk(p.adsMultiplier), "adsMultiplier");
    check(p.xFactorAiming, multiplierOk(p.xFactorAiming), "xFactorAiming");
    check(p.legacyAds, inRange(p.legacyAds, 0, 200), "legacyAds");
    check(p.overall, inRange(p.overall, 1, 100), "overall");
    for (int i = 0; i < kScopeCount; ++i)
        check(p.adsScopes[i], inRange(p.adsScopes[i], 0, 200), scopes()[i].id);
    static const QRegularExpression aspect(QStringLiteral("^\\d{1,2}:\\d{1,2}$"));
    if (!p.aspectRatio.isEmpty() && !aspect.match(p.aspectRatio).hasMatch()) {
        p.aspectRatio.clear();
        removed << QStringLiteral("aspectRatio");
    }
    return removed;
}

bool hasAnySensitivity(const SensitivityProfile &p)
{
    if (p.horizontal || p.multiplier || p.adsGlobal)
        return true;
    for (const auto &s : p.adsScopes)
        if (s)
            return true;
    return false;
}

bool isValidClientId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9:_.{}-]{1,80}$"));
    return re.match(id).hasMatch();
}

QString libraryName(const Preset &p)
{
    const QString n = clip(p.name, 80);
    return n.isEmpty() ? QStringLiteral("Preset") : n;
}

QJsonObject libraryPayload(const Preset &p)
{
    SensitivityProfile s = p.settings;
    sanitizeProfile(s);
    QJsonArray tags;
    for (const QString &t : p.tags) {
        const QString c = clip(t, 30);
        if (!c.isEmpty() && tags.size() < 20)
            tags.append(c);
    }
    return QJsonObject{
        {QStringLiteral("settings"), s.toJson()},
        {QStringLiteral("description"), clip(p.description, 2000)},
        {QStringLiteral("category"), clip(p.category, 40)},
        {QStringLiteral("tags"), tags},
        {QStringLiteral("favorite"), p.favorite},
    };
}

QByteArray syncHash(const Preset &p)
{
    // QJsonObject keeps keys sorted, so the compact form is canonical.
    const QJsonObject o{{QStringLiteral("name"), libraryName(p)}, {QStringLiteral("payload"), libraryPayload(p)}};
    return QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex();
}

std::optional<Preset> presetFromLibrary(const QString &clientId, const QString &name, const QJsonObject &payload)
{
    if (!isValidClientId(clientId) || !payload.value(QStringLiteral("settings")).isObject())
        return std::nullopt;
    Preset p;
    p.id = clientId;
    p.name = clip(name, 80);
    if (p.name.isEmpty())
        p.name = QStringLiteral("Preset");
    p.description = clip(payload.value(QStringLiteral("description")).toString(), 2000);
    p.category = clip(payload.value(QStringLiteral("category")).toString(), 40);
    for (const QJsonValue &t : payload.value(QStringLiteral("tags")).toArray()) {
        const QString c = clip(t.toString(), 30);
        if (!c.isEmpty() && p.tags.size() < 20)
            p.tags << c;
    }
    p.favorite = payload.value(QStringLiteral("favorite")).toBool();
    p.settings = SensitivityProfile::fromJson(payload.value(QStringLiteral("settings")).toObject());
    sanitizeProfile(p.settings);
    p.origin = QStringLiteral("sync");
    return p;
}

QStringList postTags(const QStringList &tags)
{
    static const QRegularExpression ok(QStringLiteral("^[a-z0-9][a-z0-9-]{0,19}$"));
    QStringList out;
    for (QString t : tags) {
        t = t.trimmed().toLower();
        t.replace(QLatin1Char(' '), QLatin1Char('-'));
        t.remove(QRegularExpression(QStringLiteral("[^a-z0-9-]")));
        while (t.startsWith(QLatin1Char('-')))
            t.remove(0, 1);
        t = t.left(20);
        if (ok.match(t).hasMatch() && !out.contains(t))
            out << t;
        if (out.size() == 8)
            break;
    }
    return out;
}

} // namespace r6::online
