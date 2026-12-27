#include "ui/appearance/AppearancePage.h"

#include "app/AppContext.h"
#include "core/appearance/StyleSheet.h"
#include "core/utilities/FileUtil.h"
#include "core/utilities/Paths.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/BackgroundWidget.h"
#include "ui/widgets/FlowLayout.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMenu>
#include <QtConcurrent/QtConcurrentRun>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QKeyEvent>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace r6 {

// ------------------------------------------------------------------ ThemePreview

ThemePreview::ThemePreview(const ThemeDef &theme, bool custom, QWidget *parent) : QFrame(parent), m_theme(theme), m_custom(custom)
{
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(186);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(QStringLiteral("%1 theme").arg(theme.name));
    setToolTip(custom ? QStringLiteral("Right-click to rename or delete it") : theme.description);
}

void ThemePreview::setSelected(bool on)
{
    if (m_selected == on)
        return;
    m_selected = on;
    update();
}

void ThemePreview::setModified(bool on)
{
    if (m_modified == on)
        return;
    m_modified = on;
    update();
}

void ThemePreview::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_custom)
        Q_EMIT menuRequested(m_theme.id, e->globalPos());
}

void ThemePreview::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        Q_EMIT chosen(m_theme.id);
}

void ThemePreview::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void ThemePreview::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

void ThemePreview::focusInEvent(QFocusEvent *e)
{
    QFrame::focusInEvent(e);
    update();
}

void ThemePreview::focusOutEvent(QFocusEvent *e)
{
    QFrame::focusOutEvent(e);
    update();
}

void ThemePreview::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        Q_EMIT chosen(m_theme.id);
    else
        QFrame::keyPressEvent(e);
}

void ThemePreview::paintEvent(QPaintEvent *)
{
    auto *tm = ThemeManager::instance();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto c = [&](ColorRole r) { return m_theme.color(r); };
    constexpr int textHeight = 48;
    const qreal corner = tm->corner(18);
    const auto rounded = [&](const QRectF &r, qreal roundest) { p.drawRoundedRect(r, tm->corner(roundest), tm->corner(roundest)); };

    // The app in small: the big number, a few rows, one button and the tabs.
    const QRectF win = QRectF(rect()).adjusted(3, 3, -3, -textHeight);
    QPainterPath clip;
    clip.addRoundedRect(win, corner, corner);
    p.save();
    p.setClipPath(clip);
    p.setPen(Qt::NoPen);
    p.fillRect(win, c(ColorRole::Background));
    const QRectF nav(win.left(), win.bottom() - 17, win.width(), 17);
    p.fillRect(nav, c(ColorRole::Navigation));
    p.fillRect(QRectF(nav.left(), nav.top(), nav.width(), 1), c(ColorRole::Border));
    for (int i = 0; i < 5; ++i) {
        const qreal x = nav.center().x() + (i - 2) * 26;
        p.setBrush(c(i == 0 ? ColorRole::NavActive : ColorRole::TextSecondary));
        if (i == 0)
            p.drawRect(QRectF(x - 9, nav.top(), 18, 2));
        p.drawEllipse(QPointF(x, nav.top() + 7), 2, 2);
        p.drawRect(QRectF(x - 6, nav.top() + 11.5, 12, 2));
    }
    const QRectF body(win.left() + 14, win.top() + 13, win.width() - 28, win.height() - nav.height() - 25);
    p.setBrush(c(ColorRole::Text));
    p.drawRoundedRect(QRectF(body.left(), body.top(), body.width() * 0.38, 5), 2, 2);
    // One big number on a panel, as on Home.
    const QRectF panel(body.left(), body.top() + 15, body.width() * 0.36, body.height() - 18);
    p.setBrush(c(ColorRole::Card));
    p.setPen(QPen(c(ColorRole::Border), 1));
    rounded(panel, 9);
    p.setPen(Qt::NoPen);
    p.setBrush(c(ColorRole::PrimaryAccent));
    p.drawRoundedRect(QRectF(panel.left() + 9, panel.top() + 11, panel.width() * 0.55, 13), 2, 2);
    p.setBrush(c(ColorRole::TextSecondary));
    p.drawRoundedRect(QRectF(panel.left() + 9, panel.top() + 31, panel.width() * 0.4, 3), 1.5, 1.5);
    const qreal left = panel.right() + 14, right = body.right();
    for (int i = 0; i < 3; ++i) {
        const qreal y = panel.top() + 2 + i * 13;
        p.setPen(Qt::NoPen);
        p.setBrush(c(ColorRole::TextSecondary));
        p.drawRoundedRect(QRectF(left, y, (right - left) * (i == 1 ? 0.4 : 0.55), 3), 1.5, 1.5);
        p.setBrush(c(ColorRole::Text));
        p.drawRoundedRect(QRectF(right - 12, y, 12, 3), 1.5, 1.5);
        p.setPen(QPen(c(ColorRole::Border), 1));
        p.drawLine(QPointF(left, y + 8), QPointF(right, y + 8));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(c(ColorRole::PrimaryAccent));
    rounded(QRectF(right - 38, body.bottom() - 11, 38, 11), 5.5);
    p.restore();

    const QColor line = m_selected || hasFocus() ? tm->color(ColorRole::PrimaryAccent) : tm->color(m_hover ? ColorRole::TextSecondary : ColorRole::Border);
    p.setPen(QPen(line, m_selected ? 2.5 : hasFocus() ? 2.0 : 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(win, corner, corner);

    // Name and description
    QFont f = font();
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    const QRectF nameRect(win.left(), win.bottom() + 6, win.width(), 20);
    qreal textLeft = nameRect.left();
    if (m_selected) {
        p.drawPixmap(QPointF(nameRect.left(), nameRect.center().y() - 7), icons::pixmap(QStringLiteral("check"), tm->color(ColorRole::PrimaryAccent), 14));
        textLeft += 20;
    }
    p.setPen(tm->color(ColorRole::Text));
    p.drawText(QRectF(textLeft, nameRect.top(), nameRect.right() - textLeft, nameRect.height()), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(m_theme.name, Qt::ElideRight, int(nameRect.right() - textLeft)));
    QFont f2 = font();
    f2.setPointSizeF(std::max(8.0, f2.pointSizeF() - 1.5));
    p.setFont(f2);
    p.setPen(tm->color(ColorRole::TextSecondary));
    p.drawText(QRectF(win.left(), nameRect.bottom() - 1, win.width(), 18), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f2).elidedText(m_custom ? (m_modified ? QStringLiteral("Yours, not saved yet") : QStringLiteral("Yours")) : m_theme.description,
                                           Qt::ElideRight, int(win.width())));
}

// ------------------------------------------------------------------ AppearancePage

namespace {

QSlider *slider(int min, int max)
{
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(min, max);
    s->setCursor(Qt::PointingHandCursor);
    return s;
}

QWidget *sliderRow(const QString &caption, QSlider *s, QLabel *&value, const QString &tip)
{
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(4);
    auto *top = new QHBoxLayout;
    auto *cap = ui::label(caption);
    cap->setToolTip(tip);
    top->addWidget(cap);
    top->addStretch();
    value = ui::label(QString(), QStringLiteral("muted"));
    top->addWidget(value);
    l->addLayout(top);
    l->addWidget(s);
    s->setToolTip(tip);
    s->setAccessibleName(caption);
    return w;
}

} // namespace

AppearancePage::AppearancePage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx), m_bgDebounce(new QTimer(this))
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 0);
    head->setSpacing(14);
    auto *header = new ui::PageHeader(QStringLiteral("Appearance"), QString());
    auto *resetLook = ui::button(QStringLiteral("Reset appearance"));
    header->actions()->addWidget(resetLook);
    connect(resetLook, &QPushButton::clicked, this, &AppearancePage::resetLook);
    head->addWidget(header);
    auto *tabs = ui::SegmentedControl::tabs({QStringLiteral("Themes"), QStringLiteral("Colours"), QStringLiteral("Background")});
    head->addWidget(tabs);
    outer->addLayout(head);
    auto *stack = new QStackedWidget;
    outer->addWidget(stack, 1);
    connect(tabs, &ui::SegmentedControl::currentChanged, stack, &QStackedWidget::setCurrentIndex);
    QVBoxLayout *root = nullptr;

    // ---- Unsaved colours
    m_themeState = ui::label(QString());
    m_resetTheme = ui::button(QStringLiteral("Undo my colours"), QStringLiteral("link"));
    m_updateTheme = ui::button(QStringLiteral("Save changes"));
    m_saveTheme = ui::button(QStringLiteral("Save as a new theme"), QStringLiteral("primary"));
    m_saveBar = ui::actionBar(m_themeState, {m_resetTheme, m_updateTheme, m_saveTheme});
    outer->addWidget(m_saveBar);
    connect(m_saveTheme, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = dialogs::askText(this, QStringLiteral("Save as a new theme"), QStringLiteral("Name"),
                                              QStringLiteral("My %1").arg(themeById(m_ctx.settings().appearance.themeId).name), &ok);
        if (!ok)
            return;
        m_ctx.theme().saveCustomTheme(name);
        m_ctx.notify(ToastType::Success, QStringLiteral("Theme saved"), name);
    });
    connect(m_updateTheme, &QPushButton::clicked, this, [this] {
        const QString id = m_ctx.settings().appearance.customThemeId;
        if (m_ctx.theme().updateCustomTheme(id))
            m_ctx.notify(ToastType::Success, QStringLiteral("Theme saved"), m_ctx.settings().appearance.findCustom(id)->name);
    });
    connect(m_resetTheme, &QPushButton::clicked, this, [this] {
        if (!m_ctx.theme().hasUnsavedChanges())
            return;
        if (dialogs::confirm(this, QStringLiteral("Undo your colours?"), QString(), QStringLiteral("Undo them")))
            m_ctx.theme().resetTheme();
    });

    // ---- Themes
    stack->addWidget(ui::page(root, 1400));
    auto *shape = new QHBoxLayout;
    shape->setSpacing(56);
    m_roundness = slider(1, 100);
    m_roundness->setMinimumWidth(340);
    auto *corners = sliderRow(QStringLiteral("Corners"), m_roundness, m_roundnessVal, QString());
    auto *ends = new QHBoxLayout;
    ends->addWidget(ui::label(QStringLiteral("Square"), QStringLiteral("caption")));
    ends->addStretch();
    ends->addWidget(ui::label(QStringLiteral("Round"), QStringLiteral("caption")));
    static_cast<QVBoxLayout *>(corners->layout())->addLayout(ends);
    shape->addWidget(corners, 1);
    shape->addWidget(ui::toggleRow(m_animations, QStringLiteral("Animations")), 1, Qt::AlignTop);
    root->addLayout(shape);
    QVBoxLayout *mine = nullptr;
    m_customSection = ui::section(QStringLiteral("Your themes"), QString(), mine);
    m_customHost = new QWidget;
    m_customGrid = new GridFlowLayout(210, 18, m_customHost);
    mine->addWidget(m_customHost);
    root->addWidget(m_customSection);
    QVBoxLayout *tb = nullptr;
    root->addWidget(ui::section(QStringLiteral("Built in"), QString(), tb));
    auto *themeHost = new QWidget;
    auto *grid = new GridFlowLayout(210, 18, themeHost);
    for (const ThemeDef &t : builtinThemes()) {
        auto *pv = new ThemePreview(t);
        connect(pv, &ThemePreview::chosen, this, [this](const QString &id) {
            const auto &a = m_ctx.settings().appearance;
            if (id == a.themeId && a.overrides.isEmpty() && a.customThemeId.isEmpty())
                return;
            if (m_ctx.theme().hasUnsavedChanges()
                && !dialogs::confirm(this, QStringLiteral("Switch theme?"),
                                     QStringLiteral("Your unsaved colours are lost."),
                                     QStringLiteral("Switch theme")))
                return;
            m_ctx.theme().setTheme(id, true);
        });
        m_previews << pv;
        grid->addWidget(pv);
    }
    tb->addWidget(themeHost);

    root->addStretch();

    // ---- Accent colour
    stack->addWidget(ui::page(root, 900));
    QVBoxLayout *ab = nullptr;
    root->addWidget(ui::section(QStringLiteral("Highlight colour"), QString(), ab));
    m_accentGrid = new ui::SwatchGrid(ui::SwatchGrid::accentSwatches(true), 26, 22);
    connect(m_accentGrid, &ui::SwatchGrid::picked, this, [this](const QColor &c) { m_ctx.theme().applyAccent(c); });
    auto *accentScroll = new QHBoxLayout;
    accentScroll->addWidget(m_accentGrid);
    accentScroll->addStretch();
    ab->addLayout(accentScroll);

    // ---- Colours
    QVBoxLayout *cb = nullptr;
    root->addWidget(ui::section(QStringLiteral("Every colour"), QString(), cb));
    auto *cg = new QGridLayout;
    cg->setHorizontalSpacing(56);
    cg->setVerticalSpacing(10);
    int i = 0;
    for (ColorRole r : allRoles()) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *name = ui::label(roleLabel(r));
        name->setToolTip(roleDescription(r));
        name->setMinimumWidth(150);
        auto *sw = new ui::ColorSwatchButton;
        sw->setDialogTitle(roleLabel(r));
        auto *reset = ui::iconButton(QStringLiteral("reset"), QStringLiteral("Undo"));
        connect(sw, &ui::ColorSwatchButton::colorPicked, this, [this, r](const QColor &c) { m_ctx.theme().setOverride(r, c); });
        connect(reset, &QPushButton::clicked, this, [this, r] { m_ctx.theme().clearOverride(r); });
        row->addWidget(name, 1);
        row->addWidget(sw);
        QSizePolicy keep = reset->sizePolicy();
        keep.setRetainSizeWhenHidden(true); // the colours stay in one line whether or not the arrow shows
        reset->setSizePolicy(keep);
        row->addWidget(reset);
        m_swatches.insert(r, sw);
        m_resets.insert(r, reset);
        cg->addLayout(row, i / 2, i % 2);
        ++i;
    }
    cb->addLayout(cg);
    auto *resetAll = ui::button(QStringLiteral("Put every colour back"), QStringLiteral("link"));
    connect(resetAll, &QPushButton::clicked, this, [this] {
        if (m_ctx.settings().appearance.overrides.isEmpty())
            return;
        const auto &a = m_ctx.settings().appearance;
        if (dialogs::confirm(this, QStringLiteral("Put every colour back?"),
                             QStringLiteral("You changed %1.").arg(ui::count(a.overrides.size(), QStringLiteral("colour"))),
                             QStringLiteral("Put them back")))
            m_ctx.theme().clearAllOverrides();
    });
    cb->addWidget(resetAll, 0, Qt::AlignLeft);
    root->addStretch();

    // ---- Background
    QVBoxLayout *bb = nullptr;
    stack->addWidget(ui::page(root, 1000));
    root->addWidget(ui::section(QStringLiteral("Background picture"), QString(), bb));
    auto *bgRow = new QHBoxLayout;
    bgRow->setSpacing(18);
    auto *left = new QVBoxLayout;
    left->setSpacing(10);
    m_drop = new ui::DropZone(QStringLiteral("Drop a picture here"), QStringLiteral("PNG, JPG or WEBP"),
                              {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp")});
    auto *pick = ui::button(QStringLiteral("Choose a picture"));
    connect(pick, &QPushButton::clicked, m_drop, &ui::DropZone::browse);
    m_bgRemove = ui::button(QStringLiteral("Remove"), QStringLiteral("link"));
    m_drop->makeStrip({pick, m_bgRemove}, QStringLiteral("image"));
    bb->addWidget(m_drop);
    m_drop->setFileFilter(QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));
    connect(m_drop, &ui::DropZone::fileDropped, this, &AppearancePage::importBackground);
    connect(m_drop, &ui::DropZone::rejected, this, [this](const QString &why) { m_ctx.notify(ToastType::Warning, QStringLiteral("That is not a picture it can use"), why); });
    connect(m_bgRemove, &QPushButton::clicked, this, [this] {
        BackgroundSettings bg = m_ctx.settings().appearance.background;
        const QString old = bg.path;
        bg.path.clear();
        bg.originalName.clear();
        m_ctx.theme().setBackground(bg);
        if (fileutil::isWithin(old, Paths::backgroundsDir()))
            QFile::remove(old); // our own copy; the original image is untouched
        syncFromSettings();
        m_ctx.notify(ToastType::Success, QStringLiteral("Background removed"));
    });
    m_bgPreview = new QLabel;
    m_bgPreview->setFixedSize(384, 216);
    m_bgPreview->setAlignment(Qt::AlignCenter);
    left->addWidget(m_bgPreview, 0, Qt::AlignLeft);
    left->addStretch();
    bgRow->addLayout(left, 1);

    auto *controls = new QGridLayout;
    controls->setHorizontalSpacing(18);
    controls->setVerticalSpacing(14);
    m_opacity = slider(5, 100);
    m_blur = slider(0, 40);
    m_dim = slider(0, 90);
    m_cardOpacity = slider(40, 100);
    m_mode = new QComboBox;
    m_mode->addItem(QStringLiteral("Fill the window"), QStringLiteral("cover"));
    m_mode->addItem(QStringLiteral("Show the whole picture"), QStringLiteral("contain"));
    m_mode->addItem(QStringLiteral("Stretch"), QStringLiteral("stretch"));
    m_position = new QComboBox;
    const QList<QPair<QString, QString>> positions = {{QStringLiteral("Center"), QStringLiteral("center")},    {QStringLiteral("Top"), QStringLiteral("top")},
                                                      {QStringLiteral("Bottom"), QStringLiteral("bottom")},    {QStringLiteral("Left"), QStringLiteral("left")},
                                                      {QStringLiteral("Right"), QStringLiteral("right")},      {QStringLiteral("Top left"), QStringLiteral("top-left")},
                                                      {QStringLiteral("Top right"), QStringLiteral("top-right")}, {QStringLiteral("Bottom left"), QStringLiteral("bottom-left")},
                                                      {QStringLiteral("Bottom right"), QStringLiteral("bottom-right")}};
    for (const auto &pp : positions)
        m_position->addItem(pp.first, pp.second);
    controls->addWidget(sliderRow(QStringLiteral("Strength"), m_opacity, m_opacityVal, QStringLiteral("How strongly the picture shows")), 0, 0);
    controls->addWidget(sliderRow(QStringLiteral("Blur"), m_blur, m_blurVal, QString()), 0, 1);
    controls->addWidget(sliderRow(QStringLiteral("Dimming"), m_dim, m_dimVal, QStringLiteral("Makes text easier to read")), 1, 0);
    controls->addWidget(sliderRow(QStringLiteral("Panels"), m_cardOpacity, m_cardVal, QStringLiteral("How solid the panels are")), 1, 1);
    controls->addWidget(ui::field(QStringLiteral("Size"), m_mode), 2, 0);
    controls->addWidget(ui::field(QStringLiteral("Position"), m_position), 2, 1);
    controls->setColumnStretch(0, 1);
    controls->setColumnStretch(1, 1);
    auto *controlsHost = new QWidget;
    controlsHost->setLayout(controls);
    bgRow->addWidget(controlsHost, 1);
    bb->addLayout(bgRow);

    root->addStretch();

    m_bgDebounce->setSingleShot(true);
    m_bgDebounce->setInterval(90);
    connect(m_bgDebounce, &QTimer::timeout, this, &AppearancePage::pushBackground);
    for (QSlider *s : {m_opacity, m_blur, m_dim})
        connect(s, &QSlider::valueChanged, this, [this] {
            if (m_syncing)
                return;
            m_opacityVal->setText(QStringLiteral("%1%").arg(m_opacity->value()));
            m_blurVal->setText(QStringLiteral("%1 px").arg(m_blur->value()));
            m_dimVal->setText(QStringLiteral("%1%").arg(m_dim->value()));
            updateBackgroundPreview();
            m_bgDebounce->start();
        });
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_syncing) {
            updateBackgroundPreview();
            pushBackground();
        }
    });
    connect(m_position, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_syncing) {
            updateBackgroundPreview();
            pushBackground();
        }
    });
    connect(m_cardOpacity, &QSlider::valueChanged, this, [this](int v) {
        if (m_syncing)
            return;
        m_cardVal->setText(QStringLiteral("%1%").arg(v));
        m_ctx.theme().setCardOpacity(v / 100.0);
    });
    connect(m_roundness, &QSlider::valueChanged, this, [this](int v) {
        m_roundnessVal->setText(QString::number(v));
        if (!m_syncing)
            m_ctx.theme().setRoundness(v); // debounced inside ThemeManager
    });
    connect(m_animations, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_syncing)
            m_ctx.theme().setAnimations(on);
    });
    connect(&m_ctx.theme(), &ThemeManager::changed, this, &AppearancePage::syncFromSettings);
    connect(&m_ctx.theme(), &ThemeManager::customThemesChanged, this, [this] {
        rebuildCustomThemes();
        syncFromSettings();
    });
    rebuildCustomThemes();
    syncFromSettings();
}

void AppearancePage::resetLook()
{
    if (!dialogs::confirm(this, QStringLiteral("Reset appearance?"), QStringLiteral("Theme, colours, corners and background go back to normal. Your saved themes stay."),
                          QStringLiteral("Reset")))
        return;
    const QString picture = m_ctx.settings().appearance.background.path;
    m_ctx.theme().resetAppearance();
    if (!picture.isEmpty() && fileutil::isWithin(picture, Paths::backgroundsDir()))
        QFile::remove(picture); // our own copy; the original image is untouched
    m_ctx.notify(ToastType::Success, QStringLiteral("Appearance reset"));
}

void AppearancePage::rebuildCustomThemes()
{
    m_customGrid->clear();
    m_customPreviews.clear();
    const auto &customs = m_ctx.settings().appearance.customThemes;
    for (const CustomTheme &t : customs) {
        ThemeDef def;
        def.id = QStringLiteral("custom:") + t.id;
        def.name = t.name;
        def.colors = Palette::from(t.base, t.overrides).colors;
        auto *pv = new ThemePreview(def, true);
        const QString id = t.id;
        connect(pv, &ThemePreview::chosen, this, [this, id] {
            if (m_ctx.settings().appearance.customThemeId == id && !m_ctx.theme().hasUnsavedChanges())
                return;
            if (m_ctx.theme().hasUnsavedChanges()
                && !dialogs::confirm(this, QStringLiteral("Switch theme?"), QStringLiteral("Your unsaved colours are lost."),
                                     QStringLiteral("Switch theme")))
                return;
            m_ctx.theme().applyCustomTheme(id);
        });
        connect(pv, &ThemePreview::menuRequested, this, &AppearancePage::showCustomMenu);
        m_customPreviews << pv;
        m_customGrid->addWidget(pv);
    }
    m_customSection->setVisible(!customs.isEmpty());
}

void AppearancePage::showCustomMenu(const QString &previewId, const QPoint &pos)
{
    const QString id = previewId.mid(QStringLiteral("custom:").size());
    const CustomTheme *t = m_ctx.settings().appearance.findCustom(id);
    if (!t)
        return;
    const QString name = t->name;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Use it"), this, [this, id] { m_ctx.theme().applyCustomTheme(id); });
    menu.addAction(QStringLiteral("Rename..."), this, [this, id, name] {
        bool ok = false;
        const QString n = dialogs::askText(this, QStringLiteral("Rename theme"), QStringLiteral("Theme name"), name, &ok);
        if (ok)
            m_ctx.theme().renameCustomTheme(id, n);
    });
    menu.addAction(QStringLiteral("Duplicate"), this, [this, id] { m_ctx.theme().duplicateCustomTheme(id); });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Delete..."), this, [this, id, name] {
        if (dialogs::confirm(this, QStringLiteral("Delete \"%1\"?").arg(name),
                             QStringLiteral("It can't be brought back."), QStringLiteral("Delete theme"), true))
            m_ctx.theme().deleteCustomTheme(id);
    });
    menu.exec(pos);
}

void AppearancePage::syncFromSettings()
{
    m_syncing = true;
    const auto &a = m_ctx.settings().appearance;
    const bool unsaved = m_ctx.theme().hasUnsavedChanges();
    for (ThemePreview *p : m_previews)
        p->setSelected(a.customThemeId.isEmpty() && p->themeId() == a.themeId);
    for (ThemePreview *p : m_customPreviews) {
        const bool active = p->themeId() == QStringLiteral("custom:") + a.customThemeId;
        p->setSelected(active);
        p->setModified(active && unsaved);
    }
    const CustomTheme *active = a.findCustom(a.customThemeId);
    const QString state = active ? QStringLiteral("\"%1\" has unsaved changes").arg(active->name)
                                 : QStringLiteral("%1 with %2 changed").arg(themeById(a.themeId).name, ui::count(a.overrides.size(), QStringLiteral("colour")));
    m_themeState->setText(state);
    m_updateTheme->setVisible(active && unsaved);
    m_saveBar->setVisible(unsaved);
    m_accentGrid->setCurrent(m_ctx.theme().color(ColorRole::PrimaryAccent));
    for (ColorRole r : allRoles()) {
        m_swatches[r]->setColor(m_ctx.theme().color(r));
        m_resets[r]->setVisible(a.overrides.contains(roleKey(r)));
    }
    const auto &bg = a.background;
    m_opacity->setValue(int(bg.opacity * 100));
    m_blur->setValue(bg.blur);
    m_dim->setValue(int(bg.dim * 100));
    m_cardOpacity->setValue(int(a.cardOpacity * 100));
    m_mode->setCurrentIndex(std::max(0, m_mode->findData(bg.mode)));
    m_position->setCurrentIndex(std::max(0, m_position->findData(bg.position)));
    m_roundness->setValue(a.roundness);
    m_animations->setChecked(a.animations);
    m_opacityVal->setText(QStringLiteral("%1%").arg(m_opacity->value()));
    m_blurVal->setText(QStringLiteral("%1 px").arg(m_blur->value()));
    m_dimVal->setText(QStringLiteral("%1%").arg(m_dim->value()));
    m_cardVal->setText(QStringLiteral("%1%").arg(m_cardOpacity->value()));
    m_roundnessVal->setText(QString::number(m_roundness->value()));
    const bool has = bg.enabled();
    m_drop->setTexts(has ? (bg.originalName.isEmpty() ? QFileInfo(bg.path).fileName() : bg.originalName) : QStringLiteral("Drop a picture here"),
                     has ? QStringLiteral("Drop another one to swap it") : QStringLiteral("PNG, JPG or WEBP"));
    m_bgRemove->setVisible(has);
    for (QWidget *w : {static_cast<QWidget *>(m_opacity), static_cast<QWidget *>(m_blur), static_cast<QWidget *>(m_dim),
                       static_cast<QWidget *>(m_cardOpacity), static_cast<QWidget *>(m_mode), static_cast<QWidget *>(m_position)})
        w->setEnabled(has);
    m_syncing = false;
    updateBackgroundPreview();
}

void AppearancePage::updateBackgroundPreview()
{
    const auto &bg = m_ctx.settings().appearance.background;
    const QSize size = m_bgPreview->size();
    const qreal dpr = devicePixelRatioF();
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(QPointF(0, 0), QSizeF(size)).adjusted(0.5, 0.5, -0.5, -0.5), m_ctx.theme().corner(24), m_ctx.theme().corner(24));
    p.setClipPath(clip);
    p.fillRect(QRect(QPoint(0, 0), size), m_ctx.theme().color(ColorRole::Background));
    if (bg.enabled()) {
        if (m_previewSourcePath != bg.path && m_previewLoadingPath != bg.path) {
            // Decode a small copy off the UI thread; the preview fills in when it is ready.
            m_previewLoadingPath = bg.path;
            const QString path = bg.path;
            auto *watcher = new QFutureWatcher<QImage>(this);
            connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, path] {
                const QImage img = watcher->result();
                watcher->deleteLater();
                if (m_previewLoadingPath != path)
                    return;
                m_previewSource = img;
                m_previewSourcePath = path;
                m_previewLoadingPath.clear();
                m_previewComposedKey.clear();
                updateBackgroundPreview();
            });
            watcher->setFuture(QtConcurrent::run([path] { return BackgroundWidget::loadScaled(path, QSize(1280, 720)); }));
        }
        if (m_previewSourcePath == bg.path && !m_previewSource.isNull()) {
            // Scale the blur so the preview looks like the full window (preview ~ 1/4 of a 1500 px window).
            const int previewBlur = int(m_blur->value() * size.width() / 1500.0 * dpr);
            const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(bg.path, m_mode->currentData().toString(), m_position->currentData().toString())
                                    .arg(previewBlur).arg(size.width());
            if (key != m_previewComposedKey) {
                m_previewComposed = BackgroundWidget::compose(m_previewSource, size * dpr, m_mode->currentData().toString(),
                                                              m_position->currentData().toString(), previewBlur);
                m_previewComposedKey = key;
            }
            p.setOpacity(m_opacity->value() / 100.0);
            p.drawImage(QRect(QPoint(0, 0), size), m_previewComposed);
            p.setOpacity(1.0);
        }
        p.fillRect(QRect(QPoint(0, 0), size), color::withAlpha(m_ctx.theme().color(ColorRole::Background), m_dim->value() / 100.0));
    }
    // The app in small, to judge how easy it is to read.
    auto &tm = m_ctx.theme();
    constexpr int nav = 26;
    p.setPen(Qt::NoPen);
    p.fillRect(QRect(0, size.height() - nav, size.width(), nav), tm.color(ColorRole::Navigation));
    p.fillRect(QRect(0, size.height() - nav, size.width(), 1), tm.color(ColorRole::Border));
    for (int i = 0; i < 5; ++i) {
        const qreal x = size.width() / 2.0 + (i - 2) * 42;
        p.setBrush(tm.color(i == 0 ? ColorRole::NavActive : ColorRole::TextSecondary));
        if (i == 0)
            p.drawRect(QRectF(x - 14, size.height() - nav, 28, 2));
        p.drawEllipse(QPointF(x, size.height() - nav + 10), 3, 3);
        p.drawRect(QRectF(x - 9, size.height() - nav + 17, 18, 3));
    }
    QFont f = font();
    f.setWeight(QFont::Bold);
    f.setPointSizeF(14);
    p.setFont(f);
    p.setPen(tm.color(ColorRole::Text));
    p.drawText(QPointF(20, 34), QStringLiteral("One full turn"));
    f.setWeight(QFont::Normal);
    f.setPointSizeF(10);
    p.setFont(f);
    p.setPen(tm.color(ColorRole::TextSecondary));
    p.drawText(QPointF(20, 54), QStringLiteral("Small text looks like this"));
    p.setPen(Qt::NoPen);
    p.setBrush(color::withAlpha(tm.color(ColorRole::Button), bg.enabled() ? m_cardOpacity->value() / 100.0 : 1.0));
    p.drawRoundedRect(QRectF(20, 70, size.width() - 40, size.height() - nav - 88), tm.corner(18), tm.corner(18));
    p.setPen(tm.color(ColorRole::Text));
    p.drawText(QPointF(36, 96), QStringLiteral("A panel"));
    p.setClipping(false);
    p.setPen(QPen(m_ctx.theme().color(ColorRole::Border), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(clip);
    p.end();
    m_bgPreview->setPixmap(pm);
}

void AppearancePage::pushBackground()
{
    if (m_syncing)
        return;
    BackgroundSettings bg = m_ctx.settings().appearance.background;
    bg.opacity = m_opacity->value() / 100.0;
    bg.blur = m_blur->value();
    bg.dim = m_dim->value() / 100.0;
    bg.mode = m_mode->currentData().toString();
    bg.position = m_position->currentData().toString();
    m_ctx.theme().setBackground(bg);
}

void AppearancePage::importBackground(const QString &path)
{
    QImageReader reader(path);
    if (!reader.canRead()) {
        dialogs::message(this, QStringLiteral("That picture can't be opened"),
                         QStringLiteral("Use a PNG, JPG or WEBP. (%1)").arg(reader.errorString()),
                         QStringLiteral("error"));
        return;
    }
    const QSize size = reader.size();
    if (QFileInfo(path).size() > 60LL * 1024 * 1024) {
        dialogs::message(this, QStringLiteral("That picture is too large"), QStringLiteral("Choose one smaller than 60 MB."), QStringLiteral("warning"));
        return;
    }
    const QString ext = QFileInfo(path).suffix().toLower();
    const QString dest = Paths::backgroundsDir() + QStringLiteral("/background_%1.%2").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")), ext);
    if (!QFile::copy(path, dest)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not copy the picture"), QDir::toNativeSeparators(dest));
        return;
    }
    QImageReader verify(dest); // header check only; the full decode happens off the UI thread
    if (!verify.canRead() || !verify.size().isValid()) {
        QFile::remove(dest);
        m_ctx.notify(ToastType::Error, QStringLiteral("That picture is damaged"), verify.errorString());
        return;
    }
    BackgroundSettings bg = m_ctx.settings().appearance.background;
    const QString old = bg.path;
    bg.path = dest;
    bg.originalName = QFileInfo(path).fileName();
    m_ctx.theme().setBackground(bg);
    if (!old.isEmpty() && fileutil::isWithin(old, Paths::backgroundsDir()) && !fileutil::samePath(old, dest))
        QFile::remove(old);
    syncFromSettings();
    m_ctx.recordImport(path, QStringLiteral("Background"));
    m_ctx.notify(ToastType::Success, QStringLiteral("Background changed"),
                 QStringLiteral("%1, %2 by %3").arg(QFileInfo(path).fileName()).arg(size.width()).arg(size.height()));
}

} // namespace r6
