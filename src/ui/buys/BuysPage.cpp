#include "ui/buys/BuysPage.h"

#include "app/AppContext.h"
#include "core/appearance/Theme.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace r6 {

using online::ApiResult;
using online::CommunityClient;
namespace rules = online::rules;

namespace {
constexpr int kShortText = 130;

/// A post's picture. It holds no image itself: the client's small cache does, and because it asks for the
/// picture only when it is painted, pictures further down the page are not loaded at all.
class PostPicture : public QWidget
{
public:
    PostPicture(CommunityClient &client, const QString &id, const QSize &load, std::function<void()> clicked = {})
        : m_client(client), m_id(id), m_load(load), m_clicked(std::move(clicked))
    {
        if (m_clicked)
            setCursor(Qt::PointingHandCursor);
        QObject::connect(&client, &CommunityClient::pictureReady, this, [this](const QString &ready) {
            if (ready == m_id)
                update();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        auto *tm = ThemeManager::instance();
        if (tm)
            p.fillRect(rect(), tm->color(ColorRole::Input));
        const QPixmap pix = m_client.picture(m_id, m_load);
        if (pix.isNull()) {
            if (tm)
                p.drawPixmap(QRect(rect().center() - QPoint(14, 14), QSize(28, 28)), icons::pixmap(QStringLiteral("image"), tm->color(ColorRole::TextSecondary), 28, devicePixelRatioF()));
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QRect r(QPoint(), pix.size().scaled(size(), Qt::KeepAspectRatio));
        r.moveCenter(rect().center());
        p.drawPixmap(r, pix);
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (m_clicked && e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()))
            m_clicked();
    }

private:
    CommunityClient &m_client;
    QString m_id;
    QSize m_load;
    std::function<void()> m_clicked;
};
} // namespace

BuysPage::BuysPage(AppContext &ctx, QWidget *parent)
    : FeedPage(ctx, Client::Kind::Buys,
               {QStringLiteral("Recommended buys"), QStringLiteral("Gear other players like."), QStringLiteral("Recommend something"),
                QStringLiteral("Search, for example mousepad"), QStringLiteral("Nothing here yet. Recommend the first one.")},
               parent)
{
}

QPushButton *BuysPage::shopButton(const QJsonObject &post, const QString &variant)
{
    const auto link = rules::shopLink(post.value(QStringLiteral("url")).toString());
    QString site = link ? rules::linkSite(*link) : QString();
    if (site.size() > 28)
        site = QStringLiteral("...") + site.right(25); // the end of the name says whose site it is
    auto *b = ui::button(link ? QStringLiteral("Open %1").arg(site) : QStringLiteral("No link"), variant, link ? QStringLiteral("link") : QString());
    b->setEnabled(link.has_value());
    if (link) {
        b->setToolTip(link->toString(QUrl::FullyEncoded).left(200));
        connect(b, &QPushButton::clicked, this, [url = *link] { QDesktopServices::openUrl(url); });
    }
    return b;
}

QWidget *BuysPage::makeCard(const QJsonObject &post)
{
    const QString id = post.value(QStringLiteral("id")).toString();
    auto *card = ui::card();
    auto *l = new QVBoxLayout(card);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(8);
    if (post.value(QStringLiteral("picture")).toBool()) {
        auto *pic = new PostPicture(m_client, id, QSize(480, 280), [this, post] { openDetails(post); });
        pic->setFixedHeight(170);
        l->addWidget(pic);
    }
    auto *top = new QHBoxLayout;
    auto *title = text(post.value(QStringLiteral("title")).toString().left(rules::kTitleMax), QStringLiteral("h3"));
    title->setWordWrap(true);
    top->addWidget(title, 1);
    top->addWidget(moreButton(id), 0, Qt::AlignTop);
    l->addLayout(top);
    l->addWidget(text(QStringLiteral("%1, %2").arg(post.value(QStringLiteral("username")).toString().left(rules::kNameMax), timeAgo(post.value(QStringLiteral("createdAt")).toString())),
                      QStringLiteral("muted")));
    const QString why = post.value(QStringLiteral("text")).toString().left(rules::kTextMax);
    const QString brief = why.simplified();
    const bool cut = brief.size() > kShortText;
    if (!brief.isEmpty()) {
        const int space = int(brief.lastIndexOf(QLatin1Char(' '), kShortText));
        auto *t = text(cut ? brief.left(space > 60 ? space : kShortText) + QStringLiteral("...") : brief);
        t->setWordWrap(true);
        l->addWidget(t);
    }
    l->addStretch();
    auto *actions = new QHBoxLayout;
    actions->setSpacing(14);
    actions->addWidget(shopButton(post));
    if (cut) {
        auto *more = ui::button(QStringLiteral("Read more"), QStringLiteral("link"));
        connect(more, &QPushButton::clicked, this, [this, post] { openDetails(post); });
        actions->addWidget(more);
    }
    actions->addStretch();
    l->addLayout(actions);
    return card;
}

void BuysPage::openDetails(const QJsonObject &post)
{
    R6Dialog d(this, post.value(QStringLiteral("title")).toString().left(rules::kTitleMax),
               QStringLiteral("Recommended by %1").arg(post.value(QStringLiteral("username")).toString().left(rules::kNameMax)));
    for (QLabel *l : d.findChildren<QLabel *>())
        l->setTextFormat(Qt::PlainText); // the title is someone else's text
    d.resize(640, 0);
    if (post.value(QStringLiteral("picture")).toBool()) {
        auto *pic = new PostPicture(m_client, post.value(QStringLiteral("id")).toString(), QSize(900, 560));
        pic->setFixedHeight(340);
        d.body()->addWidget(pic);
    }
    if (const QString why = post.value(QStringLiteral("text")).toString().left(rules::kTextMax); !why.isEmpty()) {
        auto *t = text(why);
        t->setWordWrap(true);
        d.body()->addWidget(t);
    }
    d.body()->addStretch();
    d.addCancel(QStringLiteral("Close"));
    d.footer()->addWidget(shopButton(post, QStringLiteral("primary")));
    d.exec();
}

void BuysPage::openForm()
{
    R6Dialog d(this, QStringLiteral("Recommend something"), QStringLiteral("Everyone can see it. Nobody can change it."));
    d.setObjectName(QStringLiteral("shareBuy"));
    d.resize(540, 0);
    auto *name = new QLineEdit(m_client.username());
    name->setObjectName(QStringLiteral("username"));
    name->setMaxLength(rules::kNameMax);
    auto *title = new QLineEdit;
    title->setPlaceholderText(QStringLiteral("For example Padsmith mousepad"));
    title->setMaxLength(rules::kTitleMax);
    auto *link = new QLineEdit;
    link->setPlaceholderText(QStringLiteral("https://amazon.com/..."));
    link->setMaxLength(rules::kLinkMax);
    auto *why = new QPlainTextEdit;
    why->setPlaceholderText(QStringLiteral("What makes it good?"));
    why->setTabChangesFocus(true);
    why->setFixedHeight(92);
    auto *file = new ui::DropZone(QStringLiteral("Drop a picture here"), QStringLiteral("or click to pick one"),
                                  {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp"), QStringLiteral("bmp")});
    auto *thumb = new QLabel;
    thumb->hide();
    file->makeStrip({thumb}, QStringLiteral("image"));
    auto *status = ui::notice(QString(), QStringLiteral("error"));
    status->setTextFormat(Qt::PlainText);
    status->hide();
    d.body()->addWidget(ui::field(QStringLiteral("Username"), name));
    d.body()->addWidget(ui::field(QStringLiteral("What is it?"), title));
    d.body()->addWidget(ui::field(QStringLiteral("Link"), link));
    d.body()->addWidget(ui::field(QStringLiteral("Why buy it?"), why));
    d.body()->addWidget(ui::field(QStringLiteral("Picture"), file));
    d.body()->addWidget(status);
    d.body()->addStretch();
    d.addCancel();
    auto *go = d.addButton(QStringLiteral("Post"), QStringLiteral("primary"));
    auto fail = [status](const QString &msg) {
        ui::setNotice(status, msg, QStringLiteral("error"));
        status->show();
    };

    QByteArray picture;
    connect(file, &ui::DropZone::fileDropped, &d, [&](const QString &path) {
        QString err;
        const QByteArray jpeg = rules::shareablePicture(path, &err);
        if (jpeg.isEmpty())
            return fail(err);
        picture = jpeg;
        status->hide();
        thumb->setPixmap(QPixmap::fromImage(QImage::fromData(jpeg).scaled(96, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        thumb->show();
        file->setTexts(QFileInfo(path).fileName(), QStringLiteral("Click to change it"));
    });
    connect(file, &ui::DropZone::rejected, &d, fail);
    connect(go, &QPushButton::clicked, &d, [&] {
        if (const QString p = rules::nameProblem(name->text()); !p.isEmpty())
            return fail(p);
        if (title->text().trimmed().size() < rules::kTitleMin)
            return fail(QStringLiteral("Say what it is."));
        const auto url = rules::shopLink(link->text());
        if (!url)
            return fail(QStringLiteral("Add a link, like https://amazon.com/..."));
        const QString reason = why->toPlainText().trimmed();
        if (reason.size() > rules::kTextMax)
            return fail(QStringLiteral("Keep the description under %1 characters.").arg(rules::kTextMax));
        go->setEnabled(false);
        d.setBusy(true); // once sent it cannot be recalled; requests time out by themselves
        m_client.post(Client::Kind::Buys,
                      {{QStringLiteral("username"), name->text().simplified()},
                       {QStringLiteral("title"), title->text().simplified()},
                       {QStringLiteral("url"), url->toString(QUrl::FullyEncoded)},
                       {QStringLiteral("text"), reason},
                       {QStringLiteral("picture"), picture.isEmpty() ? QJsonValue() : QJsonValue(QString::fromLatin1(picture.toBase64()))}},
                      [&](const ApiResult &r) {
                          d.setBusy(false);
                          go->setEnabled(true);
                          if (r.ok())
                              d.accept();
                          else
                              fail(r.message);
                      });
    });
    if (d.exec() == QDialog::Accepted) {
        m_ctx.notify(ToastType::Success, QStringLiteral("Posted"));
        showNewest();
    }
}

} // namespace r6
