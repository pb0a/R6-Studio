#include "ui/dialogs/PresetEditorDialog.h"

#include "app/AppContext.h"
#include "core/sensitivity/SensitivityMath.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>

namespace r6 {

namespace {

QDoubleSpinBox *sliderSpin(double max = 100, int decimals = 0)
{
    auto *s = new QDoubleSpinBox;
    s->setRange(0, max);
    s->setDecimals(decimals);
    s->setSpecialValueText(QStringLiteral("Unknown"));
    s->setAccelerated(true);
    return s;
}

std::optional<double> optOf(const QDoubleSpinBox *s)
{
    if (s->value() <= s->minimum())
        return std::nullopt;
    return s->value();
}

} // namespace

ProfileForm::ProfileForm(bool showAds, QWidget *parent) : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(12);
    m_dpi = new QSpinBox;
    m_dpi->setObjectName(QStringLiteral("dpiField"));
    m_dpi->setRange(0, 64000);
    m_dpi->setSingleStep(50);
    m_dpi->setSpecialValueText(QStringLiteral("Unknown"));
    m_h = sliderSpin(100, 0);
    m_v = sliderSpin(100, 0);
    m_mult = new QDoubleSpinBox;
    m_mult->setRange(0, 1);
    m_mult->setDecimals(6);
    m_mult->setSingleStep(0.0005);
    m_mult->setSpecialValueText(QStringLiteral("Unknown"));
    m_fov = new QSpinBox;
    m_fov->setRange(59, 90);
    m_fov->setSpecialValueText(QStringLiteral("Unknown"));
    m_aspect = new QComboBox;
    m_aspect->setEditable(true);
    m_aspect->addItems({QString(), QStringLiteral("5:4"), QStringLiteral("4:3"), QStringLiteral("3:2"), QStringLiteral("16:10"),
                        QStringLiteral("5:3"), QStringLiteral("16:9"), QStringLiteral("19:10"), QStringLiteral("21:9")});
    m_aspect->setItemText(0, QString());
    m_aspect->lineEdit()->setPlaceholderText(QStringLiteral("Unknown"));

    grid->addWidget(ui::field(QStringLiteral("Mouse DPI"), m_dpi, QStringLiteral("Set in your mouse software")), 0, 0);
    grid->addWidget(ui::field(QStringLiteral("Horizontal"), m_h), 0, 1);
    grid->addWidget(ui::field(QStringLiteral("Vertical"), m_v), 0, 2);
    grid->addWidget(ui::field(QStringLiteral("Multiplier"), m_mult, QStringLiteral("Normally 0.02")), 1, 0);
    grid->addWidget(ui::field(QStringLiteral("Field of view"), m_fov, QStringLiteral("60 to 90")), 1, 1);
    grid->addWidget(ui::field(QStringLiteral("Aspect ratio"), m_aspect), 1, 2);
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);
    root->addLayout(grid);

    m_metrics = ui::label(QString(), QStringLiteral("muted"));
    m_metrics->setWordWrap(true);
    root->addWidget(m_metrics);

    m_adsGlobal = new QSpinBox;
    m_adsGlobal->setRange(0, 200);
    m_adsGlobal->setSpecialValueText(QStringLiteral("Unknown"));
    m_adsMode = new QComboBox;
    m_adsMode->addItems({QStringLiteral("Unknown"), QStringLiteral("One for all"), QStringLiteral("One per scope")});
    m_adsMult = new QDoubleSpinBox;
    m_adsMult->setRange(0, 1);
    m_adsMult->setDecimals(6);
    m_adsMult->setSingleStep(0.0005);
    m_adsMult->setSpecialValueText(QStringLiteral("Unknown"));
    m_xfactor = new QDoubleSpinBox;
    m_xfactor->setRange(0, 1);
    m_xfactor->setDecimals(6);
    m_xfactor->setSingleStep(0.0005);
    m_xfactor->setSpecialValueText(QStringLiteral("Unknown"));
    for (int i = 0; i < kScopeCount; ++i)
        m_scopes[i] = sliderSpin(200, 1);

    if (showAds) {
        auto *toggle = ui::button(QStringLiteral("Scopes"), QStringLiteral("ghost"), QStringLiteral("chevron-right"));
        toggle->setCheckable(true);
        m_adsToggle = toggle;
        root->addWidget(toggle, 0, Qt::AlignLeft);
        m_adsBox = new QWidget;
        auto *ag = new QGridLayout(m_adsBox);
        ag->setContentsMargins(0, 0, 0, 0);
        ag->setHorizontalSpacing(12);
        ag->setVerticalSpacing(10);
        ag->addWidget(ui::field(QStringLiteral("Scope sliders"), m_adsMode), 0, 0);
        ag->addWidget(ui::field(QStringLiteral("Every scope"), m_adsGlobal, QStringLiteral("Normally 50")), 0, 1);
        ag->addWidget(ui::field(QStringLiteral("Aiming multiplier"), m_adsMult, QStringLiteral("Normally 0.02")), 0, 2);
        ag->addWidget(ui::field(QStringLiteral("XFactorAiming"), m_xfactor, QStringLiteral("Normally 0.02")), 0, 3);
        for (int i = 0; i < kScopeCount; ++i)
            ag->addWidget(ui::field(QStringLiteral("%1 scope").arg(QString::fromLatin1(scopes()[i].label)), m_scopes[i], QStringLiteral("Normally 50")),
                          1 + i / 5, i % 5);
        for (int c = 0; c < 5; ++c)
            ag->setColumnStretch(c, 1);
        root->addWidget(m_adsBox);
        m_adsBox->hide();
        connect(toggle, &QPushButton::toggled, this, [this, toggle](bool on) {
            m_adsBox->setVisible(on);
            ThemeManager::setIcon(toggle, on ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"), QStringLiteral("textSecondary"));
        });
    }

    auto emitChanged = [this] { refresh(); };
    for (auto *s : {m_h, m_v, m_mult, m_adsMult, m_xfactor})
        connect(s, &QDoubleSpinBox::valueChanged, this, emitChanged);
    for (auto *s : m_scopes)
        connect(s, &QDoubleSpinBox::valueChanged, this, emitChanged);
    for (auto *s : {m_dpi, m_fov, m_adsGlobal})
        connect(s, &QSpinBox::valueChanged, this, emitChanged);
    connect(m_dpi, &QSpinBox::valueChanged, this, &ProfileForm::dpiEdited);
    connect(m_aspect, &QComboBox::currentTextChanged, this, emitChanged);
    connect(m_adsMode, &QComboBox::currentIndexChanged, this, emitChanged);
    emitChanged();
}

void ProfileForm::setAdsExpanded(bool on)
{
    if (m_adsToggle)
        m_adsToggle->setChecked(on);
}

void ProfileForm::setDpi(int dpi)
{
    m_dpi->setValue(dpi);
}

void ProfileForm::focusDpi()
{
    m_dpi->setFocus(Qt::OtherFocusReason);
    m_dpi->selectAll();
}

void ProfileForm::refresh()
{
    const SensitivityProfile p = profile();
    if (p.dpi && p.horizontal) {
        const double m = p.multiplierOrDefault();
        QStringList withScopes;
        for (int i = 0; m_adsBox && i < kScopeCount; ++i)
            if (const auto cm = p.scopeCm(i))
                withScopes << QStringLiteral("%1 %2 cm").arg(QString::fromLatin1(scopes()[i].label)).arg(*cm, 0, 'f', 1);
        m_metrics->setText(QStringLiteral("One full turn: %1 cm%2")
                               .arg(sens::cmPer360(*p.dpi, *p.horizontal, m), 0, 'f', 1)
                               .arg(p.multiplier ? QString() : QStringLiteral(" with a multiplier of 0.02"))
                           + (withScopes.isEmpty() ? QString() : QStringLiteral(". Scopes: %1").arg(withScopes.join(QStringLiteral(", ")))));
    } else {
        m_metrics->setText(p.dpi ? QStringLiteral("Enter the horizontal slider to see the cm.") : QStringLiteral("Enter your mouse DPI to see the cm."));
    }
    Q_EMIT changed();
}

void ProfileForm::setProfile(const SensitivityProfile &p)
{
    m_extra = p;
    {
        const QSignalBlocker b1(m_dpi), b2(m_h), b3(m_v), b4(m_mult), b5(m_fov), b6(m_aspect), b7(m_adsGlobal), b8(m_adsMode), b9(m_adsMult),
            b10(m_xfactor);
        m_dpi->setValue(p.dpi.value_or(0));
        m_h->setValue(p.horizontal.value_or(0));
        m_v->setValue(p.vertical.value_or(0));
        m_mult->setValue(p.multiplier.value_or(0));
        m_fov->setValue(p.fov ? int(std::lround(*p.fov)) : 59);
        m_aspect->setCurrentText(p.aspectRatio);
        m_adsGlobal->setValue(p.adsGlobal ? int(std::lround(*p.adsGlobal)) : 0);
        m_adsMode->setCurrentIndex(!p.adsUseSpecific ? 0 : (*p.adsUseSpecific ? 2 : 1));
        m_adsMult->setValue(p.adsMultiplier.value_or(0));
        m_xfactor->setValue(p.xFactorAiming.value_or(0));
        for (int i = 0; i < kScopeCount; ++i) {
            const QSignalBlocker b(m_scopes[i]);
            m_scopes[i]->setValue(p.adsScopes[i].value_or(0));
        }
    }
    refresh();
}

SensitivityProfile ProfileForm::profile() const
{
    SensitivityProfile p;
    p.legacyAds = m_extra.legacyAds; // not edited here, preserved
    p.overall = m_extra.overall;
    if (m_dpi->value() > 0)
        p.dpi = m_dpi->value();
    p.horizontal = optOf(m_h);
    p.vertical = optOf(m_v);
    p.multiplier = optOf(m_mult);
    if (m_fov->value() > m_fov->minimum())
        p.fov = m_fov->value();
    p.aspectRatio = m_aspect->currentText().trimmed();
    if (m_adsGlobal->value() > 0)
        p.adsGlobal = m_adsGlobal->value();
    if (m_adsMode->currentIndex() > 0)
        p.adsUseSpecific = m_adsMode->currentIndex() == 2;
    p.adsMultiplier = optOf(m_adsMult);
    p.xFactorAiming = optOf(m_xfactor);
    for (int i = 0; i < kScopeCount; ++i)
        p.adsScopes[i] = optOf(m_scopes[i]);
    return p;
}

PresetEditorDialog::PresetEditorDialog(AppContext &ctx, const Preset &preset, Mode mode, QWidget *parent,
                                       const QStringList &ignored)
    : R6Dialog(parent,
               mode == Mode::Create ? QStringLiteral("New preset") : mode == Mode::Edit ? QStringLiteral("Edit preset") : QStringLiteral("Import preset")),
      m_ctx(ctx), m_preset(preset)
{
    resize(860, 780);
    auto *content = new QWidget;
    auto *l = new QVBoxLayout(content);
    l->setContentsMargins(0, 0, 8, 0);
    l->setSpacing(14);

    if (!ignored.isEmpty())
        l->addWidget(ui::notice(QStringLiteral("Not used: ") + ignored.mid(0, 8).join(QStringLiteral(", ")) + (ignored.size() > 8 ? QStringLiteral(" and %1 more").arg(ignored.size() - 8) : QString()),
                                QStringLiteral("warning")));

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(12);
    m_name = new QLineEdit(preset.name);
    m_category = new QComboBox;
    m_category->setEditable(true);
    QStringList cats = ctx.presets().categories();
    for (const QString &c : {QStringLiteral("Ranked"), QStringLiteral("Casual"), QStringLiteral("Experiments"), QStringLiteral("Pro"), QStringLiteral("From a file")})
        if (!cats.contains(c))
            cats << c;
    m_category->addItems(cats);
    m_category->setCurrentText(preset.category);
    m_description = new QPlainTextEdit(preset.description);
    m_description->setMaximumHeight(64);
    grid->addWidget(ui::field(QStringLiteral("Name"), m_name), 0, 0, 1, 2);
    grid->addWidget(ui::field(QStringLiteral("Kind"), m_category), 0, 2);
    grid->addWidget(ui::field(QStringLiteral("Notes"), m_description), 1, 0, 1, 3);
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);
    l->addLayout(grid);
    if (!preset.game.isEmpty()) {
        m_game = new QCheckBox(QStringLiteral("Keep the %1 other settings (graphics, sound, controls)").arg(preset.game.size()));
        m_game->setChecked(true);
        l->addWidget(m_game);
    }
    l->addWidget(ui::divider());
    l->addWidget(ui::label(QStringLiteral("Sensitivity"), QStringLiteral("h3")));
    m_form = new ProfileForm(true);
    m_form->setProfile(preset.settings);
    if (preset.settings.hasAnyAds())
        m_form->setAdsExpanded(true);
    l->addWidget(m_form);
    l->addStretch();
    body()->addWidget(ui::scroll(content), 1);

    addCancel();
    auto *save = addButton(QStringLiteral("Save"), QStringLiteral("primary"));
    save->setDefault(true);
    connect(save, &QPushButton::clicked, this, [this] {
        if (m_name->text().trimmed().isEmpty()) {
            ui::setProp(m_name, "invalid", true);
            m_name->setFocus();
            return;
        }
        accept();
    });
    connect(m_name, &QLineEdit::textChanged, this, [this] { ui::setProp(m_name, "invalid", false); });
}

Preset PresetEditorDialog::preset() const
{
    Preset p = m_preset;
    p.name = m_name->text().trimmed();
    p.category = m_category->currentText().trimmed();
    p.description = m_description->toPlainText().trimmed();
    p.settings = m_form->profile();
    if (m_game && !m_game->isChecked())
        p.game.clear();
    return p;
}

} // namespace r6
