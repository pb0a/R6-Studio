#include "ui/dialogs/ScreenDialog.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/ini/IniDocument.h"
#include "core/sensitivity/SensitivityMath.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6 {

ScreenDialog::ScreenDialog(const ScreenSettings &now, const QString &applyText, QWidget *parent)
    : R6Dialog(parent, QStringLiteral("FOV and resolution")),
      m_now(now), m_screen(win::desktopResolution())
{
    resize(640, 400);

    auto *fovRow = new QHBoxLayout;
    fovRow->setSpacing(14);
    m_fovSlider = new QSlider(Qt::Horizontal);
    m_fovSlider->setRange(60, 90);
    m_fovSlider->setAccessibleName(QStringLiteral("Field of view"));
    m_fov = new QSpinBox;
    m_fov->setRange(60, 90);
    m_fov->setMinimumWidth(90);
    m_fov->setAccessibleName(QStringLiteral("Field of view"));
    m_fov->setValue(int(std::lround(now.fov.value_or(60))));
    m_fovSlider->setValue(m_fov->value());
    connect(m_fovSlider, &QSlider::valueChanged, m_fov, &QSpinBox::setValue);
    connect(m_fov, &QSpinBox::valueChanged, m_fovSlider, &QSlider::setValue);
    connect(m_fov, &QSpinBox::valueChanged, this, &ScreenDialog::refresh);
    fovRow->addWidget(m_fovSlider, 1);
    fovRow->addWidget(m_fov);
    auto *fov = new QWidget;
    fov->setLayout(fovRow);
    fovRow->setContentsMargins(0, 0, 0, 0);
    body()->addWidget(ui::field(QStringLiteral("Field of view"), fov));
    m_view = ui::label(QString(), QStringLiteral("muted"));
    body()->addWidget(m_view);
    body()->addSpacing(8);

    m_resolution = new QComboBox;
    m_resolution->setEditable(true);
    QList<QSize> sizes{{3840, 2160}, {3440, 1440}, {2560, 1440}, {2560, 1080}, {1920, 1200}, {1920, 1080}, {1728, 1080}, {1680, 1050}, {1620, 1080},
                       {1600, 900}, {1440, 1080}, {1280, 1024}, {1280, 960}, {1280, 720}, {1024, 768}};
    for (const QSize &extra : {m_screen, now.resolution})
        if (!extra.isEmpty() && !sizes.contains(extra))
            sizes << extra;
    std::stable_sort(sizes.begin(), sizes.end(), [](const QSize &a, const QSize &b) { return a.width() * a.height() > b.width() * b.height(); });
    for (const QSize &s : std::as_const(sizes))
        if (m_screen.isEmpty() || s == now.resolution || (s.width() <= m_screen.width() && s.height() <= m_screen.height()))
            m_resolution->addItem(ScreenSettings::sizeText(s) + (s == m_screen ? QStringLiteral(" (your screen)") : QString()));
    m_window = new QComboBox;
    for (int mode : {ScreenSettings::Fullscreen, ScreenSettings::Borderless, ScreenSettings::Window})
        m_window->addItem(ScreenSettings::windowModeName(mode), mode);
    m_aspect = new QComboBox;
    for (int a = ScreenSettings::AsScreen; a <= ScreenSettings::LastRatio; ++a)
        m_aspect->addItem(ScreenSettings::aspectName(a), a);

    m_resolution->setCurrentIndex(-1);
    if (now.resolution.isEmpty())
        m_resolution->lineEdit()->setPlaceholderText(QStringLiteral("Chosen by Siege"));
    else
        for (int i = 0; i < m_resolution->count(); ++i)
            if (ScreenSettings::sizeFrom(m_resolution->itemText(i)) == now.resolution)
                m_resolution->setCurrentIndex(i);
    m_window->setCurrentIndex(std::max(0, m_window->findData(now.windowMode.value_or(ScreenSettings::Fullscreen))));
    m_aspect->setCurrentIndex(std::max(0, m_aspect->findData(now.aspect.value_or(ScreenSettings::AsScreen))));

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->addWidget(ui::field(QStringLiteral("Resolution"), m_resolution, QStringLiteral("Pick one or type your own")), 0, 0);
    grid->addWidget(ui::field(QStringLiteral("Window"), m_window), 0, 1);
    grid->addWidget(ui::field(QStringLiteral("Aspect ratio"), m_aspect, QStringLiteral("Siege stretches this over your screen")), 0, 2);
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);
    body()->addLayout(grid);

    m_note = ui::notice(QString(), QStringLiteral("info"));
    m_note->hide();
    body()->addWidget(m_note);
    body()->addStretch();

    addCancel();
    auto *choose = addButton(QStringLiteral("Choose accounts"));
    connect(choose, &QPushButton::clicked, this, [this] { done(ChooseAccounts); });
    m_next = addButton(applyText, QStringLiteral("primary"));
    m_next->setDefault(true);
    connect(m_next, &QPushButton::clicked, this, &QDialog::accept);

    connect(m_resolution, &QComboBox::currentTextChanged, this, [this] {
        // A borderless window ignores the resolution, so picking one means fullscreen. It can be changed back.
        const QSize size = settings().resolution;
        if (!size.isEmpty() && size != m_screen && m_window->currentData().toInt() == ScreenSettings::Borderless) {
            const QSignalBlocker block(m_window);
            m_window->setCurrentIndex(m_window->findData(ScreenSettings::Fullscreen));
        }
        refresh();
    });
    connect(m_window, &QComboBox::currentIndexChanged, this, &ScreenDialog::refresh);
    connect(m_aspect, &QComboBox::currentIndexChanged, this, &ScreenDialog::refresh);
    refresh();
}

ScreenSettings ScreenDialog::settings() const
{
    ScreenSettings s;
    s.fov = m_fov->value();
    s.resolution = ScreenSettings::sizeFrom(m_resolution->currentText());
    s.windowMode = m_window->currentData().toInt();
    s.aspect = m_aspect->currentData().toInt();
    return s;
}

void ScreenDialog::refresh()
{
    const ScreenSettings s = settings();
    m_view->setText(QStringLiteral("%1\u00b0 wide, %2\u00b0 high")
                        .arg(std::min(150.0, sens::horizontalFov(*s.fov, s.pictureRatio(m_screen))), 0, 'f', 0)
                        .arg(*s.fov, 0, 'f', 0));
    const QString typed = m_resolution->currentText().trimmed();
    const bool wrong = s.resolution.isEmpty() && !typed.isEmpty();
    const bool smaller = !s.resolution.isEmpty() && s.resolution != m_screen;
    QString text;
    if (wrong)
        text = QStringLiteral("Write it like 1440 x 1080.");
    else if (smaller && s.windowMode == ScreenSettings::Borderless)
        text = QStringLiteral("Siege ignores the resolution in a borderless window. Pick fullscreen.");
    else if (m_now.windowMode == ScreenSettings::Borderless && s.windowMode == ScreenSettings::Fullscreen)
        text = QStringLiteral("Siege switches to fullscreen, the only mode that uses the resolution.");
    ui::setNotice(m_note, text, wrong || s.windowMode == ScreenSettings::Borderless ? QStringLiteral("warning") : QStringLiteral("info"));
    m_next->setEnabled(!wrong);
}

namespace screenflow {

void run(AppContext &ctx, QWidget *parent)
{
    const auto target = ctx.primaryTarget();
    QString error;
    const auto doc = target ? IniDocument::load(target->filePath, &error) : std::nullopt;
    if (!doc) {
        dialogs::message(parent, target ? QStringLiteral("Your settings can't be read") : QStringLiteral("No Siege settings found"),
                         target ? error : QStringLiteral("Start Siege once, or add your folder in Settings."), QStringLiteral("warning"));
        return;
    }
    ScreenDialog d(ScreenSettings::fromIni(*doc), applyflow::nowText(ctx), parent);
    const int answer = d.exec();
    const QString label = QStringLiteral("FOV and resolution");
    if (answer == QDialog::Accepted)
        applyflow::runNow(ctx, parent, d.settings().toIniValues(), label);
    else if (answer == ScreenDialog::ChooseAccounts)
        applyflow::run(ctx, parent, d.settings().toIniValues(), label, label, {}, true);
}

} // namespace screenflow

} // namespace r6
