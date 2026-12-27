#include "ui/widgets/Widgets.h"

#include "core/appearance/StyleSheet.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"

#include <QTableWidget>
#include <QHeaderView>
#include <QApplication>
#include <QAbstractSpinBox>
#include <QButtonGroup>
#include <QColorDialog>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QTimer>
#include <QScreen>
#include <QScrollArea>
#include <QStyle>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <cmath>

namespace r6::ui {

namespace {
ThemeManager *tm() { return ThemeManager::instance(); }
qreal corner(qreal roundest) { return tm() ? tm()->corner(roundest) : 0; }
QColor role(ColorRole r) { return tm() ? tm()->color(r) : QColor(Qt::white); }
} // namespace

// ----------------------------------------------------------------- helpers

QLabel *label(const QString &text, const QString &r, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    if (!r.isEmpty())
        l->setProperty("role", r);
    return l;
}

QLabel *badge(const QString &text, const QString &kind)
{
    auto *l = new QLabel(text);
    l->setProperty("badge", kind);
    l->setTextFormat(Qt::PlainText);
    l->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    return l;
}

void setBadge(QLabel *l, const QString &text, const QString &kind)
{
    l->setText(text);
    setProp(l, "badge", kind);
}

QLabel *notice(const QString &text, const QString &kind)
{
    auto *l = new QLabel(text);
    l->setProperty("notice", kind);
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

void setNotice(QLabel *l, const QString &text, const QString &kind)
{
    l->setText(text);
    setProp(l, "notice", kind);
    l->setVisible(!text.isEmpty());
}

QPushButton *button(const QString &text, const QString &variant, const QString &icon, const QString &tooltip)
{
    auto *b = new QPushButton(text);
    b->setCursor(Qt::PointingHandCursor);
    if (!variant.isEmpty())
        b->setProperty("variant", variant);
    if (!icon.isEmpty()) {
        const QString iconRole = (variant == QLatin1String("primary") || variant == QLatin1String("hero")) ? QStringLiteral("onPrimary")
                                 : variant == QLatin1String("danger")                                     ? QStringLiteral("error")
                                 : variant == QLatin1String("ghost")                                      ? QStringLiteral("textSecondary")
                                                                                                          : QStringLiteral("text");
        ThemeManager::setIcon(b, icon, iconRole, variant == QLatin1String("hero") ? 20 : 16);
    }
    if (!tooltip.isEmpty())
        b->setToolTip(tooltip);
    return b;
}

QPushButton *iconButton(const QString &icon, const QString &tooltip, const QString &r, int size)
{
    auto *b = new QPushButton;
    b->setProperty("variant", QStringLiteral("icon"));
    b->setCursor(Qt::PointingHandCursor);
    b->setToolTip(tooltip);
    b->setAccessibleName(tooltip);
    ThemeManager::setIcon(b, icon, r, size);
    b->setFixedSize(size + 16, size + 16);
    return b;
}

QFrame *card(QWidget *parent)
{
    auto *f = new QFrame(parent);
    f->setProperty("card", true);
    return f;
}

QFrame *divider()
{
    auto *f = new QFrame;
    f->setProperty("divider", true);
    f->setFixedHeight(1);
    return f;
}

QFrame *actionBar(QLabel *text, const QList<QWidget *> &buttons)
{
    auto *f = new QFrame;
    f->setProperty("actionBar", true);
    auto *l = new QHBoxLayout(f);
    l->setContentsMargins(kPageMargin, 14, kPageMargin, 14);
    l->setSpacing(12);
    text->setWordWrap(true);
    l->addWidget(text, 1);
    for (QWidget *b : buttons)
        l->addWidget(b);
    return f;
}

QLabel *appIcon(int size)
{
    auto *l = new QLabel;
    const qreal dpr = l->devicePixelRatioF();
    QPixmap pm = QPixmap(QStringLiteral(":/assets/icons/app_icon.png")).scaled((QSizeF(size, size) * dpr).toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(dpr);
    l->setPixmap(pm);
    l->setFixedSize(size, size);
    return l;
}

void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        if (QLayout *l = item->layout())
            clearLayout(l);
        delete item;
    }
}

void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

void setProp(QWidget *w, const char *name, const QVariant &value)
{
    if (w->property(name) == value)
        return;
    w->setProperty(name, value);
    repolish(w);
}

QWidget *field(const QString &caption, QWidget *input, const QString &tooltip)
{
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    auto *cap = label(caption, QStringLiteral("caption"));
    if (!tooltip.isEmpty()) {
        cap->setToolTip(tooltip);
        input->setToolTip(tooltip);
        cap->setText(cap->text() + QStringLiteral("  ⓘ"));
        cap->setCursor(Qt::WhatsThisCursor);
    }
    // The info sign comes from another font and is a little taller; without this, inputs next to each other don't line up.
    cap->setFixedHeight(20);
    if (input->inherits("QComboBox") || input->inherits("QAbstractSpinBox") || input->inherits("QLineEdit"))
        input->setProperty("inField", true); // one height for every kind of input
    l->addWidget(cap);
    l->addWidget(input);
    return w;
}

QWidget *section(const QString &title, const QString &text, QVBoxLayout *&body)
{
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addWidget(label(title, QStringLiteral("h3")));
    if (!text.isEmpty()) {
        auto *t = label(text, QStringLiteral("muted"));
        t->setWordWrap(true);
        t->setContentsMargins(0, 3, 0, 0);
        l->addWidget(t);
    }
    l->addSpacing(14);
    body = new QVBoxLayout;
    body->setSpacing(14);
    l->addLayout(body);
    return w;
}

QScrollArea *page(QVBoxLayout *&body, int maxWidth)
{
    auto *content = new QWidget;
    auto *row = new QHBoxLayout(content);
    row->setContentsMargins(kPageMargin, 24, kPageMargin, 32);
    row->setSpacing(0);
    auto *column = new QWidget;
    column->setMaximumWidth(maxWidth);
    body = new QVBoxLayout(column);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(36);
    row->addWidget(column, 1000);
    row->addStretch(1);
    return scroll(content);
}

QWidget *toggleRow(ToggleSwitch *&toggle, const QString &title, const QString &text)
{
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(12);
    toggle = new ToggleSwitch;
    toggle->setAccessibleName(title);
    l->addWidget(toggle, 0, Qt::AlignTop);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(0);
    texts->addWidget(label(title));
    if (!text.isEmpty()) {
        auto *t = label(text, QStringLiteral("muted"));
        t->setWordWrap(true);
        texts->addWidget(t);
    }
    l->addLayout(texts, 1);
    return w;
}

QScrollArea *scroll(QWidget *content)
{
    auto *s = new QScrollArea;
    s->setWidgetResizable(true);
    s->setFrameShape(QFrame::NoFrame);
    s->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s->setWidget(content);
    content->setAutoFillBackground(false);
    return s;
}

namespace {

class UnknownFieldTyping : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *obj, QEvent *e) override
    {
        const QEvent::Type t = e->type();
        if (t != QEvent::KeyPress && t != QEvent::MouseButtonRelease && t != QEvent::FocusIn)
            return false;
        if (!obj->isWidgetType())
            return false;
        auto *w = static_cast<QWidget *>(obj);
        auto *spin = qobject_cast<QAbstractSpinBox *>(w);
        if (!spin && qobject_cast<QLineEdit *>(w)) // the spin box's own text field
            spin = qobject_cast<QAbstractSpinBox *>(w->parentWidget());
        if (!spin || spin->isReadOnly() || !spin->isEnabled() || spin->specialValueText().isEmpty()
            || spin->text() != spin->specialValueText())
            return false;
        if (t == QEvent::KeyPress) {
            const QString text = static_cast<QKeyEvent *>(e)->text();
            if (!text.isEmpty() && (text.at(0).isDigit() || QStringLiteral(".,-+").contains(text.at(0))))
                spin->selectAll(); // the typed character replaces "Unknown"
        } else {
            // After a click the cursor is placed inside the word: select it once the click is handled.
            QPointer<QAbstractSpinBox> p(spin);
            QTimer::singleShot(0, spin, [p] {
                if (p && p->hasFocus() && p->text() == p->specialValueText())
                    p->selectAll();
            });
        }
        return false;
    }
};

} // namespace

void installUnknownFieldTyping(QObject *application)
{
    application->installEventFilter(new UnknownFieldTyping(application));
}

QString whenText(const QDateTime &t)
{
    const QDate day = t.toLocalTime().date(), today = QDate::currentDate();
    const QString time = t.toLocalTime().toString(QStringLiteral("HH:mm"));
    if (day == today)
        return QStringLiteral("today at %1").arg(time);
    if (day == today.addDays(-1))
        return QStringLiteral("yesterday at %1").arg(time);
    return QStringLiteral("on %1 at %2").arg(day.toString(day.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy")), time);
}

QString num(double v, int maxDecimals)
{
    QString s = QString::number(v, 'f', maxDecimals);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    return s;
}

QString count(qsizetype n, const QString &noun)
{
    return QStringLiteral("%1 %2%3").arg(n).arg(noun, n == 1 ? QString() : QStringLiteral("s"));
}

QString pct(double v, int decimals)
{
    return QStringLiteral("%1%2%").arg(v >= 0.0005 ? QStringLiteral("+") : QString()).arg(v, 0, 'f', decimals);
}

void styleTable(QTableWidget *table)
{
    table->setShowGrid(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(40);
    auto *h = table->horizontalHeader();
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    h->setHighlightSections(false);
    h->setSectionsClickable(false);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
}

// ----------------------------------------------------------------- TwoLineDelegate

void TwoLineDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const QString second = index.data(SecondLineRole).toString();
    if (!index.data(SecondLineRole).isValid()) {
        QStyledItemDelegate::paint(p, option, index);
        return;
    }
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QString first = opt.text;
    opt.text.clear();
    const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, p, opt.widget);

    QFont top = opt.font, below = opt.font;
    top.setWeight(QFont::DemiBold);
    below.setPointSizeF(std::max(8.0, below.pointSizeF() - 1.5));
    const QFontMetrics tm1(top), tm2(below);
    const QRect r = option.rect.adjusted(11, 0, -8, 0);
    const int y = r.top() + (r.height() - tm1.height() - (second.isEmpty() ? 0 : tm2.height())) / 2;
    p->save();
    p->setPen(role(ColorRole::Text));
    p->setFont(top);
    p->drawText(QRect(r.left(), y, r.width(), tm1.height()), Qt::AlignLeft | Qt::AlignVCenter, tm1.elidedText(first, Qt::ElideRight, r.width()));
    p->setPen(role(ColorRole::TextSecondary));
    p->setFont(below);
    p->drawText(QRect(r.left(), y + tm1.height(), r.width(), tm2.height()), Qt::AlignLeft | Qt::AlignVCenter, tm2.elidedText(second, Qt::ElideMiddle, r.width()));
    p->restore();
}

QSize TwoLineDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    if (const QString second = index.data(SecondLineRole).toString(); !second.isEmpty())
        s.setWidth(std::max(s.width(), option.fontMetrics.horizontalAdvance(second) + 22));
    return s;
}

// ----------------------------------------------------------------- SegmentedControl

SegmentedControl::SegmentedControl(const QStringList &items, QWidget *parent) : QFrame(parent), m_group(new QButtonGroup(this))
{
    setProperty("segmented", true);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(3, 3, 3, 3);
    l->setSpacing(2);
    m_group->setExclusive(true);
    for (int i = 0; i < items.size(); ++i) {
        auto *b = new QPushButton(items[i]);
        b->setProperty("segment", true);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        m_group->addButton(b, i);
        l->addWidget(b);
    }
    if (auto *first = m_group->button(0))
        first->setChecked(true);
    connect(m_group, &QButtonGroup::idClicked, this, &SegmentedControl::currentChanged);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
}

int SegmentedControl::current() const { return m_group->checkedId(); }

void SegmentedControl::setCurrent(int index, bool emitSignal)
{
    if (auto *b = m_group->button(index)) {
        b->setChecked(true);
        if (emitSignal)
            Q_EMIT currentChanged(index);
    }
}

void SegmentedControl::setItemToolTip(int index, const QString &tip)
{
    if (auto *b = m_group->button(index))
        b->setToolTip(tip);
}

void SegmentedControl::setItemEnabled(int index, bool enabled)
{
    if (auto *b = m_group->button(index))
        b->setEnabled(enabled);
}

void SegmentedControl::setItemText(int index, const QString &text)
{
    if (auto *b = m_group->button(index))
        b->setText(text);
}

SegmentedControl *SegmentedControl::tabs(const QStringList &items, QWidget *parent)
{
    auto *s = new SegmentedControl(items, parent);
    s->setProperty("segmented", false);
    s->setProperty("tabs", true);
    auto *l = static_cast<QHBoxLayout *>(s->layout());
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    for (QAbstractButton *b : s->m_group->buttons()) {
        b->setProperty("segment", false);
        b->setProperty("tab", true);
        // The selected tab is bold: reserve that width so the others do not move.
        QFont f = b->font();
        f.setPointSizeF(11);
        f.setWeight(QFont::Bold);
        b->setMinimumWidth(QFontMetrics(f).horizontalAdvance(b->text()) + 30);
    }
    l->addStretch();
    s->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return s;
}

// ----------------------------------------------------------------- ToggleSwitch

ToggleSwitch::ToggleSwitch(QWidget *parent) : QAbstractButton(parent), m_anim(new QVariantAnimation(this))
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    m_anim->setDuration(160);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_pos = v.toReal();
        update();
    });
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_anim->stop();
        if (tm() && !tm()->animationsEnabled()) {
            m_pos = on ? 1.0 : 0.0;
            update();
            return;
        }
        m_anim->setStartValue(m_pos);
        m_anim->setEndValue(on ? 1.0 : 0.0);
        m_anim->start();
    });
}

QSize ToggleSwitch::sizeHint() const { return {44, 24}; }

void ToggleSwitch::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void ToggleSwitch::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    if (m_anim->state() != QAbstractAnimation::Running)
        m_pos = isChecked() ? 1.0 : 0.0;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track = QRectF(rect()).adjusted(1, 1, -1, -1);
    const QColor off = color::mix(role(ColorRole::Input), role(ColorRole::Border), 0.9);
    const QColor on = role(ColorRole::Toggle);
    QColor fill = color::mix(off, on, m_pos);
    if (!isEnabled())
        fill.setAlphaF(0.4f);
    p.setPen(QPen(m_hover ? color::mix(role(ColorRole::Border), role(ColorRole::TextSecondary), 0.5) : Qt::transparent, 1));
    p.setBrush(fill);
    p.drawRoundedRect(track, corner(track.height() / 2), corner(track.height() / 2));
    const qreal d = track.height() - 6;
    const qreal x = track.left() + 3 + (track.width() - d - 6) * m_pos;
    p.setPen(Qt::NoPen);
    p.setBrush(m_pos > 0.5 ? Palette::onColor(on) : role(ColorRole::Text));
    p.drawRoundedRect(QRectF(x, track.top() + 3, d, d), corner(d / 2), corner(d / 2));
}

// ----------------------------------------------------------------- Spinner

Spinner::Spinner(int size, QWidget *parent) : QWidget(parent), m_anim(new QVariantAnimation(this))
{
    setFixedSize(size, size);
    m_anim->setStartValue(0.0);
    m_anim->setEndValue(360.0);
    m_anim->setDuration(900);
    m_anim->setLoopCount(-1);
    connect(m_anim, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
}

void Spinner::setSpinning(bool on)
{
    on ? m_anim->start() : m_anim->stop();
}

void Spinner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal line = std::max(2.0, width() / 12.0);
    const QRectF ring = QRectF(rect()).adjusted(line, line, -line, -line);
    p.setPen(QPen(color::withAlpha(role(ColorRole::TextSecondary), 0.25), line));
    p.drawEllipse(ring);
    p.setPen(QPen(role(ColorRole::PrimaryAccent), line, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(ring, int(-m_anim->currentValue().toReal() * 16), 90 * 16);
}

// ----------------------------------------------------------------- LoadingOverlay

LoadingOverlay::LoadingOverlay(QWidget *target) : QWidget(target)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    auto *l = new QVBoxLayout(this);
    l->setAlignment(Qt::AlignCenter);
    l->setSpacing(14);
    m_spinner = new Spinner(44, this);
    m_text = label(QString(), QStringLiteral("h3"));
    m_text->setAlignment(Qt::AlignCenter);
    if (tm())
        tm()->registerRoot(this);
    l->addWidget(m_spinner, 0, Qt::AlignHCenter);
    l->addWidget(m_text, 0, Qt::AlignHCenter);
    target->installEventFilter(this);
    hide();
}

void LoadingOverlay::showMessage(const QString &message)
{
    m_text->setText(message);
    setGeometry(parentWidget()->rect());
    raise();
    show();
    m_spinner->setSpinning(true);
}

void LoadingOverlay::finish()
{
    m_spinner->setSpinning(false);
    hide();
}

bool LoadingOverlay::eventFilter(QObject *obj, QEvent *ev)
{
    if (obj == parentWidget() && ev->type() == QEvent::Resize && isVisible())
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(obj, ev);
}

void LoadingOverlay::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), color::withAlpha(role(ColorRole::Background), 0.72));
}

// ----------------------------------------------------------------- ColorSwatchButton

ColorSwatchButton::ColorSwatchButton(QWidget *parent) : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFixedSize(132, 34);
    connect(this, &QPushButton::clicked, this, [this] {
        // Popup is parented to this button, so it inherits the page's style sheet.
        auto *popup = new QFrame(this, Qt::Popup);
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->setProperty("card", true);
        auto *l = new QVBoxLayout(popup);
        l->setContentsMargins(12, 12, 12, 12);
        l->setSpacing(10);
        l->addWidget(label(m_title.isEmpty() ? QStringLiteral("Choose colour") : m_title, QStringLiteral("h3")));
        auto *grid = new SwatchGrid(SwatchGrid::accentSwatches(false), 13, 20);
        grid->setCurrent(m_color);
        l->addWidget(grid);
        auto *more = button(QStringLiteral("More colours..."), QStringLiteral("ghost"), QStringLiteral("palette"));
        l->addWidget(more, 0, Qt::AlignLeft);
        connect(grid, &SwatchGrid::picked, this, [this, popup](const QColor &c) {
            popup->close();
            if (c != m_color) {
                setColor(c);
                Q_EMIT colorPicked(c);
            }
        });
        connect(more, &QPushButton::clicked, this, [this, popup] {
            popup->close();
            const QColor c = QColorDialog::getColor(m_color, this, m_title.isEmpty() ? QStringLiteral("Choose colour") : m_title);
            if (c.isValid() && c != m_color) {
                setColor(c);
                Q_EMIT colorPicked(c);
            }
        });
        popup->adjustSize();
        QPoint pos = mapToGlobal(QPoint(0, height() + 4));
        if (const QScreen *scr = screen()) {
            const QRect avail = scr->availableGeometry();
            pos.setX(std::min(pos.x(), avail.right() - popup->width()));
            if (pos.y() + popup->height() > avail.bottom())
                pos.setY(mapToGlobal(QPoint(0, 0)).y() - popup->height() - 4);
        }
        popup->move(pos);
        popup->show();
    });
}

// ----------------------------------------------------------------- SwatchGrid

SwatchGrid::SwatchGrid(const QList<Swatch> &swatches, int columns, int size, QWidget *parent)
    : QWidget(parent), m_swatches(swatches), m_columns(std::max(1, columns)), m_size(size)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFixedSize(sizeHint());
}

QList<SwatchGrid::Swatch> SwatchGrid::accentSwatches(bool byShade)
{
    QList<Swatch> out;
    const auto &fam = accentFamilies();
    if (byShade) {
        for (const AccentFamily &f : fam) out.append({f.light, f.name + QStringLiteral(" (light)")});
        for (const AccentFamily &f : fam) out.append({f.base, f.name});
        for (const AccentFamily &f : fam) out.append({f.deep, f.name + QStringLiteral(" (deep)")});
    } else {
        for (const AccentFamily &f : fam) out.append({f.base, f.name});
        for (const AccentFamily &f : fam) out.append({f.light, f.name + QStringLiteral(" (light)")});
        for (const AccentFamily &f : fam) out.append({f.deep, f.name + QStringLiteral(" (deep)")});
    }
    return out;
}

QSize SwatchGrid::sizeHint() const
{
    const int rows = int((m_swatches.size() + m_columns - 1) / m_columns);
    const int step = m_size + 7;
    return {m_columns * step + 2, rows * step + 2};
}

QRectF SwatchGrid::rectFor(int i) const
{
    const int step = m_size + 7;
    return QRectF(1 + (i % m_columns) * step + 3.5, 1 + (i / m_columns) * step + 3.5, m_size, m_size);
}

int SwatchGrid::indexAt(const QPoint &p) const
{
    for (int i = 0; i < m_swatches.size(); ++i)
        if (rectFor(i).adjusted(-3, -3, 3, 3).contains(p))
            return i;
    return -1;
}

void SwatchGrid::setCurrent(const QColor &c)
{
    m_current = c;
    update();
}

void SwatchGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ring = role(ColorRole::Text);
    for (int i = 0; i < m_swatches.size(); ++i) {
        const QRectF r = rectFor(i);
        const bool current = m_current.isValid() && m_swatches[i].color.rgb() == m_current.rgb();
        if (i == m_hover || current) {
            p.setPen(QPen(current ? ring : color::withAlpha(ring, 0.55), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(-3, -3, 3, 3), corner(r.width() / 2 + 3), corner(r.width() / 2 + 3));
        }
        p.setPen(QPen(color::withAlpha(role(ColorRole::Text), 0.18), 1));
        p.setBrush(m_swatches[i].color);
        p.drawRoundedRect(r, corner(r.width() / 2), corner(r.width() / 2));
    }
}

void SwatchGrid::mouseMoveEvent(QMouseEvent *e)
{
    const int i = indexAt(e->position().toPoint());
    if (i != m_hover) {
        m_hover = i;
        update();
    }
}

void SwatchGrid::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

void SwatchGrid::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = indexAt(e->position().toPoint());
    if (i >= 0 && e->button() == Qt::LeftButton) {
        m_current = m_swatches[i].color;
        update();
        Q_EMIT picked(m_swatches[i].color, m_swatches[i].name);
    }
}

bool SwatchGrid::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *he = static_cast<QHelpEvent *>(e);
        const int i = indexAt(he->pos());
        if (i >= 0)
            QToolTip::showText(he->globalPos(), QStringLiteral("%1  %2").arg(m_swatches[i].name, m_swatches[i].color.name().toUpper()), this);
        else
            QToolTip::hideText();
        return true;
    }
    return QWidget::event(e);
}

void ColorSwatchButton::setColor(const QColor &c)
{
    m_color = c;
    setToolTip(c.name().toUpper());
    update();
}

void ColorSwatchButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool hov = underMouse();
    p.setPen(QPen(hov ? role(ColorRole::PrimaryAccent) : role(ColorRole::Border), 1));
    p.setBrush(role(ColorRole::Input));
    p.drawRoundedRect(r, corner(17), corner(17));
    const QRectF sw(r.left() + 5, r.top() + 5, r.height() - 10, r.height() - 10);
    p.setPen(QPen(color::withAlpha(role(ColorRole::Text), 0.25), 1));
    p.setBrush(m_color);
    p.drawRoundedRect(sw, corner(12), corner(12));
    p.setPen(role(ColorRole::Text));
    QFont f = font();
    f.setPointSizeF(10);
    p.setFont(f);
    p.drawText(QRectF(sw.right() + 8, r.top(), r.width() - sw.width() - 14, r.height()), Qt::AlignVCenter | Qt::AlignLeft,
               m_color.name().toUpper());
}

// ----------------------------------------------------------------- DropZone

DropZone::DropZone(const QString &title, const QString &subtitle, const QStringList &extensions, QWidget *parent)
    : QFrame(parent), m_ext(extensions)
{
    setProperty("dropZone", true);
    setAcceptDrops(true);
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(140);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(20, 14, 20, 14);
    l->setSpacing(6);
    l->addStretch();
    m_icon = new QLabel;
    m_icon->setAlignment(Qt::AlignCenter);
    ThemeManager::setLabelIcon(m_icon, QStringLiteral("upload"), QStringLiteral("primaryAccent"), 34);
    m_title = label(title, QStringLiteral("h3"));
    m_title->setAlignment(Qt::AlignCenter);
    m_subtitle = label(subtitle, QStringLiteral("muted"));
    m_subtitle->setAlignment(Qt::AlignCenter);
    m_subtitle->setWordWrap(true);
    l->addWidget(m_icon);
    l->addWidget(m_title);
    l->addWidget(m_subtitle);
    l->addStretch();
    QStringList patterns;
    for (const QString &e : m_ext)
        patterns << QStringLiteral("*.") + e;
    m_filter = QStringLiteral("Supported files (%1);;All files (*.*)").arg(patterns.join(QLatin1Char(' ')));
    setToolTip(QStringLiteral("Drop a file here or click to browse"));
}

void DropZone::makeStrip(const QList<QWidget *> &buttons, const QString &icon)
{
    delete layout();
    setMinimumHeight(0);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(20, 14, 20, 14);
    l->setSpacing(14);
    ThemeManager::setLabelIcon(m_icon, icon, QStringLiteral("primaryAccent"), 24);
    l->addWidget(m_icon);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(1);
    m_title->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setProp(m_title, "role", QStringLiteral("strong"));
    m_subtitle->setAlignment(Qt::AlignLeft);
    texts->addWidget(m_title);
    texts->addWidget(m_subtitle);
    l->addLayout(texts, 1);
    for (QWidget *b : buttons)
        l->addWidget(b);
}

void DropZone::setTexts(const QString &title, const QString &subtitle)
{
    m_title->setText(title);
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void DropZone::browse()
{
    const QString file = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a file"), QString(), m_filter);
    if (!file.isEmpty())
        Q_EMIT fileDropped(file);
}

QString DropZone::acceptedFile(const QMimeData *mime, QString *reason) const
{
    if (!mime || !mime->hasUrls()) {
        if (reason) *reason = QStringLiteral("Drop a file from Explorer.");
        return {};
    }
    for (const QUrl &u : mime->urls()) {
        if (!u.isLocalFile())
            continue;
        const QString path = u.toLocalFile();
        const QString ext = QFileInfo(path).suffix().toLower();
        if (m_ext.isEmpty() || m_ext.contains(ext))
            return path;
        if (reason)
            *reason = QStringLiteral("Unsupported file type .%1 (expected %2).").arg(ext, m_ext.join(QStringLiteral(", ")));
    }
    return {};
}

void DropZone::dragEnterEvent(QDragEnterEvent *e)
{
    if (!acceptedFile(e->mimeData(), nullptr).isEmpty()) {
        e->acceptProposedAction();
        m_dragOver = true;
        update();
    } else {
        e->ignore();
    }
}

void DropZone::dragLeaveEvent(QDragLeaveEvent *)
{
    m_dragOver = false;
    update();
}

void DropZone::dropEvent(QDropEvent *e)
{
    m_dragOver = false;
    update();
    QString reason;
    const QString file = acceptedFile(e->mimeData(), &reason);
    if (file.isEmpty()) {
        Q_EMIT rejected(reason);
        return;
    }
    e->acceptProposedAction();
    Q_EMIT fileDropped(file);
}

void DropZone::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        browse();
}

void DropZone::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void DropZone::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

void DropZone::paintEvent(QPaintEvent *e)
{
    QFrame::paintEvent(e);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = role(ColorRole::PrimaryAccent);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    const qreal radius = corner(26);
    p.setBrush(m_dragOver ? color::withAlpha(accent, 0.12) : (m_hover ? color::withAlpha(accent, 0.05) : color::withAlpha(role(ColorRole::Input), 0.5)));
    QPen pen(m_dragOver ? accent : (m_hover ? color::mix(role(ColorRole::Border), accent, 0.6) : color::mix(role(ColorRole::Border), role(ColorRole::TextSecondary), 0.25)),
             m_dragOver ? 2.0 : 1.4);
    pen.setStyle(Qt::DashLine);
    pen.setDashPattern({5, 4});
    p.setPen(pen);
    p.drawRoundedRect(r, radius, radius);
}

// ----------------------------------------------------------------- PageHeader

PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent) : QWidget(parent)
{
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(12);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->addWidget(label(title, QStringLiteral("h1")));
    m_subtitle = label(subtitle, QStringLiteral("muted"));
    m_subtitle->setWordWrap(true);
    m_subtitle->setVisible(!subtitle.isEmpty());
    texts->addWidget(m_subtitle);
    l->addLayout(texts, 1);
    m_actions = new QHBoxLayout;
    m_actions->setSpacing(8);
    l->addLayout(m_actions);
}

void PageHeader::setSubtitle(const QString &text)
{
    m_subtitle->setText(text);
    m_subtitle->setVisible(!text.isEmpty());
}

} // namespace r6::ui
