#include "ui/sensitivity/MultiplierView.h"

#include "app/AppContext.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace r6 {

namespace {

QDoubleSpinBox *dspin(double min, double max, int decimals, double step, const QString &suffix = QString())
{
    auto *s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setDecimals(decimals);
    s->setSingleStep(step);
    s->setSuffix(suffix);
    s->setAccelerated(true);
    return s;
}

QSpinBox *ispin(int min, int max, int step)
{
    auto *s = new QSpinBox;
    s->setRange(min, max);
    s->setSingleStep(step);
    s->setAccelerated(true);
    return s;
}

} // namespace

MultiplierView::MultiplierView(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *content = new QWidget;
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(ui::kPageMargin, 20, ui::kPageMargin, 28);
    root->setSpacing(28);

    auto *top = new QHBoxLayout;
    top->setSpacing(40);

    // ---- Inputs
    auto *in = new QWidget;
    auto *il = new QVBoxLayout(in);
    il->setContentsMargins(0, 0, 0, 0);
    il->setSpacing(14);
    auto *ih = new QHBoxLayout;
    ih->addWidget(ui::label(QStringLiteral("What you have now"), QStringLiteral("h3")));
    ih->addStretch();
    auto *useActive = ui::button(QStringLiteral("Use my values"), QStringLiteral("link"));
    connect(useActive, &QPushButton::clicked, this, [this] { setProfile(m_ctx.activeProfile()); });
    ih->addWidget(useActive);
    il->addLayout(ih);
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(10);
    m_dpi = ispin(50, 64000, 50);
    m_h = dspin(1, 100, 0, 1);
    m_v = dspin(1, 100, 0, 1);
    m_mult = dspin(0.000001, 1, 6, 0.0005);
    g->addWidget(ui::field(QStringLiteral("Mouse DPI"), m_dpi), 0, 0);
    g->addWidget(ui::field(QStringLiteral("Horizontal"), m_h), 0, 1);
    g->addWidget(ui::field(QStringLiteral("Vertical"), m_v), 0, 2);
    g->addWidget(ui::field(QStringLiteral("Current multiplier"), m_mult, QStringLiteral("Normally 0.02")), 0, 3);
    for (int c = 0; c < 4; ++c)
        g->setColumnStretch(c, 1);
    il->addLayout(g);

    il->addSpacing(10);
    il->addWidget(ui::label(QStringLiteral("What do you want?"), QStringLiteral("h3")));
    m_mode = new ui::SegmentedControl({QStringLiteral("Another slider"), QStringLiteral("Another DPI"), QStringLiteral("A set distance"),
                                       QStringLiteral("Fix what I measured")});
    m_mode->setItemToolTip(0, QStringLiteral("Same speed with another slider"));
    m_mode->setItemToolTip(1, QStringLiteral("Same speed with another DPI"));
    m_mode->setItemToolTip(2, QStringLiteral("Turn once with this many cm"));
    m_mode->setItemToolTip(3, QStringLiteral("You measured a full turn and want another distance"));
    il->addWidget(m_mode);
    m_modeStack = new QStackedWidget;
    m_targetSlider = ispin(1, 100, 1);
    m_targetSlider->setValue(50);
    m_newDpi = ispin(50, 64000, 50);
    m_newDpi->setValue(1600);
    m_targetCm = dspin(0.5, 500, 2, 0.5, QStringLiteral(" cm"));
    m_targetCm->setValue(35);
    m_desired = dspin(0.5, 500, 2, 0.5, QStringLiteral(" cm"));
    m_desired->setValue(30);
    m_measured = dspin(0.5, 500, 2, 0.5, QStringLiteral(" cm"));
    m_measured->setValue(31);
    m_measuredSlider = ispin(1, 100, 1);
    m_measuredSlider->setValue(50);
    auto page = [](std::initializer_list<QWidget *> widgets) {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(12);
        for (QWidget *x : widgets)
            l->addWidget(x, 1);
        l->addStretch(2);
        return w;
    };
    m_modeStack->addWidget(page({ui::field(QStringLiteral("New horizontal slider"), m_targetSlider)}));
    m_modeStack->addWidget(page({ui::field(QStringLiteral("New DPI"), m_newDpi)}));
    m_modeStack->addWidget(page({ui::field(QStringLiteral("cm for one full turn"), m_targetCm)}));
    m_modeStack->addWidget(page({ui::field(QStringLiteral("Distance you want"), m_desired), ui::field(QStringLiteral("Distance you measured"), m_measured),
                                 ui::field(QStringLiteral("Slider to use"), m_measuredSlider)}));
    il->addWidget(m_modeStack);
    il->addStretch();
    top->addWidget(in, 3);

    // ---- Result
    auto *res = ui::card();
    auto *rl = new QVBoxLayout(res);
    rl->setContentsMargins(24, 18, 24, 20);
    rl->setSpacing(8);
    rl->addWidget(ui::label(QStringLiteral("Use this multiplier"), QStringLiteral("h3")));
    m_recommended = ui::label(QStringLiteral("-"), QStringLiteral("display"));
    m_recommended->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rl->addWidget(m_recommended);
    m_current = ui::label(QString(), QStringLiteral("muted"));
    rl->addWidget(m_current);
    rl->addWidget(ui::divider());
    m_resultSliders = ui::label(QString());
    m_resultSliders->setWordWrap(true);
    rl->addWidget(m_resultSliders);
    m_resultCm = ui::label(QString(), QStringLiteral("muted"));
    m_resultCm->setWordWrap(true);
    rl->addWidget(m_resultCm);
    m_error = ui::notice(QString(), QStringLiteral("error"));
    m_error->hide();
    rl->addWidget(m_error);
    m_warnings = ui::notice(QString(), QStringLiteral("warning"));
    m_warnings->hide();
    rl->addWidget(m_warnings);
    rl->addStretch();
    auto *copy = ui::button(QStringLiteral("Copy values"), QStringLiteral("link"));
    auto *gen = ui::button(QStringLiteral("Make it faster or slower"), QStringLiteral("link"));
    auto *preset = ui::button(QStringLiteral("Save as preset"));
    auto *apply = ui::button(applyflow::nowText(m_ctx), QStringLiteral("primary"));
    connect(&m_ctx, &AppContext::discoveryChanged, apply, [this, apply] { apply->setText(applyflow::nowText(m_ctx)); });
    top->addWidget(res, 2);
    root->addLayout(top);

    connect(copy, &QPushButton::clicked, this, [this] {
        if (m_result.ok)
            profileactions::copy(m_ctx, resultProfile(), QStringLiteral("R6 Studio multiplier calculation"));
    });
    connect(gen, &QPushButton::clicked, this, [this] {
        if (m_result.ok)
            Q_EMIT useInGenerator(resultProfile());
    });
    connect(preset, &QPushButton::clicked, this, [this] {
        if (m_result.ok)
            profileactions::saveAsPreset(m_ctx, this, resultProfile(), QStringLiteral("Multiplier %1").arg(SensitivityProfile::formatMultiplier(m_result.recommended)),
                                         QStringLiteral("multiplier"), QStringLiteral("Experiments"));
    });
    connect(apply, &QPushButton::clicked, this, [this] {
        if (!m_result.ok)
            return;
        if (m_result.dpi != m_dpi->value())
            m_ctx.notify(ToastType::Info, QStringLiteral("Remember your mouse DPI"), QStringLiteral("Set your mouse to %1 DPI in its software.").arg(m_result.dpi));
        applyflow::runNow(m_ctx, this, resultProfile().toIniValues(true), QStringLiteral("Multiplier calculator (%1)").arg(SensitivityProfile::formatMultiplier(m_result.recommended)));
    });

    root->addStretch();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(ui::scroll(content), 1);
    outer->addWidget(ui::actionBar(ui::label(QString()), {copy, gen, preset, apply}));

    connect(m_mode, &ui::SegmentedControl::currentChanged, this, [this](int i) {
        m_modeStack->setCurrentIndex(i);
        recalc();
    });
    for (auto *s : {m_h, m_v, m_mult, m_targetCm, m_desired, m_measured})
        connect(s, &QDoubleSpinBox::valueChanged, this, &MultiplierView::recalc);
    for (auto *s : {m_dpi, m_targetSlider, m_newDpi, m_measuredSlider})
        connect(s, &QSpinBox::valueChanged, this, &MultiplierView::recalc);
}

void MultiplierView::setProfile(const SensitivityProfile &p)
{
    m_base = p;
    const QSignalBlocker b1(m_dpi), b2(m_h), b3(m_v), b4(m_mult);
    m_dpi->setValue(p.dpi.value_or(m_ctx.mouseDpi().value_or(800)));
    m_h->setValue(p.horizontal.value_or(10));
    m_v->setValue(p.vertical.value_or(p.horizontal.value_or(10)));
    m_mult->setValue(p.multiplier.value_or(0.02));
    recalc();
}

void MultiplierView::recalc()
{
    MultiplierCalculator::Input in;
    in.dpi = m_dpi->value();
    in.horizontal = m_h->value();
    in.vertical = m_v->value();
    in.multiplier = m_mult->value();
    in.mode = static_cast<MultiplierCalculator::Mode>(m_mode->current());
    in.targetSlider = in.mode == MultiplierCalculator::Mode::MeasuredCorrection ? m_measuredSlider->value() : m_targetSlider->value();
    in.newDpi = m_newDpi->value();
    in.targetCm = m_targetCm->value();
    in.desiredCm = m_desired->value();
    in.measuredCm = m_measured->value();
    m_result = MultiplierCalculator::calculate(in);
    ui::setNotice(m_error, m_result.ok ? QString() : m_result.error, QStringLiteral("error"));
    if (!m_result.ok) {
        m_recommended->setText(QStringLiteral("-"));
        ui::setNotice(m_warnings, QString(), QStringLiteral("warning"));
        return;
    }
    m_recommended->setText(SensitivityProfile::formatMultiplier(m_result.recommended));
    m_current->setText(QStringLiteral("Now %1 (%2)").arg(SensitivityProfile::formatMultiplier(m_result.currentMultiplier),
                                                                  std::abs(m_result.recommended - m_result.currentMultiplier) < 1e-12
                                                                      ? QStringLiteral("no change")
                                                                      : ui::pct((m_result.recommended / m_result.currentMultiplier - 1) * 100)));
    m_resultSliders->setText(QStringLiteral("With %1 DPI and sliders %2 and %3")
                                 .arg(m_result.dpi)
                                 .arg(ui::num(m_result.horizontal, 0), ui::num(m_result.vertical, 0)));
    m_resultCm->setText(QStringLiteral("One full turn: %1 cm to %2 cm. Speed: %3.")
                            .arg(m_result.cmBefore, 0, 'f', 2)
                            .arg(m_result.cmAfter, 0, 'f', 2)
                            .arg(std::abs(m_result.speedChangePercent) < 0.05 ? QStringLiteral("unchanged") : ui::pct(m_result.speedChangePercent, 2)));
    ui::setNotice(m_warnings, m_result.warnings.join(QLatin1Char('\n')), QStringLiteral("warning"));
}

SensitivityProfile MultiplierView::resultProfile() const
{
    SensitivityProfile p = m_base;
    p.dpi = m_result.dpi;
    p.horizontal = m_result.horizontal;
    p.vertical = m_result.vertical;
    p.multiplier = m_result.recommended;
    return p;
}

} // namespace r6
