#include "ui/about/AboutPage.h"

#include "app/AppContext.h"
#include "core/online/Updates.h"
#include "ui/widgets/Widgets.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

namespace r6 {

AboutPage::AboutPage(AppContext &ctx, QWidget *parent) : QWidget(parent)
{
    Q_UNUSED(ctx);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    QVBoxLayout *root = nullptr;
    outer->addWidget(ui::page(root));

    const auto link = [this](QPushButton *b, const QString &url) {
        b->setToolTip(url);
        connect(b, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(QUrl(url)); });
    };

    auto *top = new QHBoxLayout;
    top->setSpacing(28);
    top->addWidget(ui::appIcon(112), 0, Qt::AlignTop);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(6);
    texts->addWidget(ui::label(QStringLiteral("Made by Boa"), QStringLiteral("h1")));
    texts->addWidget(ui::label(QStringLiteral("R6 Studio %1. Free, and it always will be.").arg(online::UpdateManager::shownVersion())));
    auto *links = ui::button(QStringLiteral("larp.ink/b"), QStringLiteral("primary"));
    link(links, QStringLiteral("https://larp.ink/b"));
    texts->addSpacing(10);
    auto *linksRow = new QHBoxLayout;
    linksRow->setSpacing(12);
    linksRow->addWidget(links);
    linksRow->addWidget(ui::label(QStringLiteral("Click to see all my links"), QStringLiteral("muted")));
    linksRow->addStretch();
    texts->addLayout(linksRow);
    top->addLayout(texts, 1);
    root->addLayout(top);

    QVBoxLayout *more = nullptr;
    root->addWidget(ui::section(QStringLiteral("Also mine, also free"), QString(), more));
    const auto site = [&](const QString &name, const QString &what, const QString &url) {
        auto *row = new QHBoxLayout;
        row->setSpacing(16);
        auto *l = new QVBoxLayout;
        l->setSpacing(2);
        l->addWidget(ui::label(name, QStringLiteral("h3")));
        auto *text = ui::label(what, QStringLiteral("muted"));
        text->setWordWrap(true);
        l->addWidget(text);
        row->addLayout(l, 1);
        auto *open = ui::button(QStringLiteral("Open"));
        open->setAccessibleName(QStringLiteral("Open %1").arg(name));
        link(open, url);
        row->addWidget(open);
        more->addLayout(row);
    };
    site(QStringLiteral("larp.ink"), QStringLiteral("Here\u2019s another links site. Except everything\u2019s free. No premium, no upgrades. "
                                                  "Every effect, widget and style you\u2019d want on your profile, with more customization than ever."), QStringLiteral("https://larp.ink/"));
    more->addWidget(ui::divider());
    site(QStringLiteral("Gluttony"), QStringLiteral("gluttony.rip\nA site for everything I\u2019ve made. It\u2019s all free."), QStringLiteral("https://gluttony.rip/"));

    root->addStretch();
    root->addWidget(ui::label(QStringLiteral("Boa can see when the app is open. You can turn that off in Settings."), QStringLiteral("caption")));
    root->addWidget(ui::label(QStringLiteral("Not made or approved by Ubisoft. Letters: Sofia Sans, SIL Open Font License."), QStringLiteral("caption")));
}

} // namespace r6
