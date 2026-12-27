#include "ui/community/FeedPage.h"

#include "app/AppContext.h"
#include "core/online/OnlineSession.h"
#include "core/online/Updates.h"
#include "core/utilities/Paths.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/widgets/FlowLayout.h"
#include "ui/widgets/Widgets.h"

#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace r6 {

using online::ApiResult;

namespace {
constexpr int kPageSize = 18;
constexpr int kMostPerRequest = 60;
constexpr int kMostCards = 90; // keeps memory flat however far someone scrolls
constexpr int kNewsMs = 5000;

QUrl communityServer(AppContext &ctx)
{
    const QString own = ctx.onlineServer(); // set by hand, for development
    return QUrl(own.isEmpty() ? online::UpdateManager::builtInServer() : own);
}
} // namespace

QLabel *FeedPage::text(const QString &s, const QString &role)
{
    auto *l = ui::label(QString(), role);
    l->setTextFormat(Qt::PlainText);
    l->setText(s);
    return l;
}

QString FeedPage::timeAgo(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    if (!t.isValid())
        return {};
    const qint64 s = t.secsTo(QDateTime::currentDateTimeUtc());
    if (s < 60) return QStringLiteral("just now");
    if (s < 3600) return QStringLiteral("%1 min ago").arg(s / 60);
    if (s < 86400) return QStringLiteral("%1 h ago").arg(s / 3600);
    if (s < 86400 * 30) return QStringLiteral("%1 ago").arg(ui::count(s / 86400, QStringLiteral("day")));
    return t.toLocalTime().toString(QStringLiteral("d MMM yyyy"));
}

FeedPage::FeedPage(AppContext &ctx, Client::Kind kind, const Texts &texts, QWidget *parent)
    : QWidget(parent), m_ctx(ctx), m_client(ctx.online(), communityServer(ctx), QDir(Paths::dataDir()).filePath(QStringLiteral("community.json"))), m_kind(kind),
      m_texts(texts)
{
    auto *content = new QWidget;
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 24);
    root->setSpacing(18);
    auto *header = new ui::PageHeader(texts.title, texts.line);
    auto *post = ui::button(texts.post, QStringLiteral("primary"), QStringLiteral("plus"));
    post->setEnabled(m_client.hasServer());
    header->actions()->addWidget(post);
    root->addWidget(header);

    m_search = new QLineEdit;
    m_search->setPlaceholderText(texts.search);
    m_search->setClearButtonEnabled(true);
    m_search->setMaxLength(80);
    root->addWidget(m_search);
    m_status = text(QString(), QStringLiteral("muted"));
    m_status->setWordWrap(true);
    m_newest = ui::button(QStringLiteral("Back to the newest"), QStringLiteral("link"));
    m_newest->hide();
    auto *line = new QHBoxLayout;
    line->addWidget(m_status, 1);
    line->addWidget(m_newest);
    root->addLayout(line);
    auto *host = new QWidget;
    m_grid = new GridFlowLayout(300, 18, host);
    m_grid->setContentsMargins(0, 0, 0, 8);
    root->addWidget(host);
    m_more = ui::button(QStringLiteral("Show more"));
    m_more->hide();
    root->addWidget(m_more, 0, Qt::AlignHCenter);
    root->addStretch();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_scroll = ui::scroll(content);
    outer->addWidget(m_scroll);

    auto *typing = new QTimer(this);
    typing->setSingleShot(true);
    typing->setInterval(300);
    connect(typing, &QTimer::timeout, this, [this] { load(false); });
    connect(m_search, &QLineEdit::textChanged, typing, qOverload<>(&QTimer::start));
    connect(m_more, &QPushButton::clicked, this, [this] { load(true); });
    connect(m_newest, &QPushButton::clicked, this, [this] { load(false); });
    connect(post, &QPushButton::clicked, this, [this] { openForm(); });
    m_news = new QTimer(this);
    m_news->setInterval(kNewsMs);
    connect(m_news, &QTimer::timeout, this, &FeedPage::askForNews);
    // New posts never move what someone is reading: they come in when the list is back at the top.
    connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int y) {
        if (y == 0 && m_waiting)
            load(false, true);
    });
}

void FeedPage::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (!m_client.hasServer()) {
        m_status->setText(QStringLiteral("Not available in this copy."));
        return;
    }
    if (m_news->isActive())
        return;
    m_news->start();
    if (m_rev.isEmpty()) {
        load(false);
        m_client.checkModerator([this] { rebuild(); });
    } else {
        askForNews();
    }
}

void FeedPage::hideEvent(QHideEvent *e)
{
    QWidget::hideEvent(e);
    m_news->stop();
}

void FeedPage::showNewest()
{
    const QSignalBlocker quiet(m_search);
    m_search->clear();
    m_scroll->verticalScrollBar()->setValue(0);
    load(false);
}

void FeedPage::askForNews()
{
    if (m_loading || m_older || !isVisible() || window()->isMinimized())
        return;
    m_client.pulse([this](const ApiResult &r) {
        const QString now = r.json.value(m_kind == Client::Kind::Settings ? QStringLiteral("settings") : QStringLiteral("buys")).toString();
        if (!r.ok() || now.isEmpty() || (now == m_rev && !m_waiting))
            return;
        if (m_scroll->verticalScrollBar()->value() == 0)
            load(false, true);
        else
            m_waiting = true;
    });
}

void FeedPage::load(bool more, bool quiet)
{
    if (!m_client.hasServer())
        return;
    const int seq = ++m_seq;
    m_loading = true;
    m_waiting = false;
    m_more->setEnabled(false);
    if (!quiet && !more)
        m_status->setText(QStringLiteral("Loading..."));
    // A quiet refresh keeps as many posts as are already open.
    const int limit = quiet ? std::clamp(int(m_posts.size()), kPageSize, kMostPerRequest) : kPageSize;
    m_client.list(m_kind, m_search->text().trimmed(), more ? m_next : QString(), limit, [this, seq, more, quiet](const ApiResult &r) {
        if (seq != m_seq)
            return; // a newer search replaced this one
        m_loading = false;
        m_more->setEnabled(true);
        if (!r.ok()) {
            if (!quiet)
                m_status->setText(r.message); // the next look for news tries again
            return;
        }
        const QJsonArray posts = r.json.value(QStringLiteral("posts")).toArray();
        if (!more)
            m_rev = r.json.value(QStringLiteral("rev")).toString();
        m_next = r.json.value(QStringLiteral("next")).toString();
        m_more->setVisible(!m_next.isEmpty());
        const int total = r.json.value(QStringLiteral("total")).toInt();
        m_older = more && (m_older || m_posts.size() >= kMostCards);
        m_newest->setVisible(m_older);
        m_status->setText(total ? ui::count(total, QStringLiteral("post")) : m_search->text().trimmed().isEmpty() ? m_texts.empty : QStringLiteral("Nothing found."));
        if (more) {
            if (m_posts.size() >= kMostCards) {
                m_posts = {};
                m_grid->clear();
                m_scroll->verticalScrollBar()->setValue(0);
            }
            for (const QJsonValue &v : posts) {
                m_posts.append(v);
                m_grid->addWidget(makeCard(v.toObject()));
            }
        } else if (posts != m_posts || !quiet) {
            m_posts = posts;
            rebuild();
        }
    });
}

void FeedPage::rebuild()
{
    m_grid->clear();
    for (const QJsonValue &v : std::as_const(m_posts))
        m_grid->addWidget(makeCard(v.toObject()));
}

// ----------------------------------------------------------------------------- what everyone can do with a post

QPushButton *FeedPage::moreButton(const QString &id, const QList<QPair<QString, std::function<void()>>> &extra)
{
    auto *b = ui::iconButton(QStringLiteral("more"), QStringLiteral("More"));
    connect(b, &QPushButton::clicked, this, [this, b, id, extra] {
        QMenu menu(this);
        for (const auto &a : extra)
            menu.addAction(a.first, this, a.second);
        const bool mine = m_client.isMine(id);
        if (mine || m_client.isModerator())
            menu.addAction(QStringLiteral("Delete"), this, [this, id] { remove(id); });
        if (!mine)
            menu.addAction(QStringLiteral("Report"), this, [this, id] { report(id); });
        menu.exec(b->mapToGlobal(QPoint(0, b->height() + 4)));
    });
    return b;
}

void FeedPage::remove(const QString &id)
{
    if (!dialogs::confirm(this, QStringLiteral("Delete this post?"), QStringLiteral("It is gone for everyone."), QStringLiteral("Delete"), true))
        return;
    m_client.remove(m_kind, id, [this](const ApiResult &r) {
        if (!r.ok())
            m_ctx.notify(ToastType::Error, QStringLiteral("Not deleted"), r.message);
        load(false, true);
    });
}

void FeedPage::report(const QString &id)
{
    if (!dialogs::confirm(this, QStringLiteral("Report this post?"), QStringLiteral("For spam, scams or anything nasty."), QStringLiteral("Report")))
        return;
    m_client.report(m_kind, id, [this](const ApiResult &r) {
        m_ctx.notify(r.ok() ? ToastType::Success : ToastType::Error, r.ok() ? QStringLiteral("Reported") : QStringLiteral("Not reported"), r.ok() ? QString() : r.message);
    });
}

} // namespace r6
