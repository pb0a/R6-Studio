// Tests for the optional online layer (r6online). The live test at the end runs only when
// R6_ONLINE_TEST_API points at a local development server with DEV_FAKE_DISCORD=true, e.g.
//   set R6_ONLINE_TEST_API=http://localhost:4000
#include "core/ini/IniDocument.h"
#include "core/online/AccountNames.h"
#include "core/online/AppClient.h"
#include "core/online/CommunityClient.h"
#include "core/online/CredentialStore.h"
#include "core/online/LibrarySync.h"
#include "core/online/LoopbackReceiver.h"
#include "core/online/OnlineFormat.h"
#include "core/online/OnlineSession.h"
#include "core/online/Updates.h"
#include "core/presets/PresetStore.h"
#include "update_state.h"

#include <bcrypt.h>

#include <QImage>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>
#include <chrono>
#include <future>

using namespace r6;
using namespace r6::online;

namespace {
Preset makePreset(const QString &id, const QString &name, double h)
{
    Preset p;
    p.id = id;
    p.name = name;
    p.settings.dpi = 800;
    p.settings.horizontal = h;
    p.settings.vertical = h;
    p.settings.multiplier = 0.02;
    return p;
}
/// A scripted "browser" for the dev server: follows the sign-in redirects and picks a dev persona
/// on the fake Discord page, exactly like a person clicking through it.
class ScriptedBrowser
{
public:
    explicit ScriptedBrowser(QString persona) : m_persona(std::move(persona))
    {
        m_nam.setCookieJar(new QNetworkCookieJar(&m_nam));
        m_nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    }
    void attach(OnlineSession &session)
    {
        session.setUrlOpener([this](const QUrl &u) {
            QTimer::singleShot(0, [this, u] { follow(u, 0); });
            return true;
        });
    }

private:
    void follow(QUrl url, int hops)
    {
        if (hops > 6)
            return;
        if (url.path() == QLatin1String("/v1/dev/fake-discord")) {
            const QUrlQuery q(url);
            QUrl cb(q.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
            cb.setQuery(QStringLiteral("code=dev-persona-%1&state=%2").arg(m_persona, q.queryItemValue(QStringLiteral("state"))));
            url = cb;
        }
        QNetworkReply *r = m_nam.get(QNetworkRequest(url));
        QObject::connect(r, &QNetworkReply::finished, r, [this, r, hops] {
            r->deleteLater();
            const QUrl next = r->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            if (next.isValid())
                follow(r->url().resolved(next), hops + 1);
        });
    }
    QString m_persona;
    QNetworkAccessManager m_nam;
};
} // namespace

class OnlineTests : public QObject
{
    Q_OBJECT
private slots:
    void pkceMatchesRfc7636()
    {
        // RFC 7636 Appendix B.
        QCOMPARE(pkceChallenge(QStringLiteral("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")), QStringLiteral("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
        const QString v = randomToken(32);
        QCOMPARE(v.size(), 43);
        QVERIFY(QRegularExpression(QStringLiteral("^[A-Za-z0-9_-]+$")).match(v).hasMatch());
        QVERIFY(randomToken(32) != v);
        QCOMPARE(randomToken(24).size(), 32);
    }

    void contentFromTheServerIsChecked()
    {
        const QString id = QStringLiteral("creator:web-0b9f7a52-3c7e-4f1a-9d53-2f0f6f1f7c11");
        const QJsonObject good{{QStringLiteral("id"), id}, {QStringLiteral("name"), QStringLiteral("Kestrel")}, {QStringLiteral("category"), QStringLiteral("creator")},
                               {QStringLiteral("dpi"), 800}, {QStringLiteral("horizontal"), 9}, {QStringLiteral("sourceUrl"), QString()}};
        QJsonObject noName = good, wrongList = good, badId = good, badLink = good;
        noName.insert(QStringLiteral("name"), QString());
        wrongList.insert(QStringLiteral("category"), QStringLiteral("custom"));
        badId.insert(QStringLiteral("id"), QStringLiteral("../x"));
        badLink.insert(QStringLiteral("source"), QJsonObject{{QStringLiteral("url"), QStringLiteral("file:///C:/Windows")}});
        const AppContent c = AppContent::fromJson({{QStringLiteral("rev"), QStringLiteral("abc")},
                                                   {QStringLiteral("hidden"), QJsonArray{QStringLiteral("brid-falcons-esports"), 4}},
                                                   {QStringLiteral("players"), QJsonArray{good, noName, wrongList, badId, badLink}},
                                                   {QStringLiteral("news"), QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("title"), QStringLiteral("Two\nnew tabs")},
                                                                                        {QStringLiteral("url"), QStringLiteral("javascript:alert(1)")}}}});
        QCOMPARE(c.rev, QStringLiteral("abc"));
        QCOMPARE(c.hidden, QStringList{QStringLiteral("brid-falcons-esports")});
        QCOMPARE(c.players.size(), 2);
        QCOMPARE(c.players[0].id, id);
        QVERIFY(!c.players[0].canEdit());
        QCOMPARE(*c.players[0].settings.dpi, 800);
        QVERIFY(c.players[1].sourceUrl.isEmpty());
        QCOMPARE(c.news->title, QStringLiteral("Two new tabs"));
        QVERIFY(!c.news->link);
        QVERIFY(!AppContent::fromJson({}).news);
    }

    void appSaysItIsOpenOnlyWhenAllowed()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QList<QByteArray> asked;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            auto got = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::readyRead, s, [&asked, s, got] {
                *got += s->readAll();
                const qsizetype head = got->indexOf("\r\n\r\n");
                if (head < 0 || (got->startsWith("POST") && !got->endsWith('}')))
                    return;
                asked << *got;
                const QByteArray body = got->startsWith("POST") ? QByteArray("{\"content\":\"r1\"}")
                                                                : QByteArray("{\"rev\":\"r1\",\"hidden\":[\"x\"],\"players\":[],\"news\":null}");
                got->clear();
                s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
        QTemporaryDir dir;
        QByteArray id;
        {
            OnlineSession session(dir.path());
            AppClient client(session, base, dir.path());
            QSignalSpy changed(&client, &AppClient::contentChanged);
            client.start(true);
            QTRY_COMPARE(changed.count(), 1);
            QCOMPARE(client.content().hidden, QStringList{QStringLiteral("x")});
            QCOMPARE(asked.size(), 2);
            QVERIFY(asked[0].startsWith("POST /v1/app/ping"));
            const QJsonObject sent = QJsonDocument::fromJson(asked[0].mid(asked[0].indexOf("\r\n\r\n") + 4)).object();
            QCOMPARE(sent.keys(), QStringList({QStringLiteral("id"), QStringLiteral("start"), QStringLiteral("version")}));
            QVERIFY(sent.value(QStringLiteral("start")).toBool());
            id = sent.value(QStringLiteral("id")).toString().toLatin1();
            QCOMPARE(id.size(), 43);
            QVERIFY(!asked[0].toLower().contains("x-r6-key")); // never posted
            QVERIFY(asked[1].startsWith("GET /v1/app/content"));
        }
        // Next start: the same id and the content from last time. Turned off: only the content is asked for.
        asked.clear();
        OnlineSession session(dir.path());
        AppClient client(session, base, dir.path());
        QCOMPARE(client.content().hidden, QStringList{QStringLiteral("x")});
        client.start(false);
        QTRY_COMPARE(asked.size(), 1);
        QVERIFY(asked[0].startsWith("GET /v1/app/content?rev=r1"));
        QVERIFY(!asked[0].contains(id));
        client.setSharing(true);
        QTRY_VERIFY(asked.size() >= 2);
        QVERIFY(asked[1].startsWith("POST /v1/app/ping") && asked[1].contains(id));
    }

    void accountNamesAreLookedUpOnce()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QList<QStringList> asked;
        QJsonObject names; // what the site knows
        bool down = false;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            auto got = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::readyRead, s, [&, s, got] {
                *got += s->readAll();
                const qsizetype head = got->indexOf("\r\n\r\n");
                if (head < 0 || !got->endsWith('}'))
                    return;
                QVERIFY(got->startsWith("POST /api/player-stats"));
                QStringList ids;
                QJsonObject answer;
                for (const QJsonValue &v : QJsonDocument::fromJson(got->mid(head + 4)).object().value(QStringLiteral("user_ids")).toArray()) {
                    ids << v.toString();
                    QJsonObject one{{QStringLiteral("level"), 0}};
                    if (names.contains(v.toString()))
                        one.insert(QStringLiteral("displayName"), names.value(v.toString()));
                    answer.insert(v.toString(), one);
                }
                asked << ids;
                const QByteArray body = down ? QByteArray("<html>") : QJsonDocument(answer).toJson(QJsonDocument::Compact);
                s->write("HTTP/1.1 " + QByteArray(down ? "502 Bad Gateway" : "200 OK") + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
        const auto id = [](int n) { return QStringLiteral("5e3098a8-3c34-4aad-87f7-%1").arg(n, 12, 16, QLatin1Char('0')); };
        QStringList all;
        for (int i = 0; i < 40; ++i) {
            all << id(i);
            if (i != 7)
                names.insert(id(i), QStringLiteral("Player.%1").arg(i));
        }
        QTemporaryDir dir;
        OnlineSession session(dir.path());

        { // The site is down: nothing is kept, so the next start asks again.
            down = true;
            AccountNames n(session, base, dir.path());
            n.lookUp(all);
            QTRY_COMPARE(asked.size(), 1);
            QTest::qWait(100);
            QCOMPARE(asked.size(), 1);
            QVERIFY(n.name(id(0)).isEmpty());
            down = false;
        }
        asked.clear();
        { // First search: every account. The site only finds a new name after it was asked once. Folders that aren't accounts are left alone.
            AccountNames n(session, base, dir.path());
            QSignalSpy found(&n, &AccountNames::found);
            n.lookUp(all + QStringList{QStringLiteral("Benchmark"), QStringLiteral("My old settings"), id(3).toUpper()});
            QTRY_COMPARE(found.count(), 2);
            QCOMPARE(asked.size(), 2);
            QCOMPARE(asked[0] + asked[1], all);
            QCOMPARE(n.name(id(1)), QStringLiteral("Player.1"));
            names.insert(id(1), QStringLiteral("Newer"));
            n.lookUp(all); // a rescan doesn't search again; closing the app now leaves the second look for the next start
            QTest::qWait(100);
            QCOMPARE(asked.size(), 2);
            QCOMPARE(n.name(id(28).toUpper()), QStringLiteral("Player.28"));
            QVERIFY(n.name(id(7)).isEmpty());
        }
        asked.clear();
        {
            AccountNames n(session, base, dir.path());
            QCOMPARE(n.name(id(1)), QStringLiteral("Player.1"));
            n.lookUp(all);
            QTRY_COMPARE(n.name(id(1)), QStringLiteral("Newer"));
            QTRY_COMPARE(asked.size(), 2);
            QTest::qWait(100);
        }
        asked.clear();
        names.insert(id(1), QStringLiteral("Renamed"));
        { // Next start: names are there, nothing is asked. A new account searches all of them again.
            AccountNames n(session, base, dir.path());
            n.setCheckAgainDelay(200);
            QCOMPARE(n.name(id(1)), QStringLiteral("Newer"));
            n.lookUp(all);
            QTest::qWait(100);
            QCOMPARE(asked.size(), 0);
            names.insert(id(99), QStringLiteral("<b>bad</b>"));
            names.remove(id(2)); // the site forgot one: its name stays
            n.lookUp(all + QStringList{id(99)});
            QTRY_COMPARE(n.name(id(1)), QStringLiteral("Renamed"));
            QTRY_COMPARE(asked.size(), 4); // two requests, and both once more
            QTest::qWait(400);
            QCOMPARE(asked.size(), 4);
            QCOMPARE(n.name(id(2)), QStringLiteral("Player.2"));
            QVERIFY(n.name(id(99)).isEmpty());
            // Switched off while an answer is on its way: it is dropped and nothing follows.
            n.lookUp(all + QStringList{id(98)});
            n.stop();
            QTest::qWait(400);
            QCOMPARE(asked.size(), 5);
            QVERIFY(!n.name(id(98)).size());
        }
        asked.clear();
        { // A week later only the ones without a name are tried again.
            const QString file = dir.filePath(QStringLiteral("account-names.json"));
            QFile f(file);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            o.insert(QStringLiteral("searched"), QDateTime::currentDateTimeUtc().addDays(-8).toString(Qt::ISODate));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QJsonDocument(o).toJson());
            f.close();
            AccountNames n(session, base, dir.path());
            n.lookUp(all + QStringList{id(99)});
            QTRY_COMPARE(asked.size(), 1);
            QCOMPARE(asked[0], QStringList({id(7), id(99)}));
        }
    }

    void communityNamesAndLinks()
    {
        QVERIFY(rules::nameProblem(QStringLiteral(" Boa ")).isEmpty());
        QVERIFY(rules::nameProblem(QStringLiteral("lil_recoil.99 x-1")).isEmpty());
        for (const char *bad : {"", "x", "<b>hi</b>", "this name is far too long to use"})
            QVERIFY2(!rules::nameProblem(QString::fromLatin1(bad)).isEmpty(), bad);

        QCOMPARE(rules::shopLink(QStringLiteral(" amazon.com/dp/1?x=2 "))->toString(), QStringLiteral("https://amazon.com/dp/1?x=2"));
        QCOMPARE(rules::linkSite(*rules::shopLink(QStringLiteral("https://WWW.Amazon.com/x"))), QStringLiteral("amazon.com"));
        // Look-alike letters are shown as what they really are.
        QVERIFY(rules::linkSite(*rules::shopLink(QString::fromUtf8("https://\xd0\xb0mazon.com/x"))).startsWith(QStringLiteral("xn--")));
        for (const char *bad : {"", "hello", "javascript:alert(1)", "file:///C:/Windows/System32/calc.exe", "ms-settings://x.com", "https://user:pw@amazon.com/", "http://localhost/x",
                                "http://192.168.1.1/admin", "https://[::1]/", "https://amazon.com/a b", "\\\\server\\share"})
            QVERIFY2(!rules::shopLink(QString::fromLatin1(bad)), bad);
    }

    void communityFileSaysNothingAboutThePc()
    {
        const IniDocument doc = IniDocument::fromText(QStringLiteral("[GENERAL]\nVersion=2\n[HARDWARE_INFO]\nGPUInfo=Card\n[DISPLAY_SETTINGS]\n; C:\\Users\\Me\nDefaultFOV=84.000000\n"
                                                                     "[INPUT]\nMouseYawSensitivity=12\nOdd=C:\\Users\\Me\n[ONLINE]\nDataCenterHint=playfab/westeurope\n"));
        QCOMPARE(rules::shareableIni(doc), QByteArray("[DISPLAY_SETTINGS]\r\nDefaultFOV=84.000000\r\n\r\n[INPUT]\r\nMouseYawSensitivity=12\r\n"));
    }

    void communityPictureIsSmallAndClean()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("big.png"));
        QImage big(3000, 1500, QImage::Format_RGB32);
        for (int y = 0; y < big.height(); ++y) // busy on purpose: compresses badly
            for (int x = 0; x < big.width(); ++x)
                big.setPixel(x, y, qRgb((x * 7 + y * 13) % 256, (x * y) % 256, (x ^ y) % 256));
        big.setText(QStringLiteral("Comment"), QStringLiteral("my home address"));
        QVERIFY(big.save(path));
        const QByteArray jpeg = rules::shareablePicture(path, nullptr);
        QVERIFY(!jpeg.isEmpty() && jpeg.size() <= rules::kPictureBytes);
        QVERIFY(!jpeg.contains("my home address"));
        QCOMPARE(QImage::fromData(jpeg).size(), QSize(900, 450));
        QFile f(dir.filePath(QStringLiteral("not.png")));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("MZ not a picture") > 0);
        f.close();
        QString err;
        QVERIFY(rules::shareablePicture(f.fileName(), &err).isEmpty() && !err.isEmpty());
    }

    /// Needs a local server, like the sign-in test at the end.
    void communityLive()
    {
        const QString api = qEnvironmentVariable("R6_ONLINE_TEST_API");
        if (api.isEmpty())
            QSKIP("Set R6_ONLINE_TEST_API to a local development server to run this test.");
        QTemporaryDir dir;
        OnlineSession session(dir.path());
        CommunityClient mine(session, QUrl(api), dir.filePath(QStringLiteral("a.json"))), other(session, QUrl(api), dir.filePath(QStringLiteral("b.json")));
        using Kind = CommunityClient::Kind;
        ApiResult last;
        bool done = false;
        const CommunityClient::Callback cb = [&](const ApiResult &r) { last = r; done = true; };
        const QString name = QStringLiteral("t") + randomToken(9).remove(QLatin1Char('-')).remove(QLatin1Char('_'));
        const QJsonObject body{{QStringLiteral("username"), name}, {QStringLiteral("ini"), QStringLiteral("[INPUT]\r\nMouseYawSensitivity=12\r\n")}};
        mine.post(Kind::Settings, body, cb);
        QTRY_VERIFY(done);
        QVERIFY2(last.ok(), qPrintable(last.message));
        const QString id = last.json.value(QStringLiteral("id")).toString();
        QVERIFY(mine.isMine(id));
        QVERIFY(!other.isMine(id));
        QCOMPARE(mine.username(), name);
        done = false;
        other.post(Kind::Settings, body, cb); // the name belongs to the first one
        QTRY_VERIFY(done);
        QCOMPARE(last.code, QStringLiteral("name_taken"));
        done = false;
        other.remove(Kind::Settings, id, cb);
        QTRY_VERIFY(done);
        QVERIFY(!last.ok());
        done = false;
        other.ini(id, cb);
        QTRY_VERIFY(done);
        QVERIFY(last.json.value(QStringLiteral("ini")).toString().contains(QStringLiteral("MouseYawSensitivity=12")));
        done = false;
        mine.remove(Kind::Settings, id, cb);
        QTRY_VERIFY(done);
        QCOMPARE(last.status, 204);
    }

    void serverAddressPolicy()
    {
        QCOMPARE(normalizeServerUrl(QStringLiteral(" https://API.Example.com/ "))->toString(), QStringLiteral("https://api.example.com"));
        QCOMPARE(normalizeServerUrl(QStringLiteral("http://localhost:4000"))->toString(), QStringLiteral("http://localhost:4000"));
        QVERIFY(normalizeServerUrl(QStringLiteral("http://127.0.0.1:4000")));
        QVERIFY(normalizeServerUrl(QStringLiteral("http://[::1]:4000")));
        QString err;
        QVERIFY(!normalizeServerUrl(QStringLiteral("http://example.com"), &err)); // plain http off-machine
        QVERIFY(err.contains(QStringLiteral("https")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("http://localhost.evil.com")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("https://example.com/v1")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("https://user:pw@example.com")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("https://example.com?x=1")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("ftp://example.com")));
        QVERIFY(!normalizeServerUrl(QStringLiteral("example.com")));
        QVERIFY(isAllowedWebUrl(QUrl(QStringLiteral("https://r6.example.com/sensitivity/abc"))));
        QVERIFY(!isAllowedWebUrl(QUrl(QStringLiteral("javascript:alert(1)"))));
        QVERIFY(!isAllowedWebUrl(QUrl(QStringLiteral("file:///C:/Windows/system32/calc.exe"))));
        QVERIFY(!isAllowedWebUrl(QUrl(QStringLiteral("http://example.com/x"))));
    }

    void credentialTargetsAreSeparatedByServer()
    {
        QCOMPARE(CredentialStore::targetFor(QStringLiteral("https://api.example.com")), QStringLiteral("R6 STUDIO/online/api.example.com"));
        QCOMPARE(CredentialStore::targetFor(QStringLiteral("http://localhost:4000"), QStringLiteral("T")), QStringLiteral("T/localhost:4000"));
    }

    void sanitizesValuesTheServerWouldRefuse()
    {
        SensitivityProfile p;
        p.dpi = 10;
        p.horizontal = 150;
        p.vertical = 12;
        p.multiplier = 2;
        p.aspectRatio = QStringLiteral("1.777");
        p.adsScopes[0] = 250;
        p.adsScopes[1] = 90;
        const QStringList removed = sanitizeProfile(p);
        QVERIFY(!p.dpi && !p.horizontal && !p.multiplier && p.aspectRatio.isEmpty() && !p.adsScopes[0]);
        QCOMPARE(*p.vertical, 12.0);
        QCOMPARE(*p.adsScopes[1], 90.0);
        QVERIFY(removed.contains(QStringLiteral("dpi")) && removed.contains(QStringLiteral("1x")));
        QVERIFY(hasAnySensitivity(p)); // a scope value is left
        SensitivityProfile empty;
        empty.legacyAds = 50;
        QVERIFY(!hasAnySensitivity(empty));
    }

    void libraryRoundTripKeepsTheHash()
    {
        Preset p = makePreset(QStringLiteral("3f1c2b9e-1111-4222-8333-944455556666"), QStringLiteral("  Main  "), 12);
        p.description = QStringLiteral("For ranked\u202E");
        p.category = QStringLiteral("Ranked");
        p.tags = {QStringLiteral("low-sens"), QStringLiteral("ranked")};
        p.favorite = true;
        p.settings.adsScopes[2] = 88;
        const QJsonObject payload = libraryPayload(p);
        QVERIFY(!payload.value(QStringLiteral("description")).toString().contains(QChar(0x202E))); // bidi override stripped
        const auto back = presetFromLibrary(p.id, libraryName(p), payload);
        QVERIFY(back);
        QCOMPARE(back->name, QStringLiteral("Main"));
        QCOMPARE(syncHash(*back), syncHash(p));
        Preset used = p;
        used.lastUsed = QDateTime::currentDateTime(); // local-only fields are not changes
        QCOMPARE(syncHash(used), syncHash(p));
        used.settings.horizontal = 13;
        QVERIFY(syncHash(used) != syncHash(p));
        QVERIFY(!presetFromLibrary(QStringLiteral("bad id with spaces"), QStringLiteral("x"), payload));
        QVERIFY(!presetFromLibrary(p.id, QStringLiteral("x"), {}));
    }

    void postTagsFollowServerRules()
    {
        QCOMPARE(postTags({QStringLiteral(" Low Sens "), QStringLiteral("RANKED"), QStringLiteral("ranked"), QStringLiteral("-x"), QStringLiteral("!!")}),
                 (QStringList{QStringLiteral("low-sens"), QStringLiteral("ranked"), QStringLiteral("x")}));
    }

    void planCoversEveryCase()
    {
        const QByteArray h1 = "h1", h2 = "h2";
        QHash<QString, QByteArray> local{{QStringLiteral("same"), h1},   {QStringLiteral("editedHere"), h2}, {QStringLiteral("editedThere"), h1},
                                         {QStringLiteral("both"), h2},   {QStringLiteral("new"), h1},        {QStringLiteral("goneThere"), h1},
                                         {QStringLiteral("goneThereEdited"), h2}, {QStringLiteral("firstMatch"), h1}, {QStringLiteral("firstDiff"), h1}};
        auto item = [](const QString &id, qint64 rev) { return ServerItem{id, id, {}, rev}; };
        QHash<QString, ServerItem> server{{QStringLiteral("same"), item(QStringLiteral("same"), 1)},
                                          {QStringLiteral("editedHere"), item(QStringLiteral("editedHere"), 1)},
                                          {QStringLiteral("editedThere"), item(QStringLiteral("editedThere"), 2)},
                                          {QStringLiteral("both"), item(QStringLiteral("both"), 2)},
                                          {QStringLiteral("remoteNew"), item(QStringLiteral("remoteNew"), 1)},
                                          {QStringLiteral("deletedHere"), item(QStringLiteral("deletedHere"), 1)},
                                          {QStringLiteral("deletedHereEditedThere"), item(QStringLiteral("deletedHereEditedThere"), 3)},
                                          {QStringLiteral("firstMatch"), item(QStringLiteral("firstMatch"), 4)},
                                          {QStringLiteral("firstDiff"), item(QStringLiteral("firstDiff"), 4)}};
        QHash<QString, QByteArray> serverHashes{{QStringLiteral("firstMatch"), h1}, {QStringLiteral("firstDiff"), h2}};
        QHash<QString, SyncRecord> state{{QStringLiteral("same"), {1, h1}},        {QStringLiteral("editedHere"), {1, h1}},
                                         {QStringLiteral("editedThere"), {1, h1}}, {QStringLiteral("both"), {1, h1}},
                                         {QStringLiteral("goneThere"), {1, h1}},   {QStringLiteral("goneThereEdited"), {1, h1}},
                                         {QStringLiteral("deletedHere"), {1, h1}}, {QStringLiteral("deletedHereEditedThere"), {1, h1}},
                                         {QStringLiteral("forgotten"), {1, h1}}};
        QHash<QString, SyncAction> got;
        for (const SyncAction &a : planSync(local, server, serverHashes, state))
            got.insert(a.id, a);
        QVERIFY(!got.contains(QStringLiteral("same")));
        QCOMPARE(got[QStringLiteral("editedHere")].op, SyncOp::Push);
        QCOMPARE(*got[QStringLiteral("editedHere")].baseRevision, 1);
        QCOMPARE(got[QStringLiteral("editedThere")].op, SyncOp::Pull);
        QCOMPARE(got[QStringLiteral("both")].op, SyncOp::Conflict);
        QCOMPARE(got[QStringLiteral("new")].op, SyncOp::Push);
        QVERIFY(!got[QStringLiteral("new")].baseRevision);
        QCOMPARE(got[QStringLiteral("remoteNew")].op, SyncOp::Pull);
        QCOMPARE(got[QStringLiteral("goneThere")].op, SyncOp::DeleteLocal);
        QCOMPARE(got[QStringLiteral("goneThereEdited")].op, SyncOp::Push); // never delete local edits
        QCOMPARE(got[QStringLiteral("deletedHere")].op, SyncOp::DeleteRemote);
        QCOMPARE(got[QStringLiteral("deletedHereEditedThere")].op, SyncOp::Pull); // never delete remote edits
        QCOMPARE(got[QStringLiteral("firstMatch")].op, SyncOp::Adopt);
        QCOMPARE(got[QStringLiteral("firstDiff")].op, SyncOp::Conflict);
        QCOMPARE(got[QStringLiteral("forgotten")].op, SyncOp::Forget);
    }

    void massDeletionIsTurnedIntoRestores()
    {
        QList<SyncAction> few{{SyncOp::DeleteRemote, QStringLiteral("a"), 1}, {SyncOp::DeleteRemote, QStringLiteral("b"), 1}};
        QCOMPARE(protectAgainstMassDeletion(few, 10), 0); // normal deletions go through
        QList<SyncAction> wiped;
        for (int i = 0; i < 8; ++i)
            wiped.append({SyncOp::DeleteRemote, QString::number(i), 1});
        wiped.append({SyncOp::Push, QStringLiteral("x"), {}});
        QCOMPARE(protectAgainstMassDeletion(wiped, 10), 8); // presets.json emptied: restore, don't delete online
        QCOMPARE(wiped.first().op, SyncOp::Pull);
        QCOMPARE(wiped.last().op, SyncOp::Push);
        QList<SyncAction> emptied;
        for (int i = 0; i < 5; ++i)
            emptied.append({SyncOp::DeleteLocal, QString::number(i), {}});
        QCOMPARE(protectAgainstMassDeletion(emptied, 6), 5);
        QCOMPARE(emptied.first().op, SyncOp::Push);
    }

    void loopbackParsesOnlyCallbacks()
    {
        auto r = LoopbackReceiver::parse("GET /callback?code=abc%2Bd&state=s1 HTTP/1.1\r\nHost: x\r\n\r\n");
        QVERIFY(r.valid);
        QCOMPARE(r.path, QStringLiteral("/callback"));
        QCOMPARE(r.code, QStringLiteral("abc+d"));
        QCOMPARE(r.state, QStringLiteral("s1"));
        QVERIFY(!LoopbackReceiver::parse("POST /callback HTTP/1.1\r\n\r\n").valid);
        QVERIFY(!LoopbackReceiver::parse("GET http://evil/ HTTP/1.1\r\n\r\n").valid);
        QVERIFY(!LoopbackReceiver::parse("garbage").valid);
    }

    void loopbackAcceptsOnlyItsOwnState()
    {
        LoopbackReceiver rx(QStringLiteral("expected-state-123456"));
        const quint16 port = rx.start(10000);
        QVERIFY(port > 0);
        QSignalSpy got(&rx, &LoopbackReceiver::received);
        // The "browser" runs on its own thread (blocking socket); this thread keeps serving events.
        auto hit = [port](const QByteArray &target) {
            return std::async(std::launch::async, [port, target] {
                QTcpSocket s;
                s.connectToHost(QHostAddress::LocalHost, port);
                if (!s.waitForConnected(2000))
                    return QByteArray();
                s.write("GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
                s.waitForBytesWritten(2000);
                QByteArray all;
                while (s.waitForReadyRead(3000))
                    all += s.readAll();
                return all;
            });
        };
        auto ready = [](std::future<QByteArray> &f) { return f.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready; };
        auto wrongF = hit("/callback?code=x&state=someone-else");
        QTRY_VERIFY_WITH_TIMEOUT(ready(wrongF), 8000);
        const QByteArray wrong = wrongF.get();
        QVERIFY(wrong.startsWith("HTTP/1.1 400"));
        QCOMPARE(got.count(), 0);
        auto rightF = hit("/callback?code=the-code&state=expected-state-123456");
        QTRY_VERIFY_WITH_TIMEOUT(ready(rightF), 8000);
        const QByteArray right = rightF.get();
        QVERIFY(right.startsWith("HTTP/1.1 200"));
        QVERIFY(right.contains("Content-Security-Policy: default-src 'none'"));
        QTRY_COMPARE(got.count(), 1);
        QCOMPARE(got.at(0).at(0).toString(), QStringLiteral("the-code"));
        // Finished: no longer listening.
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(!s.waitForConnected(500));
    }

    void refusesToSendWithoutServer()
    {
        OnlineSession session(QDir::tempPath());
        QVERIFY(!session.setServer(QStringLiteral("http://example.com")));
        QVERIFY(!session.hasServer());
        bool called = false;
        session.get(QStringLiteral("/v1/meta"), OnlineSession::Auth::None, [&](const ApiResult &r) {
            called = true;
            QCOMPARE(r.status, 0);
        }, nullptr);
        QTRY_VERIFY(called);
    }

    // ------------------------------------------------------------------ live (local dev server)
    void liveSignInAndSync()
    {
        const QString api = qEnvironmentVariable("R6_ONLINE_TEST_API");
        if (api.isEmpty())
            QSKIP("Set R6_ONLINE_TEST_API=http://localhost:4000 (dev server with DEV_FAKE_DISCORD=true) to run.");
        QTemporaryDir dir;
        OnlineSession session(dir.path());
        session.setCredentialNamespace(QStringLiteral("R6 STUDIO TEST/online"));
        QVERIFY(session.setServer(api));
        session.signOut(); // start clean (only the TEST namespace)

        ScriptedBrowser browser(QStringLiteral("valkyrie"));
        browser.attach(session);
        QSignalSpy failed(&session, &OnlineSession::signInFailed);
        session.signIn();
        QCOMPARE(session.state(), OnlineSession::State::SigningIn);
        QTRY_VERIFY_WITH_TIMEOUT(session.state() == OnlineSession::State::SignedIn || failed.count() > 0, 15000);
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.at(0).at(0).toString()));
        QCOMPARE(session.user().handle, QStringLiteral("dev.valkyrie"));

        // Remembered across restarts, through Credential Manager only.
        {
            OnlineSession again(dir.path());
            again.setCredentialNamespace(QStringLiteral("R6 STUDIO TEST/online"));
            again.setServer(api);
            QVERIFY(again.signedIn());
            QCOMPARE(again.user().handle, QStringLiteral("dev.valkyrie"));
        }

        auto call = [&](const QByteArray &verb, const QString &path, const QJsonObject &body = {}) {
            ApiResult out;
            bool done = false;
            session.request(verb, path, body, OnlineSession::Auth::Required, [&](const ApiResult &r) { out = r, done = true; }, nullptr);
            (void)QTest::qWaitFor([&] { return done; }, 10000);
            return out;
        };
        QCOMPARE(call("GET", QStringLiteral("/v1/me")).json.value(QStringLiteral("user")).toObject().value(QStringLiteral("handle")).toString(),
                 QStringLiteral("dev.valkyrie"));
        session.forgetAccessToken(); // the next call rotates the refresh token
        QVERIFY(call("GET", QStringLiteral("/v1/me")).ok());
        QVERIFY(session.signedIn());

        // Library sync with a throwaway preset file.
        PresetStore store(dir.filePath(QStringLiteral("presets.json")));
        const QString tag = QString::number(QDateTime::currentMSecsSinceEpoch());
        const QString idA = QUuid::createUuid().toString(QUuid::WithoutBraces), idB = QUuid::createUuid().toString(QUuid::WithoutBraces);
        store.putSynced(makePreset(idA, QStringLiteral("Live A ") + tag, 11));
        store.putSynced(makePreset(idB, QStringLiteral("Live B ") + tag, 22));
        LibrarySync sync(session, store, dir.filePath(QStringLiteral("sync.json")));
        auto runSync = [&] {
            QSignalSpy fin(&sync, &LibrarySync::finished);
            sync.sync();
            (void)QTest::qWaitFor([&] { return !sync.running() && fin.count() > 0; }, 20000);
            QTest::qWait(300); // a possible follow-up pass
            (void)QTest::qWaitFor([&] { return !sync.running(); }, 20000);
            return !fin.isEmpty() && fin.last().at(0).toBool();
        };
        auto serverItem = [&](const QString &id) {
            for (const QJsonValue &v : call("GET", QStringLiteral("/v1/library?kind=preset")).json.value(QStringLiteral("items")).toArray())
                if (v.toObject().value(QStringLiteral("clientId")).toString() == id)
                    return v.toObject();
            return QJsonObject();
        };
        QVERIFY(runSync());
        QCOMPARE(serverItem(idA).value(QStringLiteral("name")).toString(), QStringLiteral("Live A ") + tag);
        QVERIFY(!serverItem(idB).isEmpty());

        Preset a = *store.find(idA);
        a.settings.horizontal = 15;
        store.update(a);
        store.remove(idB);
        QVERIFY(runSync());
        QCOMPARE(serverItem(idA).value(QStringLiteral("payload")).toObject().value(QStringLiteral("settings")).toObject().value(QStringLiteral("horizontal")).toDouble(), 15.0);
        QVERIFY(serverItem(idB).isEmpty()); // deleted online too

        // Edited on "another device": the next sync downloads it.
        QJsonObject item = serverItem(idA);
        QJsonObject payload = item.value(QStringLiteral("payload")).toObject();
        QJsonObject settings = payload.value(QStringLiteral("settings")).toObject();
        settings.insert(QStringLiteral("horizontal"), 30);
        payload.insert(QStringLiteral("settings"), settings);
        QVERIFY(call("PUT", QStringLiteral("/v1/library/preset/") + idA,
                     {{QStringLiteral("name"), QStringLiteral("Renamed ") + tag}, {QStringLiteral("payload"), payload}, {QStringLiteral("baseRevision"), item.value(QStringLiteral("revision"))}})
                    .ok());
        QVERIFY(runSync());
        QCOMPARE(store.find(idA)->name, QStringLiteral("Renamed ") + tag);
        QCOMPARE(*store.find(idA)->settings.horizontal, 30.0);

        // Clean up and sign out (revokes this device's tokens on the server).
        store.remove(idA);
        QVERIFY(runSync());
        session.signOut();
        QVERIFY(!session.signedIn());
        OnlineSession after(dir.path());
        after.setCredentialNamespace(QStringLiteral("R6 STUDIO TEST/online"));
        after.setServer(api);
        QVERIFY(!after.signedIn());
    }

    // ------------------------------------------------------------------ updates

    void versionsCompareNumerically()
    {
        QCOMPARE(*compareVersions(QStringLiteral("1.10.0"), QStringLiteral("1.9.9")), 1);
        QCOMPARE(*compareVersions(QStringLiteral("1.1.0"), QStringLiteral("1.1.0")), 0);
        QCOMPARE(*compareVersions(QStringLiteral("0.9.0"), QStringLiteral("1.0.0")), -1);
        QVERIFY(!compareVersions(QStringLiteral("1.1"), QStringLiteral("1.1.0")));
        QVERIFY(!compareVersions(QStringLiteral("1.1.0-beta"), QStringLiteral("1.1.0")));
    }

    void signedManifestsAreVerifiedWithCng()
    {
        // A throwaway P-256 key, as r6sign would hold it in Windows key storage.
        BCRYPT_ALG_HANDLE alg = nullptr;
        QCOMPARE(BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0), 0);
        BCRYPT_KEY_HANDLE key = nullptr;
        QCOMPARE(BCryptGenerateKeyPair(alg, &key, 256, 0), 0);
        QCOMPARE(BCryptFinalizeKeyPair(key, 0), 0);
        ULONG n = 0;
        BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0, &n, 0);
        QByteArray blob(int(n), '\0');
        BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(blob.data()), n, &n, 0);
        const QByteArray xy = blob.mid(sizeof(BCRYPT_ECCKEY_BLOB), 64);
        auto sign = [&](const QByteArray &data) {
            const QByteArray digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
            QByteArray sig(64, '\0');
            ULONG len = 0;
            BCryptSignHash(key, nullptr, reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())), 32, reinterpret_cast<PUCHAR>(sig.data()), 64, &len, 0);
            return sig;
        };
        const QList<TrustedKey> keys{{keyIdFor(xy), xy}};
        const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        const QString later = QDateTime::currentDateTimeUtc().addDays(90).toString(Qt::ISODate);
        auto manifest = [&](const QString &version, const QString &url) {
            return QStringLiteral("{\"format\":\"r6studio-update\",\"version\":\"%1\",\"channel\":\"stable\",\"issued\":\"%2\",\"expires\":\"%3\","
                                  "\"notes\":\"Fixes\",\"package\":{\"url\":\"%4\",\"fileName\":\"R6 STUDIO.exe\",\"size\":1234,\"sha256\":\"%5\"}}")
                .arg(version, now, later, url, QString(64, QLatin1Char('a')))
                .toUtf8();
        };
        auto envelope = [&](const QByteArray &m, const QByteArray &sig, const QString &id) {
            return QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("r6studio-signed-update")},
                                             {QStringLiteral("keyId"), id},
                                             {QStringLiteral("manifest"), QString::fromLatin1(m.toBase64())},
                                             {QStringLiteral("signature"), QString::fromLatin1(sig.toBase64())}})
                .toJson();
        };
        const QByteArray good = manifest(QStringLiteral("9.0.0"), QStringLiteral("https://r6.example.com/v1/desktop/files/R6%20STUDIO.exe"));
        QString err;
        const auto m = verifyUpdate(envelope(good, sign(good), keyIdFor(xy)), keys, &err);
        QVERIFY2(m, qPrintable(err));
        QCOMPARE(m->version, QStringLiteral("9.0.0"));
        QCOMPARE(m->size, 1234);
        QVERIFY(installBlocker(*m, QStringLiteral("1.1.0"), {}, QDateTime::currentDateTimeUtc()).isEmpty());

        // Tampered manifest (signature of another text), unknown key, forged signature: all refused.
        const QByteArray evil = manifest(QStringLiteral("9.0.0"), QStringLiteral("https://evil.example/R6%20STUDIO.exe"));
        QVERIFY(!verifyUpdate(envelope(evil, sign(good), keyIdFor(xy)), keys, &err));
        QVERIFY(err.contains(QStringLiteral("signature")));
        QVERIFY(!verifyUpdate(envelope(good, sign(good), QStringLiteral("0000000000000000")), keys, &err));
        QVERIFY(err.contains(QStringLiteral("does not trust")));
        QVERIFY(!verifyUpdate(envelope(good, QByteArray(64, 'x'), keyIdFor(xy)), keys, &err));
        QVERIFY(!verifyUpdate("not json", keys, &err));
        // Signed but unsafe content is still refused.
        const QByteArray http = manifest(QStringLiteral("9.0.0"), QStringLiteral("http://r6.example.com/x.exe"));
        QVERIFY(!verifyUpdate(envelope(http, sign(http), keyIdFor(xy)), keys, &err));

        // Install policy: older/equal versions, replays and expired information.
        QCOMPARE(installBlocker(*m, QStringLiteral("9.0.0"), {}, QDateTime::currentDateTimeUtc()), QStringLiteral("You have the newest version."));
        QVERIFY(installBlocker(*m, QStringLiteral("1.1.0"), m->issued.addDays(1), QDateTime::currentDateTimeUtc()).contains(QStringLiteral("older")));
        QVERIFY(installBlocker(*m, QStringLiteral("1.1.0"), {}, m->expires.addSecs(1)).contains(QStringLiteral("expired")));
        BCryptDestroyKey(key);
        BCryptCloseAlgorithmProvider(alg, 0);
        QVERIFY(parseTrustedKeys(QStringLiteral(" %1 , not-base64 ,%1").arg(QString::fromLatin1(xy.toBase64()))).size() == 2);
    }

    void backgroundUpdateInstallsWithoutAsking()
    {
        // A small update server on this PC, and a release signed with a throwaway key.
        BCRYPT_ALG_HANDLE alg = nullptr;
        QCOMPARE(BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0), 0);
        BCRYPT_KEY_HANDLE key = nullptr;
        QCOMPARE(BCryptGenerateKeyPair(alg, &key, 256, 0), 0);
        QCOMPARE(BCryptFinalizeKeyPair(key, 0), 0);
        QByteArray blob(int(sizeof(BCRYPT_ECCKEY_BLOB)) + 64, '\0');
        ULONG n = 0;
        QCOMPARE(BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), &n, 0), 0);
        const QByteArray xy = blob.mid(sizeof(BCRYPT_ECCKEY_BLOB), 64);

        QByteArray package = "MZ the new version", envelope;
        const QByteArray earlier = "MZ an earlier version";
        QJsonArray history;
        int downloads = 0;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray line = s->readAll().split('\r').first();
                QByteArray body;
                if (line.startsWith("GET /v1/desktop/update/stable "))
                    body = envelope;
                else if (line.startsWith("GET /v1/desktop/files/new.exe ")) {
                    body = package;
                    ++downloads;
                }
                else if (line.startsWith("GET /v1/desktop/files/earlier.exe "))
                    body = earlier;
                s->write((body.isEmpty() ? "HTTP/1.1 404 Not Found" : "HTTP/1.1 200 OK") + QByteArray("\r\nConnection: close\r\nContent-Length: ") +
                         QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        const auto publish = [&](const QString &version) {
            const QDateTime now = QDateTime::currentDateTimeUtc();
            const QByteArray m = QJsonDocument(QJsonObject{
                {QStringLiteral("format"), QStringLiteral("r6studio-update")}, {QStringLiteral("version"), version},
                {QStringLiteral("channel"), QStringLiteral("stable")}, {QStringLiteral("issued"), now.toString(Qt::ISODate)},
                {QStringLiteral("expires"), now.addDays(9).toString(Qt::ISODate)},
                {QStringLiteral("shown"), QStringLiteral("1.0")}, {QStringLiteral("history"), history},
                {QStringLiteral("package"), QJsonObject{{QStringLiteral("url"), base + QStringLiteral("/v1/desktop/files/new.exe")},
                    {QStringLiteral("fileName"), QStringLiteral("new.exe")}, {QStringLiteral("size"), package.size()},
                    {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(package, QCryptographicHash::Sha256).toHex())}}}}).toJson();
            const QByteArray digest = QCryptographicHash::hash(m, QCryptographicHash::Sha256);
            QByteArray sig(64, '\0');
            ULONG len = 0;
            BCryptSignHash(key, nullptr, reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())), 32, reinterpret_cast<PUCHAR>(sig.data()), 64, &len, 0);
            envelope = QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("r6studio-signed-update")}, {QStringLiteral("keyId"), keyIdFor(xy)},
                {QStringLiteral("manifest"), QString::fromLatin1(m.toBase64())}, {QStringLiteral("signature"), QString::fromLatin1(sig.toBase64())}}).toJson();
        };

        QTemporaryDir dir;
        const QString exe = dir.filePath(QStringLiteral("R6 STUDIO.exe"));
        const auto content = [](const QString &p) {
            QFile f(p);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        {
            QFile f(exe);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("MZ the old version");
        }
        OnlineSession session(dir.path()); // no Community server: updates have their own address
        const auto start = [&](const QString &version) {
            auto up = std::make_unique<UpdateManager>(session, dir.filePath(QStringLiteral("data")));
            up->setTrustedKeys({{keyIdFor(xy), xy}});
            up->setServer(base);
            up->setLauncherPath(exe);
            up->setCurrentVersion(version);
            return up;
        };
        const auto settled = [](const UpdateManager &up) {
            return up.state() != UpdateManager::State::Checking && up.state() != UpdateManager::State::Downloading;
        };

        // Nothing published yet: quiet.
        auto app = start(QStringLiteral("1.2.0"));
        QVERIFY(app->configured());
        QSignalSpy done(app.get(), &UpdateManager::backgroundFinished);
        app->updateInBackground();
        QTRY_VERIFY(settled(*app));
        QCOMPARE(app->state(), UpdateManager::State::UpToDate);
        QCOMPARE(done.count(), 0);

        // A download that is not what was signed is thrown away and the app stays as it was.
        publish(QStringLiteral("1.3.0"));
        const QByteArray real = package;
        package = "MZ the bad version";
        app->updateInBackground();
        QTRY_VERIFY(settled(*app));
        QCOMPARE(app->state(), UpdateManager::State::Error);
        QCOMPARE(content(exe), QByteArray("MZ the old version"));
        QVERIFY(!QFileInfo::exists(exe + QStringLiteral(".download")));
        QVERIFY(!QFileInfo::exists(exe + QStringLiteral(".lock")));

        // The real one goes in without a click, and the old one is kept.
        package = real;
        app->updateInBackground();
        QTRY_VERIFY(settled(*app));
        QVERIFY2(app->state() == UpdateManager::State::ReadyToRestart, qPrintable(app->message()));
        QCOMPARE(done.count(), 1);
        QCOMPARE(done.first().first().toBool(), true);
        QCOMPARE(content(exe), real);
        QCOMPARE(content(exe + QStringLiteral(".previous")), QByteArray("MZ the old version"));

        // Looking again, or a second old window, must not install it twice (that would lose the old version).
        const int before = downloads;
        app->updateInBackground();
        QCOMPARE(app->state(), UpdateManager::State::ReadyToRestart);
        auto second = start(QStringLiteral("1.2.0"));
        second->updateInBackground();
        QTRY_VERIFY(settled(*second));
        QCOMPARE(second->state(), UpdateManager::State::ReadyToRestart);
        QCOMPARE(downloads, before);
        QCOMPARE(content(exe + QStringLiteral(".previous")), QByteArray("MZ the old version"));

        // Going back by hand sticks: the same version is not pushed again, the next one is.
        auto updated = start(QStringLiteral("1.3.0"));
        QString err;
        QVERIFY2(updated->rollBack(&err), qPrintable(err));
        auto back = start(QStringLiteral("1.2.0"));
        back->updateInBackground();
        QTRY_VERIFY(settled(*back));
        QCOMPARE(back->state(), UpdateManager::State::Available);
        QCOMPARE(content(exe), QByteArray("MZ the old version"));
        package = "MZ the fixed version";
        publish(QStringLiteral("1.3.1"));
        back->updateInBackground();
        QTRY_VERIFY(settled(*back));
        QCOMPARE(back->state(), UpdateManager::State::ReadyToRestart);
        QCOMPARE(content(exe), package);

        // Earlier versions come with the signed information. Broken, unsafe and newer entries are dropped.
        const auto entry = [&](const QString &version, const QString &url) {
            return QJsonObject{{QStringLiteral("version"), version}, {QStringLiteral("shown"), QStringLiteral("1.0")}, {QStringLiteral("notes"), QStringLiteral("Before")},
                {QStringLiteral("issued"), QStringLiteral("2026-12-27T04:46:10Z")},
                {QStringLiteral("package"), QJsonObject{{QStringLiteral("url"), url}, {QStringLiteral("size"), earlier.size()},
                    {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(earlier, QCryptographicHash::Sha256).toHex())}}}};
        };
        const QString good = base + QStringLiteral("/v1/desktop/files/earlier.exe");
        history = {entry(QStringLiteral("1.4.0"), good), entry(QStringLiteral("1.5.0"), good), entry(QStringLiteral("1.4.1"), QStringLiteral("http://example.com/x.exe")),
                   entry(QStringLiteral("9.9.9"), good), QJsonObject{}};
        package = "MZ the newest version";
        publish(QStringLiteral("1.6.0"));
        auto newest = start(QStringLiteral("1.3.1"));
        newest->updateInBackground(); // 1.6.0 is installed but not started yet
        QTRY_VERIFY(settled(*newest));
        QCOMPARE(newest->state(), UpdateManager::State::ReadyToRestart);
        QCOMPARE(newest->releases().size(), 3);
        QCOMPARE(newest->releases().at(1).version, QStringLiteral("1.5.0"));
        QCOMPARE(newest->releases().at(1).shown, QStringLiteral("1.0"));
        QCOMPARE(newest->releases().at(2).version, QStringLiteral("1.4.0"));

        // Choosing another one instead: the version that runs now, not the unused one, is kept as the safe one.
        const QByteArray running = content(exe + QStringLiteral(".previous"));
        newest->installRelease(QStringLiteral("1.5.0"));
        QTRY_VERIFY(settled(*newest));
        QVERIFY2(newest->state() == UpdateManager::State::ReadyToRestart, qPrintable(newest->message()));
        QCOMPARE(content(exe), earlier);
        QCOMPARE(content(exe + QStringLiteral(".previous")), running);
        QVERIFY(!QFileInfo::exists(exe + QStringLiteral(".unused")));

        // The earlier version starts, is confirmed, and can take the newest one again.
        auto wentBack = start(QStringLiteral("1.5.0"));
        bool warn = true;
        QVERIFY(!wentBack->confirmStartup(&warn).isEmpty());
        QVERIFY(!warn);
        wentBack->check();
        QTRY_VERIFY(settled(*wentBack));
        QCOMPARE(wentBack->state(), UpdateManager::State::Available); // offered, not installed
        QCOMPARE(content(exe), earlier);
        QCOMPARE(wentBack->currentIssued(), QDateTime::fromString(QStringLiteral("2026-12-27T04:46:10Z"), Qt::ISODate));
        wentBack->install();
        QTRY_VERIFY(settled(*wentBack));
        QCOMPARE(wentBack->state(), UpdateManager::State::ReadyToRestart);
        QCOMPARE(content(exe), package);
        BCryptDestroyKey(key);
        BCryptCloseAlgorithmProvider(alg, 0);
    }

    void launcherRollsBackFailedUpdates()
    {
        QTemporaryDir dir;
        const QString exe = dir.filePath(QStringLiteral("R6 STUDIO.exe"));
        auto put = [](const QString &p, const QByteArray &d) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(d);
        };
        auto content = [](const QString &p) {
            QFile f(p);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        put(exe, "MZ new");
        put(exe + QStringLiteral(".previous"), "MZ old");
        const std::wstring w = exe.toStdWString();
        QVERIFY(!r6update::countStart(w)); // no update pending: nothing to do
        r6update::State st;
        st.version = L"1.2.0";
        st.previousVersion = L"1.1.0";
        QVERIFY(r6update::writeState(w, st));
        QVERIFY(!r6update::countStart(w)); // 1st unconfirmed start
        QVERIFY(!r6update::shouldRollBackAfterExit(w, 0));
        QVERIFY(r6update::shouldRollBackAfterExit(w, 0xC0000005) == false); // one crash is not enough
        QVERIFY(!r6update::countStart(w)); // 2nd
        QVERIFY(r6update::shouldRollBackAfterExit(w, 0xC0000005)); // crashed again: roll back now
        QVERIFY(r6update::countStart(w));                          // or at the 3rd start
        std::wstring err;
        QVERIFY(r6update::rollBack(w, err));
        QCOMPARE(content(exe), QByteArray("MZ old"));
        QCOMPARE(content(exe + QStringLiteral(".failed")), QByteArray("MZ new"));
        QVERIFY(QFileInfo::exists(exe + QStringLiteral(".rolledback")));
        QVERIFY(!QFileInfo::exists(exe + QStringLiteral(".update")));

        // A confirmed update is never rolled back.
        put(exe + QStringLiteral(".previous"), "MZ older");
        st.confirmed = true;
        r6update::writeState(w, st);
        for (int i = 0; i < 5; ++i)
            QVERIFY(!r6update::countStart(w));
        QVERIFY(!r6update::shouldRollBackAfterExit(w, 1));
    }

    void liveUpdateInstallAndRollBack()
    {
        // Prepared by the developer: a release signed by `r6sign` with a TEST key and published on
        // the dev server (storage/updates). R6_UPDATE_TEST_PUBKEY is that key's public half.
        const QString api = qEnvironmentVariable("R6_ONLINE_TEST_API");
        const QString pub = qEnvironmentVariable("R6_UPDATE_TEST_PUBKEY");
        if (api.isEmpty() || pub.isEmpty())
            QSKIP("Set R6_ONLINE_TEST_API and R6_UPDATE_TEST_PUBKEY (see the Stage 10 notes) to run.");
        QTemporaryDir dir;
        const QString exe = dir.filePath(QStringLiteral("R6 STUDIO.exe"));
        {
            QFile f(exe);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("MZ this is the installed 1.1.0");
        }
        OnlineSession session(dir.path());
        QVERIFY(session.setServer(api));
        UpdateManager up(session, dir.filePath(QStringLiteral("data")));
        up.setTrustedKeys(parseTrustedKeys(pub));
        up.setLauncherPath(exe);
        up.setCurrentVersion(QStringLiteral("1.1.0"));
        QVERIFY(up.canInstall());
        up.check();
        QTRY_VERIFY_WITH_TIMEOUT(up.state() != UpdateManager::State::Checking, 10000);
        QVERIFY2(up.state() == UpdateManager::State::Available, qPrintable(up.message()));
        const Release m = *up.available();
        up.install();
        QTRY_VERIFY_WITH_TIMEOUT(up.state() != UpdateManager::State::Downloading, 20000);
        QVERIFY2(up.state() == UpdateManager::State::ReadyToRestart, qPrintable(up.message()));
        QFile f(exe);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex()), QString::fromLatin1(m.sha256));
        f.close();
        r6update::State st;
        QVERIFY(r6update::readState(exe.toStdWString(), st));
        QCOMPARE(QString::fromStdWString(st.version), m.version);
        QCOMPARE(QString::fromStdWString(st.previousVersion), QStringLiteral("1.1.0"));

        // The new version starts and confirms itself.
        UpdateManager after(session, dir.filePath(QStringLiteral("data")));
        after.setLauncherPath(exe);
        after.setCurrentVersion(m.version);
        bool warn = true;
        QVERIFY(after.confirmStartup(&warn).contains(m.version));
        QVERIFY(!warn);
        QVERIFY(r6update::readState(exe.toStdWString(), st) && st.confirmed);
        QCOMPARE(after.previousVersion(), QStringLiteral("1.1.0"));
        // ...and the user goes back by hand.
        QString err;
        QVERIFY(after.rollBack(&err));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("MZ this is the installed 1.1.0"));
        f.close();
        QVERIFY(after.isSkipped(m.version));

        // Re-check from 1.1.0: the same signed information is still fine, but a replay of
        // older information than seen before would be refused (covered in the pure test).
    }

    // Developer aid (not a test): signs a --data-dir profile in on the dev server and leaves it
    // signed in, to look at the signed-in Community tab. Needs R6_ONLINE_TEST_API and
    // R6_ONLINE_SIGNIN_NAMESPACE (the profile's Credential Manager namespace).
    void devSignInProfile()
    {
        const QString api = qEnvironmentVariable("R6_ONLINE_TEST_API");
        const QString ns = qEnvironmentVariable("R6_ONLINE_SIGNIN_NAMESPACE");
        if (api.isEmpty() || ns.isEmpty())
            QSKIP("Developer aid; set R6_ONLINE_TEST_API and R6_ONLINE_SIGNIN_NAMESPACE.");
        QTemporaryDir dir;
        OnlineSession session(dir.path());
        session.setCredentialNamespace(ns);
        QVERIFY(session.setServer(api));
        ScriptedBrowser browser(qEnvironmentVariable("R6_ONLINE_PERSONA", QStringLiteral("ash")));
        browser.attach(session);
        session.signIn();
        QTRY_VERIFY_WITH_TIMEOUT(session.signedIn(), 15000);
    }
};

QTEST_MAIN(OnlineTests)
#include "test_online.moc"
