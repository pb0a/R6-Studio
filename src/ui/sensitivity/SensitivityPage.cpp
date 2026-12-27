#include "ui/sensitivity/SensitivityPage.h"

#include "app/AppContext.h"
#include "core/ini/IniDocument.h"
#include "core/sensitivity/SensitivityMath.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/dialogs/PresetEditorDialog.h"
#include "ui/sensitivity/MultiplierView.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Figures.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace r6 {

namespace {

constexpr int kSliderReach = 30; ///< the slider covers -30 % to +30 %; the exact box goes further

QLabel *wrapped(const QString &text, const QString &role = QString())
{
    auto *l = ui::label(text, role);
    l->setWordWrap(true);
    return l;
}

/// "5% faster", "2.5% slower", "Same speed".
QString changeText(double percent)
{
    if (std::abs(percent) < 0.05)
        return QStringLiteral("Same speed");
    return QStringLiteral("%1% %2").arg(ui::num(std::abs(percent), 1), percent > 0 ? QStringLiteral("faster") : QStringLiteral("slower"));
}

QString shortValues(const SensitivityProfile &p)
{
    QStringList parts;
    if (p.dpi)
        parts << QStringLiteral("%1 DPI").arg(*p.dpi);
    if (p.horizontal) {
        const QString h = ui::num(*p.horizontal, 1), v = ui::num(p.verticalOrHorizontal(), 1);
        parts << (h == v ? QStringLiteral("slider %1").arg(h) : QStringLiteral("sliders %1 and %2").arg(h, v));
    }
    parts << QStringLiteral("multiplier %1").arg(SensitivityProfile::formatMultiplier(p.multiplierOrDefault()));
    return parts.join(QStringLiteral(", "));
}

} // namespace

SensitivityPage::SensitivityPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 0);
    head->setSpacing(14);
    head->addWidget(new ui::PageHeader(QStringLiteral("Sensitivity"), QString()));
    m_tabs = ui::SegmentedControl::tabs({QStringLiteral("Faster or slower"), QStringLiteral("Multiplier")});
    head->addWidget(m_tabs);
    root->addLayout(head);

    // The calculator is built the first time it is opened.
    m_stack = new QStackedWidget;
    m_stack->addWidget(buildGenerator());
    m_stack->addWidget(new QWidget);
    root->addWidget(m_stack, 1);
    connect(m_tabs, &ui::SegmentedControl::currentChanged, this, &SensitivityPage::showSubTab);
    connect(&m_ctx, &AppContext::calculatorLoadRequested, this, [this](const SensitivityProfile &p, const QString &label) {
        loadProfile(p, label);
    });
    connect(&m_ctx, &AppContext::sensitivitySubTabRequested, this, &SensitivityPage::showSubTab);
    connect(&m_ctx, &AppContext::historyChanged, this, &SensitivityPage::refreshHistory);
    connect(&m_ctx, &AppContext::discoveryChanged, this, &SensitivityPage::updateBar);

    loadProfile(m_ctx.activeProfile(), m_ctx.activeProfileName());
    m_form->setAdsExpanded(false);
    refreshHistory();
}

void SensitivityPage::ensureMultiplier()
{
    if (m_multiplier)
        return;
    m_multiplier = new MultiplierView(m_ctx);
    connect(m_multiplier, &MultiplierView::useInGenerator, this, [this](const SensitivityProfile &p) { loadProfile(p, QStringLiteral("the multiplier calculator")); });
    m_multiplier->setProfile(m_pendingMultiplierProfile);
    QWidget *old = m_stack->widget(1);
    m_stack->insertWidget(1, m_multiplier);
    m_stack->removeWidget(old);
    old->deleteLater();
}

void SensitivityPage::showSubTab(int index)
{
    if (index == 1)
        ensureMultiplier();
    m_tabs->setCurrent(index);
    m_stack->setCurrentIndex(index);
}

SensitivityProfile SensitivityPage::withMouseDpi(SensitivityProfile p) const
{
    if (!p.dpi)
        p.dpi = m_ctx.mouseDpi();
    return p;
}

void SensitivityPage::updateDpiPrompt()
{
    const bool missing = !m_form->profile().dpi;
    m_dpiPrompt->setVisible(missing);
    if (missing)
        m_editStart->setChecked(true);
}

void SensitivityPage::loadProfile(const SensitivityProfile &given, const QString &label)
{
    const SensitivityProfile p = withMouseDpi(given);
    m_startName = label == m_ctx.activeProfileName() ? QStringLiteral("your values") : label;
    m_form->setProfile(p);
    if (p.hasAnyAds())
        m_form->setAdsExpanded(true);
    m_pendingMultiplierProfile = p;
    if (m_multiplier)
        m_multiplier->setProfile(p);
    m_variant = 0;
    m_tabs->setCurrent(0);
    m_stack->setCurrentIndex(0);
    m_editStart->setChecked(false); // opens again by itself when the DPI is missing
    updateDpiPrompt();
    recalc();
}

QWidget *SensitivityPage::buildGenerator()
{
    auto *content = new QWidget;
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(ui::kPageMargin, 18, ui::kPageMargin, 28);
    root->setSpacing(20);

    // ---- How much faster or slower, and what it starts from
    auto *top = new QHBoxLayout;
    top->setSpacing(24);
    m_headline = ui::label(QString(), QStringLiteral("display"));
    top->addWidget(m_headline);
    m_startText = wrapped(QString(), QStringLiteral("muted"));
    m_startText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    top->addWidget(m_startText, 1, Qt::AlignBottom);
    m_editStart = ui::button(QStringLiteral("Change"), QStringLiteral("link"));
    m_editStart->setCheckable(true);
    top->addWidget(m_editStart, 0, Qt::AlignBottom);
    root->addLayout(top);
    root->addWidget(buildStart());

    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(-kSliderReach, kSliderReach);
    m_slider->setPageStep(5);
    m_slider->setValue(5);
    m_slider->setAccessibleName(QStringLiteral("How much faster or slower, in percent"));
    root->addWidget(m_slider);

    auto *steps = new QHBoxLayout;
    steps->setSpacing(8);
    for (int step : {-10, -5, -2, 0, 2, 5, 10}) {
        auto *chip = new QPushButton(step == 0 ? QStringLiteral("Same") : QStringLiteral("%1%2%").arg(step > 0 ? QStringLiteral("+") : QStringLiteral("\u2212")).arg(std::abs(step)));
        chip->setProperty("chip", true);
        chip->setCheckable(true);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, step] { m_percent->setValue(step); updateChips(); });
        m_steps.insert(step, chip);
        steps->addWidget(chip);
    }
    steps->addStretch();
    steps->addWidget(ui::label(QStringLiteral("Exact"), QStringLiteral("muted")));
    m_percent = new QDoubleSpinBox;
    m_percent->setRange(-60, 150);
    m_percent->setDecimals(1);
    m_percent->setSuffix(QStringLiteral(" %"));
    m_percent->setValue(5);
    m_percent->setMinimumWidth(110);
    m_percent->setAccessibleName(QStringLiteral("Exact change in percent"));
    steps->addWidget(m_percent);
    root->addLayout(steps);

    connect(m_slider, &QSlider::valueChanged, this, [this](int v) { m_percent->setValue(v); });
    connect(m_percent, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        const QSignalBlocker block(m_slider);
        m_slider->setValue(std::clamp(int(std::lround(v)), -kSliderReach, kSliderReach));
        m_variant = 0;
        recalc();
    });

    m_error = ui::notice(QString(), QStringLiteral("warning"));
    m_error->hide();
    root->addWidget(m_error);

    // ---- What that does
    m_result = new QWidget;
    auto *rl = new QVBoxLayout(m_result);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(24);
    auto *travel = ui::card();
    auto *tl = new QVBoxLayout(travel);
    tl->setContentsMargins(24, 18, 24, 18);
    tl->setSpacing(12);
    tl->addWidget(ui::label(QStringLiteral("One full turn"), QStringLiteral("h3")));
    m_ruler = new ui::TravelRuler;
    tl->addWidget(m_ruler);
    m_turn = new ui::TurnTable;
    tl->addWidget(m_turn);
    rl->addWidget(travel);

    m_changes = new QGridLayout;
    m_changes->setHorizontalSpacing(24);
    m_changes->setVerticalSpacing(0);
    m_changes->setColumnStretch(0, 5);
    m_changes->setColumnStretch(1, 3);
    m_changes->setColumnStretch(2, 3);
    m_changes->setColumnStretch(3, 2);
    rl->addLayout(m_changes);

    auto *ways = new QHBoxLayout;
    ways->setSpacing(12);
    m_method = new QComboBox;
    m_method->addItem(QStringLiteral("Best fit"), int(GenMethod::Auto));
    m_method->addItem(QStringLiteral("Multiplier"), int(GenMethod::Multiplier));
    m_method->addItem(QStringLiteral("Sliders"), int(GenMethod::Sliders));
    m_method->addItem(QStringLiteral("Mouse DPI"), int(GenMethod::Dpi));
    m_ads = new QComboBox;
    m_ads->addItem(QStringLiteral("Change too"), int(AdsMode::ScaleWithHipfire));
    m_ads->addItem(QStringLiteral("Keep their speed"), int(AdsMode::KeepAdsSpeed));
    m_method->setAccessibleName(QStringLiteral("Change"));
    m_ads->setAccessibleName(QStringLiteral("Scopes"));
    ways->addWidget(ui::label(m_method->accessibleName(), QStringLiteral("muted")));
    ways->addWidget(m_method);
    ways->addSpacing(12);
    ways->addWidget(ui::label(m_ads->accessibleName(), QStringLiteral("muted")));
    ways->addWidget(m_ads);
    ways->addSpacing(12);
    m_again = ui::button(QString(), QStringLiteral("link"), QString(), QStringLiteral("The same speed with other numbers"));
    connect(m_again, &QPushButton::clicked, this, [this] {
        ++m_variant;
        recalc();
    });
    ways->addWidget(m_again);
    ways->addStretch();
    m_showAll = ui::button(QString(), QStringLiteral("link"));
    m_showAll->setCheckable(true);
    connect(m_showAll, &QPushButton::toggled, this, &SensitivityPage::showResult);
    ways->addWidget(m_showAll);
    for (QComboBox *box : {m_method, m_ads})
        connect(box, &QComboBox::currentIndexChanged, this, [this] {
            m_variant = 0;
            recalc();
        });
    rl->addLayout(ways);

    root->addWidget(m_result);

    // ---- Earlier changes
    auto *hist = new QWidget;
    auto *hl = new QVBoxLayout(hist);
    hl->setContentsMargins(0, 4, 0, 0);
    hl->setSpacing(6);
    hl->addWidget(ui::label(QStringLiteral("Earlier results"), QStringLiteral("h3")));
    m_history = new QVBoxLayout;
    m_history->setSpacing(0);
    hl->addLayout(m_history);
    m_historyBox = hist;
    root->addWidget(hist);
    root->addStretch();

    // ---- Bottom bar
    m_barText = ui::label(QString());
    auto *more = ui::button(QStringLiteral("More"), QStringLiteral("link"));
    m_apply = ui::button(QString(), QStringLiteral("primary"));
    connect(more, &QPushButton::clicked, this, [this, more] {
        if (!m_generated)
            return;
        QMenu menu(this);
        menu.addAction(QStringLiteral("Make these my values"), this, [this] {
            remember();
            m_ctx.setActiveProfile(m_generated->generated, QStringLiteral("My settings, %1").arg(changeText(m_generated->achievedPercent).toLower()));
            m_ctx.notify(ToastType::Success, QStringLiteral("These are now your values"),
                         m_generated->dpiChanged ? QStringLiteral("Set your mouse to %1 DPI too.").arg(*m_generated->generated.dpi) : QStringLiteral("Your game files did not change."));
        });
        menu.addAction(QStringLiteral("Save as preset..."), this, [this] {
            remember();
            profileactions::saveAsPreset(m_ctx, this, m_generated->generated, changeText(m_generated->achievedPercent), QStringLiteral("generator"),
                                         QStringLiteral("Experiments"));
        });
        menu.addAction(QStringLiteral("Copy values"), this, [this] {
            remember();
            profileactions::copy(m_ctx, m_generated->generated, QStringLiteral("R6 Studio sensitivity (%1)").arg(changeText(m_generated->achievedPercent)));
        });
        menu.addAction(QStringLiteral("Choose accounts..."), this, [this] {
            remember();
            profileactions::applyToIni(m_ctx, this, m_generated->generated, QStringLiteral("Sensitivity, %1").arg(changeText(m_generated->achievedPercent).toLower()));
        });
        menu.exec(more->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
    });
    connect(m_apply, &QPushButton::clicked, this, [this] {
        if (!m_generated)
            return;
        remember();
        applyflow::runNow(m_ctx, this, m_generated->generated.toIniValues(true), QStringLiteral("Sensitivity, %1").arg(changeText(m_generated->achievedPercent).toLower()));
    });
    m_bar = ui::actionBar(m_barText, {more, m_apply});

    auto *view = new QWidget;
    auto *vl = new QVBoxLayout(view);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    m_scroll = ui::scroll(content);
    vl->addWidget(m_scroll, 1);
    vl->addWidget(m_bar);
    return view;
}

QWidget *SensitivityPage::buildStart()
{
    auto *box = ui::card();
    auto *l = new QVBoxLayout(box);
    l->setContentsMargins(24, 18, 24, 20);
    l->setSpacing(12);
    l->addWidget(ui::label(QStringLiteral("Start from these values"), QStringLiteral("h3")));

    // Mouse DPI is never stored in GameSettings.ini: ask for it right here, with one-click common values.
    m_dpiPrompt = new QWidget;
    m_dpiPrompt->setObjectName(QStringLiteral("dpiPrompt"));
    auto *dp = new QVBoxLayout(m_dpiPrompt);
    dp->setContentsMargins(0, 0, 0, 0);
    dp->setSpacing(10);
    dp->addWidget(wrapped(QStringLiteral("<b>What DPI does your mouse use?</b> You find it in your mouse software.")));
    auto *chips = new QHBoxLayout;
    chips->setSpacing(8);
    for (int dpi : {400, 800, 1200, 1600, 3200}) {
        auto *chip = new QPushButton(QString::number(dpi));
        chip->setProperty("chip", true);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, dpi] { m_form->setDpi(dpi); });
        chips->addWidget(chip);
    }
    chips->addStretch();
    dp->addLayout(chips);
    l->addWidget(m_dpiPrompt);

    m_form = new ProfileForm(true);
    l->addWidget(m_form);
    m_overallNote = ui::notice(QString(), QStringLiteral("warning"));
    m_overallNote->hide();
    l->addWidget(m_overallNote);

    // Remember what the user enters as their mouse DPI (after typing pauses, so "8", "80" are not saved).
    m_dpiSave = new QTimer(this);
    m_dpiSave->setSingleShot(true);
    m_dpiSave->setInterval(700);
    connect(m_dpiSave, &QTimer::timeout, this, &SensitivityPage::saveTypedDpi);
    connect(m_form, &ProfileForm::dpiEdited, this, [this] {
        updateDpiPrompt();
        m_dpiSave->start();
    });
    // The form reports every box it fills in; one update afterwards is enough.
    m_formChanged = new QTimer(this);
    m_formChanged->setSingleShot(true);
    m_formChanged->setInterval(0);
    connect(m_formChanged, &QTimer::timeout, this, [this] {
        m_variant = 0;
        recalc();
    });
    connect(m_form, &ProfileForm::changed, m_formChanged, qOverload<>(&QTimer::start));

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    auto *fromIni = ui::button(QStringLiteral("Read from an account"));
    auto *useActive = ui::button(QStringLiteral("Use my values"), QStringLiteral("link"));
    auto *saveActive = ui::button(QStringLiteral("Make these my values"), QStringLiteral("link"));
    auto *done = ui::button(QStringLiteral("Done"));
    connect(fromIni, &QPushButton::clicked, this, &SensitivityPage::importFromIni);
    connect(useActive, &QPushButton::clicked, this, [this] { loadProfile(m_ctx.activeProfile(), m_ctx.activeProfileName()); });
    connect(saveActive, &QPushButton::clicked, this, [this] {
        m_ctx.setActiveProfile(m_form->profile(), QStringLiteral("My settings"));
        m_ctx.notify(ToastType::Success, QStringLiteral("These are now your values"), QStringLiteral("Your game files did not change."));
    });
    connect(done, &QPushButton::clicked, this, [this] {
        m_editStart->setChecked(false);
        if (!m_form->profile().dpi)
            askForDpi();
    });
    buttons->addWidget(fromIni);
    buttons->addSpacing(8);
    buttons->addWidget(useActive);
    buttons->addWidget(saveActive);
    buttons->addStretch();
    buttons->addWidget(done);
    l->addLayout(buttons);
    box->hide();
    connect(m_editStart, &QPushButton::toggled, box, &QWidget::setVisible);
    return box;
}

void SensitivityPage::saveTypedDpi()
{
    m_dpiSave->stop();
    if (const auto dpi = m_form->profile().dpi; dpi && *dpi >= 50)
        m_ctx.setMouseDpi(*dpi);
    updateDpiPrompt();
}

void SensitivityPage::askForDpi()
{
    updateDpiPrompt();
    m_form->focusDpi();
    m_scroll->ensureWidgetVisible(m_form, 0, 24);
    m_ctx.notify(ToastType::Info, QStringLiteral("Enter your mouse DPI"));
}

GenerationRequest SensitivityPage::currentRequest() const
{
    GenerationRequest req;
    req.base = m_form->profile();
    req.customPercent = m_percent->value();
    req.direction = std::abs(req.customPercent) < 0.05 ? Direction::Similar : Direction::Custom;
    req.method = static_cast<GenMethod>(m_method->currentData().toInt());
    req.adsMode = static_cast<AdsMode>(m_ads->currentData().toInt());
    req.variant = m_variant;
    return req;
}

void SensitivityPage::updateChips()
{
    const double v = m_percent->value();
    for (auto it = m_steps.cbegin(); it != m_steps.cend(); ++it)
        it.value()->setChecked(std::abs(v - it.key()) < 0.05);
}

void SensitivityPage::recalc()
{
    m_formChanged->stop();
    m_remembered = false;
    const GenerationRequest req = currentRequest();
    m_headline->setText(changeText(req.customPercent));
    updateChips();
    m_startText->setText(QStringLiteral("From %1: %2").arg(m_startName, shortValues(req.base)));
    ui::setNotice(m_overallNote,
                  req.base.overall ? QStringLiteral("This file also has MouseSensitivity=%1, so the cm can be off. The change in percent is exact.")
                                         .arg(ui::num(*req.base.overall))
                                   : QString(),
                  QStringLiteral("warning"));

    const GenerationResult r = SensitivityGenerator::generate(req);
    if (r.ok)
        m_generated = r;
    else
        m_generated.reset();
    // Without a DPI the panel above already asks for it.
    ui::setNotice(m_error, r.ok || !req.base.dpi ? QString() : r.error, QStringLiteral("warning"));
    showResult();
}

void SensitivityPage::runGenerate()
{
    if (m_dpiSave->isActive()) // typed just now: remember it first
        saveTypedDpi();
    recalc();
    if (m_generated)
        remember();
    else if (!m_form->profile().dpi)
        askForDpi();
}

void SensitivityPage::remember()
{
    if (!m_generated || m_remembered)
        return;
    m_remembered = true;
    HistoryEntry h;
    h.when = QDateTime::currentDateTime();
    h.original = m_generated->original;
    h.result = m_generated->generated;
    h.percent = m_generated->achievedPercent;
    h.summary = changeText(m_generated->achievedPercent);
    m_ctx.addHistory(h);
}

void SensitivityPage::updateBar()
{
    m_bar->setVisible(m_generated.has_value());
    if (!m_generated)
        return;
    m_apply->setText(applyflow::nowText(m_ctx));
    m_barText->setText(m_generated->dpiChanged ? QStringLiteral("Also set your mouse to %1 DPI.").arg(*m_generated->generated.dpi) : QString());
}

void SensitivityPage::showResult()
{
    updateBar();
    m_result->setVisible(m_generated.has_value());
    if (!m_generated)
        return;
    const GenerationResult &r = *m_generated;
    const SensitivityProfile &o = r.original;
    const SensitivityProfile &g = r.generated;
    m_ruler->setTravel(r.originalCm, r.newCm);
    m_turn->setLines({{QStringLiteral("Now"), o}, {QStringLiteral("New"), g}});

    struct Row
    {
        QString name, now, then, difference;
        bool changed;
    };
    QList<Row> rows;
    auto add = [&](const QString &name, double a, double b, const std::function<QString(double)> &text) {
        rows.append({name, text(a), text(b), a > 0 && std::abs(a - b) > 1e-12 ? ui::pct((b / a - 1) * 100) : QStringLiteral("same"), std::abs(a - b) > 1e-12});
    };
    const auto whole = [](double v) { return ui::num(v, 1); };
    const auto cm = [](double v) { return QStringLiteral("%1 cm").arg(v, 0, 'f', 2); };
    add(QStringLiteral("Mouse DPI"), *o.dpi, *g.dpi, whole);
    add(QStringLiteral("Horizontal slider"), *o.horizontal, *g.horizontal, whole);
    add(QStringLiteral("Vertical slider"), o.verticalOrHorizontal(), g.verticalOrHorizontal(), whole);
    add(QStringLiteral("Mouse multiplier"), o.multiplierOrDefault(), g.multiplierOrDefault(), &SensitivityProfile::formatMultiplier);
    if (o.adsGlobal && g.adsGlobal)
        add(QStringLiteral("Aiming, every scope"), *o.adsGlobal, *g.adsGlobal, whole);
    for (int i = 0; i < kScopeCount; ++i)
        if (o.adsScopes[i] && g.adsScopes[i]) {
            add(QStringLiteral("%1 scope").arg(QString::fromLatin1(scopes()[i].label)), *o.adsScopes[i], *g.adsScopes[i], whole);
        }
    const auto speed = [](double v) { return QStringLiteral("%1%").arg(ui::num(v, 1)); };
    if (std::abs(r.achievedPercentVertical - r.achievedPercent) >= 0.05) {
        add(QStringLiteral("Turn speed, sideways"), 100, 100 + r.achievedPercent, speed);
        add(QStringLiteral("Turn speed, up and down"), 100, 100 + r.achievedPercentVertical, speed);
    } else {
        add(QStringLiteral("Turn speed"), 100, 100 + r.achievedPercent, speed);
    }
    add(QStringLiteral("One full turn"), r.originalCm, r.newCm, cm);

    // ---- What changes
    ui::clearLayout(m_changes);
    const bool all = m_showAll->isChecked();
    int line = 0;
    auto addLine = [&] { m_changes->addWidget(ui::divider(), line++, 0, 1, 4); };
    const QStringList heads{QStringLiteral("Setting"), QStringLiteral("Now"), QStringLiteral("New"), QStringLiteral("Difference")};
    for (int c = 0; c < 4; ++c) {
        auto *h = ui::label(heads[c], QStringLiteral("caption"));
        h->setContentsMargins(0, 4, 0, 6);
        m_changes->addWidget(h, line, c);
    }
    ++line;
    addLine();
    int same = 0;
    for (const Row &row : std::as_const(rows)) {
        const bool steady = !row.changed || row.now == row.then;
        same += steady;
        if (steady && !all)
            continue;
        QLabel *cells[4] = {ui::label(row.name, steady ? QStringLiteral("muted") : QStringLiteral("strong")), ui::label(row.now, QStringLiteral("valueSmall")),
                            ui::label(row.then, steady ? QStringLiteral("valueSmall") : QStringLiteral("resultValue")),
                            ui::label(steady ? QStringLiteral("same") : row.difference, steady ? QStringLiteral("muted") : QString())};
        for (int c = 0; c < 4; ++c) {
            cells[c]->setContentsMargins(0, 8, 0, 8);
            cells[c]->setTextInteractionFlags(Qt::TextSelectableByMouse);
            m_changes->addWidget(cells[c], line, c);
        }
        ++line;
        addLine();
    }

    m_showAll->setVisible(same > 0);
    m_showAll->setText(all ? QStringLiteral("Show only changes") : QStringLiteral("Show all %1").arg(rows.size()));
    m_again->setVisible(r.variantCount > 1);
    m_again->setText(QStringLiteral("Another way (%1 of %2)").arg(r.variant + 1).arg(r.variantCount));
}

void SensitivityPage::importFromIni()
{
    QMenu menu(this);
    for (const ConfigTarget &t : m_ctx.targets()) {
        const QString path = t.filePath;
        menu.addAction(icons::icon(QStringLiteral("ini"), m_ctx.theme().color(ColorRole::TextSecondary), 16), m_ctx.accountName(t), this, [this, path] {
            QString err;
            const auto doc = IniDocument::load(path, &err);
            if (!doc) {
                m_ctx.notify(ToastType::Error, QStringLiteral("Could not read"), err);
                return;
            }
            SensitivityProfile p = SensitivityProfile::fromIni(*doc);
            const SensitivityProfile cur = m_form->profile();
            p.dpi = cur.dpi ? cur.dpi : m_ctx.mouseDpi();
            if (p.aspectRatio.isEmpty())
                p.aspectRatio = cur.aspectRatio;
            if (!p.fov)
                p.fov = cur.fov;
            loadProfile(p, m_ctx.accountName(path));
        });
    }
    if (!menu.isEmpty())
        menu.addSeparator();
    menu.addAction(QStringLiteral("Choose a file..."), this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Read sensitivity from a file"), QString(), QStringLiteral("INI files (*.ini);;All files (*.*)"));
        if (f.isEmpty())
            return;
        QString err;
        const auto doc = IniDocument::load(f, &err);
        if (!doc) {
            m_ctx.notify(ToastType::Error, QStringLiteral("Could not read"), err);
            return;
        }
        SensitivityProfile p = SensitivityProfile::fromIni(*doc);
        if (!p.horizontal && !p.multiplier) {
            m_ctx.notify(ToastType::Warning, QStringLiteral("No sensitivity values in this file"));
            return;
        }
        const SensitivityProfile cur = m_form->profile();
        p.dpi = cur.dpi ? cur.dpi : m_ctx.mouseDpi();
        if (p.aspectRatio.isEmpty())
            p.aspectRatio = cur.aspectRatio;
        m_ctx.recordImport(f, QStringLiteral("INI"));
        loadProfile(p, QFileInfo(f).fileName());
    });
    menu.exec(QCursor::pos());
}

void SensitivityPage::refreshHistory()
{
    ui::clearLayout(m_history);
    const auto &h = m_ctx.settings().history;
    m_historyBox->setVisible(!h.isEmpty());
    for (int i = 0; i < std::min<qsizetype>(8, h.size()); ++i) {
        const HistoryEntry e = h[i];
        auto *line = new QHBoxLayout;
        line->setContentsMargins(0, 6, 0, 6);
        line->setSpacing(16);
        auto *what = ui::label(e.summary, QStringLiteral("strong"));
        what->setMinimumWidth(130);
        line->addWidget(what);
        line->addWidget(ui::label(shortValues(e.result), QStringLiteral("muted")), 1);
        line->addWidget(ui::label(ui::whenText(e.when), QStringLiteral("muted")));
        auto *use = ui::button(QStringLiteral("Use"), QStringLiteral("link"));
        connect(use, &QPushButton::clicked, this, [this, e] { loadProfile(e.result, QStringLiteral("your result %1").arg(ui::whenText(e.when))); });
        line->addWidget(use);
        m_history->addLayout(line);
        m_history->addWidget(ui::divider());
    }
}

} // namespace r6
