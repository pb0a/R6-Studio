#include "ui/widgets/BottomNavBar.h"

#include "core/appearance/StyleSheet.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {
constexpr int kMaxTabWidth = 132;
constexpr int kMinTabWidth = 84;
constexpr int kIconTabWidth = 56; // a tab without a name
} // namespace

BottomNavBar::BottomNavBar(const QList<Item> &items, QWidget *parent) : QWidget(parent), m_items(items), m_anim(new QVariantAnimation(this))
{
    if (!m_items.isEmpty())
        m_current = m_items.first().id;
    setMouseTracking(true);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("Main tabs"));
    m_anim->setDuration(150);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_markerX = v.toReal();
        update();
    });
    if (auto *tm = ThemeManager::instance())
        connect(tm, &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

int BottomNavBar::namedTabs() const
{
    return int(std::count_if(m_items.cbegin(), m_items.cend(), [](const Item &i) { return !i.label.isEmpty(); }));
}

QSize BottomNavBar::sizeHint() const { return {namedTabs() * kMaxTabWidth + int(m_items.size() - namedTabs()) * kIconTabWidth, kHeight}; }
QSize BottomNavBar::minimumSizeHint() const { return {namedTabs() * kMinTabWidth + int(m_items.size() - namedTabs()) * kIconTabWidth, kHeight}; }

int BottomNavBar::indexOf(int id) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items[i].id == id)
            return i;
    return -1;
}

QRectF BottomNavBar::tabRect(int index) const
{
    const int named = namedTabs();
    const int icons = int(m_items.size()) - named;
    const int w = std::min(kMaxTabWidth, (width() - icons * kIconTabWidth) / std::max(1, named));
    int x = (width() - w * named - icons * kIconTabWidth) / 2;
    for (int i = 0; i < index; ++i)
        x += m_items[i].label.isEmpty() ? kIconTabWidth : w;
    return QRectF(x, 0, m_items[index].label.isEmpty() ? kIconTabWidth : w, height());
}

int BottomNavBar::tabAt(const QPoint &p) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (tabRect(i).contains(p))
            return i;
    return -1;
}

void BottomNavBar::setCurrent(int id, bool animate)
{
    const int index = indexOf(id);
    if (index < 0)
        return;
    m_current = id;
    m_anim->stop();
    const qreal target = tabRect(index).left();
    if (animate && isVisible() && ThemeManager::instance() && ThemeManager::instance()->animationsEnabled()) {
        m_anim->setStartValue(m_markerX);
        m_anim->setEndValue(target);
        m_anim->start();
    } else {
        m_markerX = target;
        update();
    }
}

void BottomNavBar::setAttention(int id, bool on)
{
    if (on)
        m_attention.insert(id);
    else
        m_attention.remove(id);
    update();
}

void BottomNavBar::activate(int index)
{
    if (index < 0 || index >= m_items.size() || m_items[index].id == m_current)
        return;
    setCurrent(m_items[index].id);
    Q_EMIT currentChanged(m_current);
}

void BottomNavBar::resizeEvent(QResizeEvent *)
{
    m_anim->stop();
    if (const int i = indexOf(m_current); i >= 0)
        m_markerX = tabRect(i).left();
}

void BottomNavBar::mouseMoveEvent(QMouseEvent *e)
{
    const int i = tabAt(e->position().toPoint());
    if (i == m_hover)
        return;
    m_hover = i;
    setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void BottomNavBar::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

void BottomNavBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        activate(tabAt(e->position().toPoint()));
}

void BottomNavBar::focusInEvent(QFocusEvent *e)
{
    m_showFocus = e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason;
    QWidget::focusInEvent(e);
}

void BottomNavBar::keyPressEvent(QKeyEvent *e)
{
    const int i = indexOf(m_current);
    if (e->key() == Qt::Key_Left)
        activate(std::max(0, i - 1));
    else if (e->key() == Qt::Key_Right)
        activate(std::min(int(m_items.size()) - 1, i + 1));
    else
        QWidget::keyPressEvent(e);
}

bool BottomNavBar::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *he = static_cast<QHelpEvent *>(e);
        const int i = tabAt(he->pos());
        if (i >= 0 && !m_items[i].tooltip.isEmpty())
            QToolTip::showText(he->globalPos(), m_items[i].tooltip, this);
        else
            QToolTip::hideText();
        return true;
    }
    return QWidget::event(e);
}

void BottomNavBar::paintEvent(QPaintEvent *)
{
    auto *tm = ThemeManager::instance();
    if (!tm)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QColor text = tm->color(ColorRole::Text);
    const QColor muted = tm->color(ColorRole::TextSecondary);
    const QColor active = tm->color(ColorRole::NavActive);

    p.fillRect(rect(), color::withAlpha(tm->color(ColorRole::Navigation), tm->settings().background.enabled() ? 0.94 : 1.0));
    p.fillRect(QRectF(0, 0, width(), 1), tm->color(ColorRole::Border));

    p.setPen(Qt::NoPen);
    if (m_hover >= 0 && m_items[m_hover].id != m_current)
        p.fillRect(tabRect(m_hover).adjusted(0, 1, 0, 0), color::withAlpha(tm->color(ColorRole::Button), 0.6));

    const int current = indexOf(m_current);
    if (current >= 0) {
        const QRectF tab(m_markerX, 0, tabRect(current).width(), height());
        if (hasFocus() && m_showFocus) {
            p.setPen(QPen(color::withAlpha(active, 0.8), 1.5));
            p.setBrush(Qt::NoBrush);
            const qreal r = tm->corner(18);
            p.drawRoundedRect(tab.adjusted(5, 7, -5, -5), r, r);
            p.setPen(Qt::NoPen);
        }
        const qreal r = tm->corner(1.5);
        p.setBrush(active);
        p.drawRoundedRect(QRectF(tab.left() + 14, 0, tab.width() - 28, 3), r, r);
    }

    QFont f = font();
    f.setPointSizeF(10);
    constexpr int iconSize = 22;
    for (int i = 0; i < m_items.size(); ++i) {
        const QRectF r = tabRect(i);
        const bool on = m_items[i].id == m_current;
        const QPointF icon(std::round(r.center().x() - iconSize / 2.0), m_items[i].label.isEmpty() ? (kHeight - iconSize) / 2 : 13);
        p.drawPixmap(icon, icons::pixmap(m_items[i].icon, on ? active : i == m_hover ? text : muted, iconSize));
        f.setWeight(on ? QFont::Bold : QFont::Medium);
        p.setFont(f);
        p.setPen(on || i == m_hover ? text : muted);
        p.drawText(QRectF(r.left(), 38, r.width(), 20), Qt::AlignCenter, m_items[i].shortLabel.isEmpty() || p.fontMetrics().horizontalAdvance(m_items[i].label) <= r.width() - 8 ? m_items[i].label : m_items[i].shortLabel);
        if (m_attention.contains(m_items[i].id)) {
            p.setPen(Qt::NoPen);
            p.setBrush(tm->color(ColorRole::Warning));
            p.drawEllipse(QPointF(icon.x() + iconSize + 5, icon.y() + 3), 4, 4);
        }
    }
}

} // namespace r6
