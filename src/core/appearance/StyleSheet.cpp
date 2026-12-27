#include "core/appearance/StyleSheet.h"

#include <QHash>
#include <QList>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace color {

QString css(const QColor &c)
{
    if (c.alpha() == 255)
        return c.name(QColor::HexRgb);
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QColor mix(const QColor &a, const QColor &b, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(float(a.redF() * (1 - t) + b.redF() * t), float(a.greenF() * (1 - t) + b.greenF() * t),
                            float(a.blueF() * (1 - t) + b.blueF() * t), float(a.alphaF() * (1 - t) + b.alphaF() * t));
}

QColor withAlpha(QColor c, double alpha)
{
    c.setAlphaF(float(std::clamp(alpha, 0.0, 1.0)));
    return c;
}

QColor lighter(const QColor &c, double amount) { return mix(c, QColor(Qt::white), amount); }

} // namespace color

namespace {
double relativeLuminance(const QColor &c)
{
    auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}
/// WCAG contrast ratio, 1 (same) to 21.
double contrast(const QColor &a, const QColor &b)
{
    const double x = relativeLuminance(a), y = relativeLuminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}
} // namespace

QString chevronSvg(bool up, const QColor &c)
{
    return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%1' stroke-width='2.6' "
                          "stroke-linecap='round' stroke-linejoin='round'><path d='%2'/></svg>")
        .arg(c.name(), up ? QStringLiteral("M6 15l6-6 6 6") : QStringLiteral("M6 9l6 6 6-6"));
}

QString checkSvg(const QColor &c)
{
    return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%1' stroke-width='3.2' "
                          "stroke-linecap='round' stroke-linejoin='round'><path d='M5 12.5l4.5 4.5L19 7.5'/></svg>")
        .arg(c.name());
}

QString buildStyleSheet(const Palette &p, const StyleOptions &o)
{
    using namespace color;
    const QColor primary = p[ColorRole::PrimaryAccent];
    const QColor bg = p[ColorRole::Background];
    const QColor bg2 = p[ColorRole::BackgroundSecondary];
    const QColor card = p[ColorRole::Card];
    const QColor text = p[ColorRole::Text];
    const QColor text2 = p[ColorRole::TextSecondary];
    const QColor border = p[ColorRole::Border];
    const QColor button = p[ColorRole::Button];
    const QColor buttonHover = p[ColorRole::ButtonHover];
    const QColor slider = p[ColorRole::Slider];
    const QColor toggle = p[ColorRole::Toggle];
    const QColor input = p[ColorRole::Input];
    const QColor success = p[ColorRole::Success];
    const QColor warning = p[ColorRole::Warning];
    const QColor error = p[ColorRole::Error];
    const QColor dropdown = p[ColorRole::Dropdown];
    const QColor progress = p[ColorRole::Progress];
    const QColor scrollbar = p[ColorRole::Scrollbar];
    const QColor selection = p[ColorRole::Selection];
    const QColor hover = p[ColorRole::Hover];

    const double cardAlpha = o.hasBackground ? o.cardOpacity : 1.0;
    const QColor onPrimary = Palette::onColor(primary);

    QHash<QString, QString> t;
    t[QStringLiteral("primary")] = css(primary);
    // A white highlight can't get lighter, so it gets a little darker instead.
    t[QStringLiteral("primaryHover")] = css(relativeLuminance(primary) > 0.8 ? mix(primary, bg, 0.14) : lighter(primary, 0.12));
    t[QStringLiteral("primaryPressed")] = css(mix(primary, bg, 0.2));
    t[QStringLiteral("primaryDisabled")] = css(withAlpha(primary, 0.25));
    t[QStringLiteral("primarySoft")] = css(withAlpha(primary, 0.14));
    t[QStringLiteral("primaryBorder")] = css(withAlpha(primary, 0.45));
    t[QStringLiteral("onPrimary")] = css(onPrimary);
    t[QStringLiteral("bg")] = css(bg);
    t[QStringLiteral("bg2")] = css(bg2);
    t[QStringLiteral("card")] = css(card);
    t[QStringLiteral("cardBg")] = css(withAlpha(card, cardAlpha));
    t[QStringLiteral("cardHoverBg")] = css(withAlpha(mix(card, buttonHover, 0.5), cardAlpha));
    t[QStringLiteral("text")] = css(text);
    t[QStringLiteral("text2")] = css(text2);
    t[QStringLiteral("textDisabled")] = css(withAlpha(text2, 0.55));
    t[QStringLiteral("border")] = css(border);
    // Panels stand out by their colour alone; a theme whose panels are too close to the
    // background (or a background image) keeps a thin edge.
    t[QStringLiteral("cardEdge")] = o.hasBackground || contrast(card, bg) < 1.12 ? css(withAlpha(border, 0.8)) : QStringLiteral("transparent");
    t[QStringLiteral("line")] = css(withAlpha(border, 0.75));
    t[QStringLiteral("borderSoft")] = css(withAlpha(border, 0.5));
    t[QStringLiteral("borderHover")] = css(mix(border, text2, 0.35));
    t[QStringLiteral("button")] = css(button);
    t[QStringLiteral("buttonHover")] = css(buttonHover);
    t[QStringLiteral("buttonHoverSoft")] = css(withAlpha(hover, 0.6));
    t[QStringLiteral("hover")] = css(hover);
    t[QStringLiteral("dropdown")] = css(dropdown);
    t[QStringLiteral("progress")] = css(progress);
    t[QStringLiteral("buttonPressed")] = css(mix(button, bg, 0.4));
    t[QStringLiteral("buttonDisabled")] = css(withAlpha(button, 0.5));
    t[QStringLiteral("segActive")] = css(buttonHover);
    t[QStringLiteral("slider")] = css(slider);
    t[QStringLiteral("sliderTrack")] = css(mix(input, border, 0.7));
    t[QStringLiteral("toggle")] = css(toggle);
    t[QStringLiteral("onToggle")] = css(Palette::onColor(toggle));
    t[QStringLiteral("input")] = css(input);
    t[QStringLiteral("inputBg")] = css(withAlpha(input, std::max(cardAlpha, 0.85)));
    t[QStringLiteral("altRow")] = css(withAlpha(mix(input, card, 0.5), std::max(cardAlpha, 0.85)));
    t[QStringLiteral("hoverRow")] = css(withAlpha(hover, 0.55));
    t[QStringLiteral("selection")] = css(withAlpha(selection, 0.28));
    // Selected rows use the same quiet tone as ordinary buttons, unless the user picked a selection colour.
    t[QStringLiteral("rowSelection")] = selection == p[ColorRole::PrimaryAccent] ? css(p[ColorRole::Button]) : css(withAlpha(selection, 0.28));
    t[QStringLiteral("selectionBorder")] = css(withAlpha(selection, 0.55));
    t[QStringLiteral("scroll")] = css(withAlpha(scrollbar, 0.35));
    t[QStringLiteral("scrollHover")] = css(withAlpha(scrollbar, 0.65));
    t[QStringLiteral("success")] = css(success);
    t[QStringLiteral("successSoft")] = css(withAlpha(success, 0.13));
    t[QStringLiteral("successBorder")] = css(withAlpha(success, 0.40));
    t[QStringLiteral("warning")] = css(warning);
    t[QStringLiteral("warningSoft")] = css(withAlpha(warning, 0.13));
    t[QStringLiteral("warningBorder")] = css(withAlpha(warning, 0.40));
    t[QStringLiteral("error")] = css(error);
    t[QStringLiteral("errorSoft")] = css(withAlpha(error, 0.13));
    t[QStringLiteral("errorBorder")] = css(withAlpha(error, 0.45));
    // Corner radius per kind of part. Each one's roundest value stays under half its height,
    // because Qt draws square corners when the radius is larger than that.
    const auto corner = [&o](int roundest) { return QString::number(qRound(cornerRadius(o.roundness, roundest))); };
    t[QStringLiteral("r")] = corner(28);         // panels
    t[QStringLiteral("rs")] = corner(17);        // buttons and one-line inputs
    t[QStringLiteral("ri")] = corner(14);        // lists, notes, text boxes, segments
    t[QStringLiteral("rss")] = corner(9);        // badges, menu items
    t[QStringLiteral("rpop")] = corner(8);       // lists and menus that open, tooltips
    t[QStringLiteral("rtick")] = corner(6);      // tick boxes
    t[QStringLiteral("rhandle")] = corner(9);    // slider handles
    t[QStringLiteral("rbar")] = corner(3);       // slider tracks, progress and scroll bars
    t[QStringLiteral("icons")] = o.iconDir;

    QString qss = QStringLiteral(R"QSS(
QWidget { color: @@text@@; font-size: 11pt; }
QMainWindow { background: @@bg@@; }
QDialog { background: @@bg2@@; }
QToolTip { background: @@dropdown@@; color: @@text@@; border: 1px solid @@border@@; padding: 6px 9px; border-radius: @@rpop@@px; }
QLabel { background: transparent; }
QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }
QAbstractScrollArea { background: transparent; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 4px 2px 4px 0px; }
QScrollBar::handle:vertical { background: @@scroll@@; border-radius: @@rbar@@px; min-height: 36px; }
QScrollBar::handle:vertical:hover { background: @@scrollHover@@; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0px 4px 2px 4px; }
QScrollBar::handle:horizontal { background: @@scroll@@; border-radius: @@rbar@@px; min-width: 36px; }
QScrollBar::handle:horizontal:hover { background: @@scrollHover@@; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }

QFrame[card="true"] { background: @@cardBg@@; border: 1px solid @@cardEdge@@; border-radius: @@r@@px; }
QFrame[card="true"][interactive="true"]:hover { background: @@cardHoverBg@@; border: 1px solid @@borderHover@@; }
QFrame[card="true"][selected="true"] { border: 1px solid @@primary@@; }
QFrame[accentCard="true"] { border: 1px solid @@cardEdge@@; background: @@cardBg@@; border-radius: @@r@@px; }
QFrame[raised="true"] { border: none; background: @@button@@; border-radius: @@r@@px; }
QFrame[actionBar="true"] { border: none; background: @@button@@; }
QFrame[divider="true"] { background: @@line@@; border: none; min-height: 1px; max-height: 1px; }
QFrame[inset="true"] { background: @@inputBg@@; border: none; border-radius: @@ri@@px; }
QFrame[dropZone="true"] { background: transparent; border: none; }

QLabel[role="display"] { font-family: "Sofia Sans R6 Condensed"; font-size: 34pt; font-weight: 800; }
QLabel[role="travel"] { font-family: "Sofia Sans R6 Condensed"; font-size: 50pt; font-weight: 700; }
QLabel[role="h1"] { font-size: 23pt; font-weight: 800; }
QLabel[role="h2"] { font-size: 15pt; font-weight: 700; }
QLabel[role="h3"] { font-size: 13pt; font-weight: 700; }
QLabel[role="muted"] { color: @@text2@@; }
QLabel[role="strong"] { font-weight: 600; }
QLabel[role="caption"] { color: @@text2@@; font-size: 10.5pt; font-weight: 500; }
QLabel[role="value"] { font-family: "Sofia Sans R6 Condensed"; font-size: 21pt; font-weight: 700; }
QLabel[role="valueSmall"] { font-family: "Sofia Sans R6 Condensed"; font-size: 14pt; font-weight: 700; }
QLabel[role="accent"] { color: @@primary@@; }
QLabel[role="success"] { color: @@success@@; }
QLabel[role="warning"] { color: @@warning@@; }
QLabel[role="error"] { color: @@error@@; }
QLabel[role="resultValue"] { font-family: "Sofia Sans R6 Condensed"; color: @@primary@@; font-size: 14pt; font-weight: 700; }
QLabel[badge="neutral"] { background: @@button@@; color: @@text2@@; border-radius: @@rss@@px; padding: 2px 8px; font-size: 9.5pt; font-weight: 600; }
QLabel[badge="accent"] { background: @@primarySoft@@; color: @@primary@@; border-radius: @@rss@@px; padding: 2px 8px; font-size: 9.5pt; font-weight: 600; }
QLabel[badge="success"] { background: @@successSoft@@; color: @@success@@; border-radius: @@rss@@px; padding: 2px 8px; font-size: 9.5pt; font-weight: 600; }
QLabel[badge="warning"] { background: @@warningSoft@@; color: @@warning@@; border-radius: @@rss@@px; padding: 2px 8px; font-size: 9.5pt; font-weight: 600; }
QLabel[badge="error"] { background: @@errorSoft@@; color: @@error@@; border-radius: @@rss@@px; padding: 2px 8px; font-size: 9.5pt; font-weight: 600; }
QLabel[notice="info"] { background: @@button@@; border-radius: @@ri@@px; padding: 10px 14px; }
QLabel[notice="success"] { background: @@successSoft@@; border-radius: @@ri@@px; padding: 10px 14px; }
QLabel[notice="warning"] { background: @@warningSoft@@; border-radius: @@ri@@px; padding: 10px 14px; }
QLabel[notice="error"] { background: @@errorSoft@@; border-radius: @@ri@@px; padding: 10px 14px; }

QPushButton, QToolButton { background: @@button@@; color: @@text@@; border: 1px solid transparent; border-radius: @@rs@@px; padding: 8px 16px; font-weight: 600; }
QPushButton:hover, QToolButton:hover { background: @@buttonHover@@; }
QPushButton:pressed, QToolButton:pressed { background: @@buttonPressed@@; }
QPushButton:focus, QToolButton:focus { border: 1px solid @@primaryBorder@@; }
QPushButton:disabled, QToolButton:disabled { color: @@textDisabled@@; background: @@buttonDisabled@@; }
QFrame[raised="true"] QPushButton, QFrame[actionBar="true"] QPushButton { background: @@border@@; }
QFrame[raised="true"] QPushButton:hover, QFrame[actionBar="true"] QPushButton:hover { background: @@borderHover@@; }
QPushButton[variant="primary"], QPushButton[variant="hero"], QFrame[raised="true"] QPushButton[variant="primary"], QFrame[actionBar="true"] QPushButton[variant="primary"] { background: @@primary@@; color: @@onPrimary@@; font-weight: 700; }
QPushButton[variant="primary"]:hover, QPushButton[variant="hero"]:hover, QFrame[raised="true"] QPushButton[variant="primary"]:hover, QFrame[actionBar="true"] QPushButton[variant="primary"]:hover { background: @@primaryHover@@; }
QPushButton[variant="primary"]:pressed, QPushButton[variant="hero"]:pressed { background: @@primaryPressed@@; }
QPushButton[variant="primary"]:focus, QPushButton[variant="hero"]:focus { border: 1px solid @@text@@; }
QPushButton[variant="primary"]:disabled, QPushButton[variant="hero"]:disabled, QFrame[raised="true"] QPushButton[variant="primary"]:disabled, QFrame[actionBar="true"] QPushButton[variant="primary"]:disabled { background: @@primaryDisabled@@; color: @@textDisabled@@; }
QPushButton[variant="hero"] { font-size: 12pt; padding: 10px 24px; }
QPushButton[variant="danger"] { background: transparent; color: @@error@@; border: 1px solid @@errorBorder@@; }
QPushButton[variant="danger"]:hover { background: @@errorSoft@@; border: 1px solid @@error@@; }
QPushButton[variant="ghost"], QToolButton[variant="ghost"], QFrame[raised="true"] QPushButton[variant="ghost"], QFrame[actionBar="true"] QPushButton[variant="ghost"] { background: transparent; color: @@text2@@; }
QPushButton[variant="ghost"]:hover, QToolButton[variant="ghost"]:hover, QFrame[raised="true"] QPushButton[variant="ghost"]:hover, QFrame[actionBar="true"] QPushButton[variant="ghost"]:hover { background: @@buttonHoverSoft@@; color: @@text@@; }
QPushButton[variant="icon"], QToolButton[variant="icon"] { background: transparent; padding: 6px; border-radius: @@rs@@px; }
QPushButton[variant="icon"]:hover, QToolButton[variant="icon"]:hover { background: @@buttonHover@@; }
QPushButton[variant="link"], QFrame[raised="true"] QPushButton[variant="link"], QFrame[actionBar="true"] QPushButton[variant="link"] { background: transparent; border: none; border-bottom: 1px solid @@borderHover@@; border-radius: 0px; color: @@text@@; padding: 2px 0px; font-weight: 600; text-align: left; }
QPushButton[variant="link"]:hover, QFrame[raised="true"] QPushButton[variant="link"]:hover, QFrame[actionBar="true"] QPushButton[variant="link"]:hover { background: transparent; color: @@primary@@; border-bottom: 1px solid @@primary@@; }
QPushButton[variant="link"][plain="true"] { border-bottom: 1px solid transparent; }
QPushButton[variant="link"]:disabled, QFrame[raised="true"] QPushButton[variant="link"]:disabled, QFrame[actionBar="true"] QPushButton[variant="link"]:disabled { background: transparent; color: @@textDisabled@@; border-bottom: 1px solid transparent; }
QPushButton[variant="danger"]:disabled { color: @@textDisabled@@; border: 1px solid @@border@@; }
QPushButton[variant="row"] { background: transparent; border-radius: 0px; border: none; border-bottom: 1px solid @@line@@; padding: 9px 2px; text-align: left; font-weight: 600; }
QPushButton[variant="row"]:hover { background: @@buttonHoverSoft@@; }
QPushButton[variant="row"]:disabled { background: transparent; }
QToolButton::menu-indicator { image: none; width: 0px; }
QFrame[segmented="true"] { background: @@inputBg@@; border: none; border-radius: @@rs@@px; }
QPushButton[segment="true"] { background: transparent; border: 1px solid transparent; border-radius: @@ri@@px; padding: 6px 14px; color: @@text2@@; font-weight: 600; }
QPushButton[segment="true"]:hover { color: @@text@@; background: @@buttonHoverSoft@@; }
QPushButton[segment="true"]:checked { background: @@segActive@@; color: @@text@@; }
QFrame[tabs="true"] { background: transparent; border: none; border-bottom: 1px solid @@line@@; }
QPushButton[tab="true"] { background: transparent; border: none; border-bottom: 3px solid transparent; border-radius: 0px; padding: 8px 4px 7px 4px; margin-right: 20px; color: @@text2@@; font-weight: 500; }
QPushButton[tab="true"]:hover { background: transparent; color: @@text@@; }
QPushButton[tab="true"]:focus { border-bottom: 3px solid @@borderHover@@; }
QPushButton[tab="true"]:checked { color: @@text@@; font-weight: 700; border-bottom: 3px solid @@primary@@; }
QPushButton[chip="true"] { padding: 7px 14px; font-weight: 600; }
QPushButton[chip="true"]:checked { background: @@text@@; color: @@bg@@; }

QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QPlainTextEdit, QTextEdit { background: @@inputBg@@; color: @@text@@; border: 1px solid @@border@@; border-radius: @@rs@@px; padding: 7px 10px; selection-background-color: @@selection@@; selection-color: @@text@@; }
QPlainTextEdit, QTextEdit { border-radius: @@ri@@px; }
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover, QPlainTextEdit:hover, QTextEdit:hover { border: 1px solid @@borderHover@@; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus, QTextEdit:focus { border: 1px solid @@primary@@; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled { color: @@textDisabled@@; }
QLineEdit[invalid="true"], QSpinBox[invalid="true"], QDoubleSpinBox[invalid="true"] { border: 1px solid @@error@@; }
QSpinBox, QDoubleSpinBox { padding-right: 28px; }
QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 24px; border: none; border-left: 1px solid @@border@@; border-top-right-radius: @@rs@@px; background: transparent; }
QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 24px; border: none; border-left: 1px solid @@border@@; border-bottom-right-radius: @@rs@@px; background: transparent; }
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover, QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover { background: @@buttonHover@@; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url("@@icons@@/chevron-up.svg"); width: 10px; height: 10px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url("@@icons@@/chevron-down.svg"); width: 10px; height: 10px; }
QComboBox { padding-right: 30px; }
QLineEdit[inField="true"], QComboBox[inField="true"] { min-height: 24px; }
QSpinBox[inField="true"], QDoubleSpinBox[inField="true"] { min-height: 22px; }
QComboBox::drop-down { border: none; width: 28px; subcontrol-origin: padding; subcontrol-position: center right; }
QComboBox::down-arrow { image: url("@@icons@@/chevron-down.svg"); width: 12px; height: 12px; }
QComboBox QAbstractItemView { background: @@dropdown@@; border: 1px solid @@border@@; border-radius: @@rpop@@px; padding: 4px; outline: none; selection-background-color: @@selection@@; selection-color: @@text@@; }
QComboBox QAbstractItemView::item { min-height: 26px; padding: 4px 8px; }

QCheckBox, QRadioButton { spacing: 8px; background: transparent; }
QCheckBox::indicator { width: 18px; height: 18px; border-radius: @@rtick@@px; border: 1px solid @@borderHover@@; background: @@inputBg@@; }
QCheckBox::indicator:hover { border: 1px solid @@toggle@@; }
QCheckBox::indicator:checked { background: @@toggle@@; border: 1px solid @@toggle@@; image: url("@@icons@@/check.svg"); }
QCheckBox::indicator:disabled { background: @@buttonDisabled@@; }
QAbstractItemView::indicator { width: 16px; height: 16px; border-radius: @@rtick@@px; border: 1px solid @@borderHover@@; background: @@inputBg@@; }
QAbstractItemView::indicator:checked { background: @@toggle@@; border: 1px solid @@toggle@@; image: url("@@icons@@/check.svg"); }
QRadioButton::indicator { width: 16px; height: 16px; border-radius: 9px; border: 1px solid @@borderHover@@; background: @@inputBg@@; }
QRadioButton::indicator:checked { border: 5px solid @@toggle@@; background: @@onToggle@@; }

QSlider { background: transparent; min-height: 22px; }
QSlider::groove:horizontal { height: 6px; background: @@sliderTrack@@; border-radius: @@rbar@@px; }
QSlider::sub-page:horizontal { background: @@slider@@; border-radius: @@rbar@@px; }
QSlider::handle:horizontal { background: @@slider@@; border: none; width: 18px; height: 18px; margin: -6px 0px; border-radius: @@rhandle@@px; }
QSlider::handle:horizontal:hover { background: @@text@@; }

QTableView, QTreeView, QListView, QTableWidget, QTreeWidget, QListWidget { background: @@inputBg@@; alternate-background-color: @@altRow@@; border: none; border-radius: @@ri@@px; gridline-color: @@borderSoft@@; selection-background-color: @@rowSelection@@; selection-color: @@text@@; outline: none; }
QTableView, QTableWidget { background: transparent; gridline-color: transparent; alternate-background-color: transparent; border-radius: 0px; }
QTreeView::item, QListView::item { padding: 5px 8px; border: none; }
QTableView::item { padding: 5px 8px; border: none; border-bottom: 1px solid @@line@@; }
QTableView::item:hover, QTreeView::item:hover, QListView::item:hover { background: @@hoverRow@@; }
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected { background: @@rowSelection@@; color: @@text@@; }
QHeaderView { background: transparent; border: none; }
QHeaderView::section { background: transparent; text-align: left; color: @@text2@@; border: none; border-bottom: 1px solid @@line@@; padding: 7px 8px 7px 11px; font-weight: 500; font-size: 10.5pt; }
QTableCornerButton::section { background: transparent; border: none; }
QTreeView::branch { background: transparent; }

QMenu { background: @@dropdown@@; border: 1px solid @@border@@; border-radius: @@rpop@@px; padding: 6px; }
QMenu::item { padding: 7px 28px 7px 12px; border-radius: @@rss@@px; background: transparent; }
QMenu::item:selected { background: @@hoverRow@@; }
QMenu::item:disabled { color: @@textDisabled@@; }
QMenu::separator { height: 1px; background: @@border@@; margin: 5px 8px; }
QMenu::icon { padding-left: 8px; }

QProgressBar { background: @@input@@; border: 1px solid @@border@@; border-radius: @@rbar@@px; max-height: 10px; text-align: center; color: transparent; }
QProgressBar::chunk { background: @@progress@@; border-radius: @@rbar@@px; }
QTextBrowser { background: transparent; border: none; }
QMessageBox { background: @@bg2@@; }
QSplitter::handle { background: transparent; }
)QSS");

    // Replace longest tokens first so "@@text2@@" is not broken by "@@text@@".
    QList<QString> keys = t.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &k : keys)
        qss.replace(QStringLiteral("@@") + k + QStringLiteral("@@"), t.value(k));
    return qss;
}

} // namespace r6
