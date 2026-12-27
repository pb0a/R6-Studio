#pragma once

#include "core/online/CommunityClient.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QTimer;

namespace r6 {

class AppContext;
class GridFlowLayout;

/// A page of posts anyone can add to: search, cards, "Show more", and new posts appearing by themselves.
/// Community and Buys only differ in their cards and forms. The server is first contacted when the page
/// is opened, and only asked for news while it is on screen.
class FeedPage : public QWidget
{
    Q_OBJECT
public:
    using Client = online::CommunityClient;
    struct Texts
    {
        QString title, line, post, search, empty;
    };
    FeedPage(AppContext &ctx, Client::Kind kind, const Texts &texts, QWidget *parent = nullptr);

    /// Everything from the server is shown as plain text: never as rich text or links.
    static QLabel *text(const QString &s, const QString &role = QString());
    static QString timeAgo(const QString &iso);

protected:
    virtual QWidget *makeCard(const QJsonObject &post) = 0;
    virtual void openForm() = 0;
    /// The "..." button of a card: `extra` actions, then Report, or Delete for your own posts.
    QPushButton *moreButton(const QString &id, const QList<QPair<QString, std::function<void()>>> &extra = {});
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

    AppContext &m_ctx;
    Client m_client;
    /// Back to the newest posts, without a search.
    void showNewest();

private:
    void load(bool more, bool quiet = false);
    void rebuild();
    void askForNews();
    void remove(const QString &id);
    void report(const QString &id);

    Client::Kind m_kind;
    Texts m_texts;
    QLineEdit *m_search;
    QLabel *m_status;
    QScrollArea *m_scroll;
    GridFlowLayout *m_grid;
    QPushButton *m_more;
    QPushButton *m_newest;
    QTimer *m_news;
    QJsonArray m_posts;
    QString m_next;
    QString m_rev;
    int m_seq = 0;
    bool m_loading = false;
    bool m_older = false;   ///< the newest posts made room for older ones
    bool m_waiting = false; ///< something changed while reading further down
};

} // namespace r6
