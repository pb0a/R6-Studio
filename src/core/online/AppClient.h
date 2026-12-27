#pragma once

#include "core/online/OnlineSession.h"
#include "core/pro_settings/ProDatabase.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <optional>

class QTimer;

namespace r6::online {

/// One line on Home, written by the maker of the app.
struct News
{
    QString id;
    QString title;
    QString text;
    std::optional<QUrl> link;
};

/// What the maker changed without an app update: players taken out of or added to Best settings, and
/// the line on Home.
struct AppContent
{
    QString rev;          ///< the server's name for this state
    QStringList hidden;   ///< ids of players that come with the app but no longer show
    QList<ProPlayer> players;
    std::optional<News> news;

    /// Reads the server's answer. Anything odd in it is left out, never shown.
    static AppContent fromJson(const QJsonObject &o);
};

/// Tells the server every 2 minutes that this copy is open, so the maker can see how many people use
/// the app, and picks up AppContent.
///
/// It sends a random id made only for this, the app's version, and, if this PC posted in Community or
/// Recommended buys, the key of that username. Nothing else. Turned off (setSharing), nothing is sent
/// and only the content is asked for. Without a connection the last content is used.
class AppClient : public QObject
{
    Q_OBJECT
public:
    /// `folder`: where the id, the content and the community key are kept.
    AppClient(OnlineSession &session, const QUrl &server, const QString &folder, QObject *parent = nullptr);

    const AppContent &content() const { return m_content; }
    void setSharing(bool on);
    /// Starts with the first message right away.
    void start(bool sharing);

Q_SIGNALS:
    void contentChanged();

private:
    void tick();
    void ping();
    void fetchContent();
    QByteArray id();
    QByteArray communityKey() const;

    OnlineSession &m_session;
    QUrl m_server;
    QString m_idFile;
    QString m_contentFile;
    QString m_communityFile;
    AppContent m_content;
    QTimer *m_timer;
    bool m_sharing = true;
    bool m_opened = false;   ///< the server knows about this start
    bool m_fetching = false;
    int m_sinceContent = 0;  ///< turns since the content was asked for, while not sharing
};

} // namespace r6::online
