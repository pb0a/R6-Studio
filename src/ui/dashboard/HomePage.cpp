#include "ui/dashboard/HomePage.h"

#include "app/AppContext.h"
#include "core/ini/IniDocument.h"
#include "core/ini/ScreenSettings.h"
#include "core/online/AppClient.h"
#include "core/online/CommunityClient.h"
#include "core/sensitivity/SensitivityMath.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/dialogs/PresetEditorDialog.h"
#include "ui/dialogs/ScreenDialog.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Figures.h"
#include "ui/widgets/Widgets.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

QString cmText(const std::optional<double> &cm) { return cm ? QStringLiteral("%1 cm").arg(*cm, 0, 'f', 1) : QString(); }

/// A line in a panel: something on the left, something on the right, a thin line below.
QWidget *row(QWidget *left, QWidget *right)
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto *h = new QHBoxLayout;
    h->setContentsMargins(0, 11, 0, 11);
    h->setSpacing(12);
    h->addWidget(left);
    h->addStretch(1);
    h->addWidget(right);
    v->addLayout(h);
    v->addWidget(ui::divider());
    return w;
}

QLabel *wrapped(const QString &text, const QString &role = QString())
{
    auto *l = ui::label(text, role);
    l->setWordWrap(true);
    return l;
}

} // namespace

HomePage::HomePage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *content = new QWidget;
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 24);
    root->setSpacing(32);

    // ---- A line from the maker; hidden most of the time
    m_news = ui::card();
    m_newsBody = new QHBoxLayout(m_news);
    m_newsBody->setContentsMargins(22, 14, 22, 14);
    m_newsBody->setSpacing(12);
    root->addWidget(m_news);

    // ---- Your sensitivity
    auto *side = new QVBoxLayout;
    side->setSpacing(24);
    auto *head = new QVBoxLayout;
    head->setSpacing(2);
    head->addWidget(ui::label(QStringLiteral("Your sensitivity"), QStringLiteral("h1")));
    m_source = wrapped(QString(), QStringLiteral("muted"));
    head->addWidget(m_source);
    side->addLayout(head);

    auto *top = new QHBoxLayout;
    top->setSpacing(40);
    auto *travel = new QVBoxLayout;
    travel->setSpacing(0);
    m_travel = ui::label(QString(), QStringLiteral("travel"));
    m_travel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_travelText = ui::label(QString(), QStringLiteral("muted"));
    travel->addStretch();
    travel->addWidget(m_travel);
    travel->addWidget(m_travelText);
    travel->addStretch();
    top->addLayout(travel);
    auto *numbers = new QVBoxLayout;
    numbers->setSpacing(18);
    top->addLayout(numbers, 1);
    side->addLayout(top);

    auto *values = new QHBoxLayout;
    values->setSpacing(16);
    auto value = [&](const QString &caption, const QString &tip) {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(0);
        l->addWidget(ui::label(caption, QStringLiteral("caption")));
        auto *v = ui::label(QString(), QStringLiteral("value"));
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->addWidget(v);
        w->setToolTip(tip);
        values->addWidget(w, 1);
        return v;
    };
    m_dpi = value(QStringLiteral("Mouse DPI"), QStringLiteral("Set in your mouse software"));
    m_horizontal = value(QStringLiteral("Horizontal"), QString());
    m_vertical = value(QStringLiteral("Vertical"), QString());
    m_multiplier = value(QStringLiteral("Multiplier"), QStringLiteral("MouseSensitivityMultiplierUnit in the file"));
    numbers->addLayout(values);

    values = new QHBoxLayout;
    values->setSpacing(16);
    m_fov = value(QStringLiteral("Field of view"), QString());
    m_resolution = value(QStringLiteral("Resolution"), QStringLiteral("Only used in fullscreen"));
    m_aspect = value(QStringLiteral("Aspect ratio"), QString());
    m_window = value(QStringLiteral("Window"), QString());
    numbers->addLayout(values);

    auto *scopeBox = new QVBoxLayout;
    scopeBox->setSpacing(6);
    m_scopeText = wrapped(QString(), QStringLiteral("caption"));
    scopeBox->addWidget(m_scopeText);
    m_scopes = new ui::ScopeBars;
    scopeBox->addWidget(m_scopes);
    side->addLayout(scopeBox);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    m_main = ui::button(QString(), QStringLiteral("primary"));
    auto *edit = ui::button(QStringLiteral("Edit values"));
    auto *read = ui::button(QStringLiteral("Read from game"), QStringLiteral("link"));
    connect(m_main, &QPushButton::clicked, this, [this] {
        if (m_ctx.activeProfile().dpi)
            m_ctx.loadIntoCalculator(m_ctx.activeProfile(), m_ctx.activeProfileName());
        else
            editValues();
    });
    connect(edit, &QPushButton::clicked, this, &HomePage::editValues);
    auto *screen = ui::button(QStringLiteral("FOV and resolution"));
    connect(screen, &QPushButton::clicked, this, [this] { screenflow::run(m_ctx, this); });
    connect(read, &QPushButton::clicked, this, &HomePage::readFromGame);
    buttons->addWidget(m_main);
    buttons->addWidget(edit);
    buttons->addWidget(screen);
    buttons->addSpacing(8);
    buttons->addWidget(read);
    buttons->addStretch();
    side->addLayout(buttons);
    root->addLayout(side);

    // ---- Accounts, pros, last change
    auto *panels = new QHBoxLayout;
    panels->setSpacing(20);
    panels->addWidget(panel(QStringLiteral("Accounts"), m_accounts), 1);
    panels->addWidget(panel(QStringLiteral("Pros who turn like you"), m_pros), 1);
    panels->addWidget(panel(QStringLiteral("Last change"), m_change), 1);
    root->addLayout(panels);
    root->addStretch();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(ui::scroll(content));

    connect(&m_ctx, &AppContext::waitingChanged, this, &HomePage::refreshLastChange);
    connect(&m_ctx, &AppContext::discoveryChanged, this, [this] {
        refreshScreen();
        refreshAccounts();
        refreshLastChange();
    });
    connect(&m_ctx, &AppContext::scanningChanged, this, &HomePage::refreshAccounts);
    connect(&m_ctx, &AppContext::backupsChanged, this, &HomePage::refreshLastChange);
    connect(&m_ctx, &AppContext::prosChanged, this, &HomePage::refreshPros);
    connect(&m_ctx, &AppContext::newsChanged, this, &HomePage::refreshNews);
    connect(&m_ctx, &AppContext::profileChanged, this, [this] {
        refreshProfile();
        refreshAccounts();
        refreshPros();
    });
    refreshNews();
    refreshProfile();
    refreshScreen();
    refreshAccounts();
    refreshPros();
    refreshLastChange();
}

QWidget *HomePage::panel(const QString &title, QVBoxLayout *&body)
{
    auto *c = ui::card();
    c->setMinimumWidth(240);
    auto *l = new QVBoxLayout(c);
    l->setContentsMargins(22, 18, 22, 20);
    l->setSpacing(4);
    l->addWidget(ui::label(title, QStringLiteral("h3")));
    body = new QVBoxLayout;
    body->setSpacing(0);
    l->addLayout(body, 1);
    return c;
}

void HomePage::refreshNews()
{
    ui::clearLayout(m_newsBody);
    const online::News *news = m_ctx.news();
    m_news->setVisible(news != nullptr);
    if (!news)
        return;
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    auto add = [&](const QString &text, const QString &role) {
        auto *l = wrapped(QString(), role);
        l->setTextFormat(Qt::PlainText); // written elsewhere, so never read as markup
        l->setText(text);
        texts->addWidget(l);
    };
    add(news->title, QStringLiteral("h3"));
    if (!news->text.isEmpty())
        add(news->text, QStringLiteral("muted"));
    m_newsBody->addLayout(texts, 1);
    if (news->link) {
        auto *open = ui::button(QStringLiteral("Open"), QString(), QString(), online::rules::linkSite(*news->link));
        connect(open, &QPushButton::clicked, this, [url = *news->link] { QDesktopServices::openUrl(url); });
        m_newsBody->addWidget(open, 0, Qt::AlignVCenter);
    }
    auto *close = ui::button(QStringLiteral("Close"), QStringLiteral("link"));
    connect(close, &QPushButton::clicked, &m_ctx, &AppContext::closeNews, Qt::QueuedConnection); // it deletes this button
    m_newsBody->addWidget(close, 0, Qt::AlignVCenter);
}

void HomePage::refreshProfile()
{
    const SensitivityProfile &p = m_ctx.activeProfile();
    m_source->setText(m_ctx.activeProfileName());
    m_dpi->setText(p.dpi ? QString::number(*p.dpi) : QStringLiteral("Not set"));
    m_horizontal->setText(p.horizontal ? ui::num(*p.horizontal, 1) : QStringLiteral("Not set"));
    m_vertical->setText(p.horizontal ? ui::num(p.verticalOrHorizontal(), 1) : QStringLiteral("Not set"));
    m_multiplier->setText(SensitivityProfile::formatMultiplier(p.multiplierOrDefault()));

    const auto cm = p.hipfireCm();
    m_travel->setText(cm ? QStringLiteral("%1 cm").arg(*cm, 0, 'f', 1) : QStringLiteral("? cm"));
    m_travelText->setText(cm ? QStringLiteral("for one full turn") : p.horizontal ? QStringLiteral("Set your mouse DPI") : QStringLiteral("Read your settings from the game"));
    m_main->setText(p.dpi ? QStringLiteral("Make it faster or slower") : QStringLiteral("Set your mouse DPI"));

    QList<ui::ScopeBars::Bar> bars;
    for (int i = 0; i < kScopeCount; ++i)
        if (p.adsScopes[i])
            bars.append({QString::fromLatin1(scopes()[i].label), *p.adsScopes[i], cmText(p.scopeCm(i))});
    bool perScope = !bars.isEmpty() && p.adsUseSpecific.value_or(true);
    if (!perScope && p.adsGlobal) { // the same slider everywhere, but every scope turns at its own speed
        bars.clear();
        for (int i = 0; i < kScopeCount; ++i)
            bars.append({QString::fromLatin1(scopes()[i].label), *p.adsGlobal, cmText(p.scopeCm(i))});
    }
    m_scopes->setBars(bars);
    m_scopes->setVisible(!bars.isEmpty() && (perScope || p.adsGlobal));
    m_scopeText->setText(perScope                 ? QStringLiteral("Scopes")
                         : p.adsGlobal            ? QStringLiteral("Scopes: %1 on every scope").arg(ui::num(*p.adsGlobal, 1))
                         : p.legacyAds            ? QStringLiteral("Scopes: %1").arg(ui::num(*p.legacyAds, 1))
                                                  : QStringLiteral("Scopes: not set"));
}

/// Read from the main account's file, because these only live in the game's own settings.
void HomePage::refreshScreen()
{
    const auto target = m_ctx.primaryTarget();
    const auto doc = target && !target->cloudOnly ? IniDocument::load(target->filePath, nullptr) : std::nullopt;
    const ScreenSettings s = doc ? ScreenSettings::fromIni(*doc) : ScreenSettings();
    const QString none = QStringLiteral("Not set");
    auto text = [&](const QString &v) { return v.isEmpty() ? none : v; };
    m_fov->setText(s.fov ? ui::num(*s.fov, 0) : none);
    m_resolution->setText(text(ScreenSettings::sizeText(s.resolution)));
    m_aspect->setText(!s.aspect ? none : *s.aspect < ScreenSettings::FirstRatio ? QStringLiteral("Not stretched") : text(ScreenSettings::aspectName(*s.aspect)));
    m_window->setText(!s.windowMode ? none : *s.windowMode == ScreenSettings::Borderless ? QStringLiteral("Borderless") : text(ScreenSettings::windowModeName(*s.windowMode)));
}

void HomePage::refreshAccounts()
{
    ui::clearLayout(m_accounts);
    const QList<ConfigTarget> targets = m_ctx.targetsMainFirst();
    auto buttonRow = [this](const QList<QWidget *> &widgets) {
        m_accounts->addStretch();
        auto *h = new QHBoxLayout;
        h->setContentsMargins(0, 16, 0, 0);
        h->setSpacing(12);
        for (QWidget *w : widgets)
            h->addWidget(w);
        h->addStretch();
        m_accounts->addLayout(h);
    };
    if (targets.isEmpty()) {
        m_accounts->addSpacing(8);
        if (m_ctx.scanning()) {
            m_accounts->addWidget(wrapped(QStringLiteral("Looking for your accounts...")));
            m_accounts->addStretch();
            return;
        }
        m_accounts->addWidget(wrapped(QStringLiteral("No accounts found. Start Siege once, then look again.")));
        auto *again = ui::button(QStringLiteral("Look again"));
        auto *folder = ui::button(QStringLiteral("Choose folder"), QStringLiteral("link"));
        connect(again, &QPushButton::clicked, &m_ctx, &AppContext::rescan);
        connect(folder, &QPushButton::clicked, this, [this] {
            const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the folder that holds GameSettings.ini"));
            if (!dir.isEmpty())
                m_ctx.addManualConfigDir(dir);
        });
        buttonRow({again, folder});
        return;
    }

    const QList<IniValue> wanted = m_ctx.activeProfile().toIniValues(true);
    int behind = 0;
    QStringList behindPaths;
    constexpr int kShown = 4;
    for (int i = 0; i < targets.size(); ++i) {
        const ConfigTarget &t = targets[i];
        int differ = 0;
        const auto doc = t.cloudOnly ? std::nullopt : IniDocument::load(t.filePath, nullptr);
        if (doc)
            for (const ChangeEntry &c : IniDiff::changes(*doc, wanted))
                differ += c.kind != ChangeEntry::Kind::Unchanged;
        if (doc && differ > 0) {
            ++behind;
            behindPaths << t.filePath;
        }
        if (i >= kShown)
            continue;
        auto *name = ui::button(m_ctx.accountName(t), QStringLiteral("link"), QString(),
                                QStringLiteral("Rename\n%1").arg(QDir::toNativeSeparators(t.filePath)));
        name->setProperty("plain", true);
        connect(name, &QPushButton::clicked, this, [this, path = t.filePath] { renameAccount(path); });
        auto *state = !doc ? ui::label(t.cloudOnly ? QStringLiteral("In the cloud only") : QStringLiteral("Can't be read"), QStringLiteral("muted"))
                      : differ == 0
                          ? ui::label(QStringLiteral("Up to date"), QStringLiteral("success"))
                          : ui::label(differ == 1 ? QStringLiteral("1 setting differs") : QStringLiteral("%1 settings differ").arg(differ), QStringLiteral("warning"));
        m_accounts->addWidget(row(name, state));
    }
    if (targets.size() > kShown) {
        auto *more = ui::label(QStringLiteral("and %1 more").arg(targets.size() - kShown), QStringLiteral("muted"));
        more->setContentsMargins(0, 10, 0, 0);
        m_accounts->addWidget(more);
    }
    if (behind == 0) {
        auto *files = ui::button(QStringLiteral("Open game files"));
        connect(files, &QPushButton::clicked, this, [this] { m_ctx.showIniSubTab(0); });
        buttonRow({files});
        return;
    }
    const QString target = behind == 1 ? fontMetrics().elidedText(m_ctx.accountName(behindPaths.first()), Qt::ElideRight, 110)
                                       : QStringLiteral("%1 accounts").arg(behind);
    auto *copy = ui::button(QStringLiteral("Use this in %1").arg(target),
                            QString());
    connect(copy, &QPushButton::clicked, this, [this, wanted, behindPaths] {
        applyflow::run(m_ctx, this, wanted, QStringLiteral("Your sensitivity"), QStringLiteral("Use this sensitivity"), behindPaths);
    });
    buttonRow({copy});
}

void HomePage::refreshPros()
{
    ui::clearLayout(m_pros);
    const SensitivityProfile &me = m_ctx.activeProfile();
    if (!me.dpi || !me.horizontal) {
        m_pros->addSpacing(8);
        m_pros->addWidget(wrapped(QStringLiteral("Set your mouse DPI to see them.")));
    } else {
        const double mine = sens::cmPer360(*me.dpi, *me.horizontal, me.multiplierOrDefault());
        QList<QPair<double, ProPlayer>> near;
        for (const ProPlayer &p : m_ctx.pros().players())
            if (const auto cm = p.cmPer360(); cm && p.category == profilecat::Pro && p.plausible())
                near.append({std::abs(std::log(*cm / mine)), p});
        std::stable_sort(near.begin(), near.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        for (int i = 0; i < std::min<qsizetype>(2, near.size()); ++i) {
            const ProPlayer p = near[i].second;
            auto *who = new QWidget;
            auto *h = new QHBoxLayout(who);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(8);
            auto *name = ui::button(p.name, QStringLiteral("link"));
            connect(name, &QPushButton::clicked, this, [this, p] { PlayerDetailDialog(m_ctx, p, this).exec(); });
            h->addWidget(name);
            h->addWidget(ui::label(p.team, QStringLiteral("muted")));
            m_pros->addWidget(row(who, ui::label(QStringLiteral("%1 cm").arg(*p.cmPer360(), 0, 'f', 1))));
        }
    }
    m_pros->addStretch();
    auto *all = ui::button(QStringLiteral("See all"));
    connect(all, &QPushButton::clicked, this, [this] { m_ctx.navigate(TabPro); });
    m_pros->addSpacing(16);
    m_pros->addWidget(all, 0, Qt::AlignLeft);
}

void HomePage::refreshLastChange()
{
    ui::clearLayout(m_change);
    m_lastChange = LastChange::find(m_ctx.backups());
    m_change->addSpacing(8);
    if (!m_ctx.waitingChange().isEmpty()) {
        m_change->addWidget(wrapped(QStringLiteral("Waiting for you to close Siege: %1.").arg(m_ctx.waitingChange())));
        m_change->addStretch();
        m_change->addSpacing(16);
        auto *cancel = ui::button(QStringLiteral("Cancel"));
        connect(cancel, &QPushButton::clicked, &m_ctx, &AppContext::cancelWaitingChange);
        m_change->addWidget(cancel, 0, Qt::AlignLeft);
        return;
    }
    if (!m_lastChange) {
        m_change->addWidget(wrapped(QStringLiteral("Nothing yet. You can undo changes here.")));
        m_change->addStretch();
        return;
    }
    const LastChange &c = *m_lastChange;
    const QString where = c.files.size() == 1 ? QStringLiteral("in %1").arg(m_ctx.accountName(c.files.first())) : QStringLiteral("on %1 accounts").arg(c.files.size());
    m_change->addWidget(wrapped(c.undone ? QStringLiteral("Undone.")
                                         : QStringLiteral("%1 %2, %3.").arg(c.summary(), where, ui::whenText(c.when))));
    m_change->addStretch();
    m_change->addSpacing(16);
    auto *b = ui::button(c.undone ? QStringLiteral("Show backups") : QStringLiteral("Undo"));
    if (c.undone)
        connect(b, &QPushButton::clicked, this, [this] { m_ctx.showIniSubTab(3); });
    else
        connect(b, &QPushButton::clicked, this, &HomePage::undoLastChange);
    m_change->addWidget(b, 0, Qt::AlignLeft);
}

void HomePage::undoLastChange()
{
    if (!m_lastChange || m_lastChange->undone)
        return;
    const LastChange c = *m_lastChange;
    if (!dialogs::confirm(this, QStringLiteral("Undo this change?"),
                          QStringLiteral("%1 goes back to before the change %2. Close Siege first.")
                              .arg(c.files.size() == 1 ? m_ctx.accountName(c.files.first()) : QStringLiteral("Every one of the %1 accounts").arg(c.files.size()), ui::whenText(c.when)),
                          QStringLiteral("Undo")))
        return;
    const QString inUse = m_ctx.fileInUse(c.files);
    QStringList problems;
    for (int i = 0; i < c.backupIds.size(); ++i) {
        QString err;
        if (!m_ctx.backups().restore(c.backupIds[i], &err))
            problems << QStringLiteral("%1: %2").arg(m_ctx.accountName(c.files[i]), err);
    }
    if (!inUse.isEmpty() && m_ctx.fileInUse({inUse}).isEmpty())
        m_ctx.useSensitivityFrom(inUse);
    m_ctx.backupsEdited();
    m_ctx.rescan();
    if (problems.isEmpty())
        m_ctx.notify(ToastType::Success, QStringLiteral("Change undone"));
    else
        dialogs::message(this, QStringLiteral("Not everything could be undone"),
                         QStringLiteral("Try again from Game files, Backups."), QStringLiteral("error"),
                         problems.join(QLatin1Char('\n')));
}

void HomePage::renameAccount(const QString &filePath)
{
    bool ok = false;
    const QString name = dialogs::askText(this, QStringLiteral("Rename this account"), QStringLiteral("Name"), m_ctx.accountName(filePath), &ok);
    if (ok)
        m_ctx.setAccountName(filePath, name);
}

void HomePage::editValues()
{
    R6Dialog d(this, QStringLiteral("Edit your sensitivity"));
    d.resize(780, 400);
    auto *form = new ProfileForm(true);
    form->setProfile(m_ctx.activeProfile());
    d.body()->addWidget(form);
    d.body()->addStretch();
    d.addCancel();
    auto *keep = d.addButton(QStringLiteral("Only save here"));
    auto *save = d.addButton(applyflow::nowText(m_ctx), QStringLiteral("primary"));
    save->setDefault(true);
    bool toGame = true;
    connect(save, &QPushButton::clicked, &d, &QDialog::accept);
    connect(keep, &QPushButton::clicked, &d, [&] {
        toGame = false;
        d.accept();
    });
    if (!m_ctx.activeProfile().dpi)
        form->focusDpi();
    if (d.exec() != QDialog::Accepted)
        return;
    const SensitivityProfile before = m_ctx.activeProfile(), after = form->profile();
    if (const auto dpi = after.dpi)
        m_ctx.setMouseDpi(*dpi);
    // Only adding the DPI (which no file holds) keeps the note of where the values were read.
    SensitivityProfile sameDpi = after;
    sameDpi.dpi = before.dpi;
    const bool onlyDpi = sameDpi.toJson() == before.toJson();
    m_ctx.setActiveProfile(after, onlyDpi ? m_ctx.activeProfileName() : QStringLiteral("Edited by you"));
    // The DPI is a setting of the mouse, so with nothing else changed there is nothing to put in the game.
    if (toGame && !onlyDpi)
        applyflow::runNow(m_ctx, this, after.toIniValues(true), QStringLiteral("Your values"));
    else
        m_ctx.notify(ToastType::Success, QStringLiteral("Saved"));
}

void HomePage::readFromGame()
{
    const auto target = m_ctx.primaryTarget();
    if (!target) {
        dialogs::message(this, QStringLiteral("No Siege settings found"),
                         QStringLiteral("Start Siege once, or add your folder in Settings."), QStringLiteral("warning"));
        return;
    }
    QString err;
    if (!m_ctx.useSensitivityFrom(target->filePath, &err)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not read your sensitivity"), err);
        return;
    }
    const std::optional<int> dpi = m_ctx.activeProfile().dpi;
    m_ctx.notify(ToastType::Success, QStringLiteral("Read from %1").arg(m_ctx.accountName(*target)),
                 dpi ? QString() : QStringLiteral("Set your mouse DPI too. Siege does not store it."));
}

} // namespace r6
