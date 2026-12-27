#pragma once

#include "core/online/OnlineSession.h"

#include <QByteArray>
#include <QCache>
#include <QJsonObject>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QSize>
#include <QString>
#include <QUrl>
#include <optional>

namespace r6 {
class IniDocument;
}

namespace r6::online {

/// What a player may type, checked here for quick answers and again by the server.
namespace rules {
inline constexpr int kNameMin = 2, kNameMax = 24, kTitleMin = 3, kTitleMax = 80, kNoteMax = 300, kTextMax = 1000, kLinkMax = 1000;
inline constexpr int kPictureSide = 900;          ///< pictures are scaled down to this before sending
inline constexpr int kPictureBytes = 400 * 1024;
/// Letters, digits, spaces and . _ - ; empty string = fine.
QString nameProblem(const QString &name);
/// "amazon.com/dp/1" -> https://amazon.com/dp/1. Only ordinary http(s) links; nothing else is ever opened.
std::optional<QUrl> shopLink(const QString &text);
/// The site a link goes to, for display ("amazon.com").
QString linkSite(const QUrl &url);
/// The part of a settings file that others can use: no comments, no data about this PC, no server region.
QByteArray shareableIni(const IniDocument &doc);
/// Reads any picture, turns it upright, scales it down and writes a plain JPEG without its hidden data
/// (camera, place). Empty if it can't be read.
QByteArray shareablePicture(const QString &path, QString *error);
} // namespace rules

/// The open community: settings and recommended buys that anyone can post with just a username.
/// There is no sign-in. The first post makes a random key on this PC; it owns the username and lets this
/// PC delete its own posts. The key is only sent when posting, deleting or reporting.
class CommunityClient : public QObject
{
    Q_OBJECT
public:
    enum class Kind { Settings, Buys };
    using Callback = OnlineSession::Callback;

    CommunityClient(OnlineSession &session, const QUrl &server, QString identityFile, QObject *parent = nullptr);

    bool hasServer() const { return m_server.isValid() && !m_server.isEmpty(); }

    void list(Kind kind, const QString &search, const QString &before, int limit, Callback cb);
    /// Cheap question asked every few seconds while a page is open: did anything change?
    void pulse(Callback cb);
    void post(Kind kind, QJsonObject body, Callback cb);
    void remove(Kind kind, const QString &id, Callback cb);
    void report(Kind kind, const QString &id, Callback cb);
    void ini(const QString &id, Callback cb);
    /// Asks whether this PC may remove any post; only if it ever posted. isModerator() has the answer.
    void checkModerator(std::function<void()> changed);
    bool isModerator() const { return m_moderator; }

    /// The name used last time, to fill in the form.
    QString username() const;
    bool isMine(const QString &id) const { return m_mine.contains(id); }

    /// A post's picture, fitted into this size, or null while it is being fetched (pictureReady follows).
    QPixmap picture(const QString &id, const QSize &pixels);
    static bool isId(const QString &s);

Q_SIGNALS:
    void pictureReady(const QString &id);

private:
    struct Identity
    {
        QByteArray key;
        QString username;
        QStringList posts;
    };
    Identity load() const;
    bool save(const Identity &i, QString *error) const;
    QUrl url(const QString &path) const;
    static QString name(Kind k) { return k == Kind::Settings ? QStringLiteral("settings") : QStringLiteral("buys"); }

    OnlineSession &m_session;
    QUrl m_server;
    QString m_file;
    QSet<QString> m_mine;
    bool m_moderator = false;
    QCache<QString, QPixmap> m_pixmaps; ///< cost in KB
    QCache<QString, QByteArray> m_files; ///< cost in KB
    QSet<QString> m_loading;
    QSet<QString> m_broken;
};

} // namespace r6::online
