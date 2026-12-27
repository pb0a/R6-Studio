#include "ui/widgets/FlowLayout.h"

#include <QWidget>
#include <algorithm>

namespace r6 {

GridFlowLayout::GridFlowLayout(int minItemWidth, int spacing, QWidget *parent)
    : QLayout(parent), m_minWidth(minItemWidth), m_spacing(spacing)
{
    setContentsMargins(0, 0, 0, 0);
}

GridFlowLayout::~GridFlowLayout()
{
    while (QLayoutItem *item = takeAt(0))
        delete item;
}

void GridFlowLayout::addItem(QLayoutItem *item) { m_items.append(item); }
int GridFlowLayout::count() const { return m_items.size(); }
QLayoutItem *GridFlowLayout::itemAt(int index) const { return m_items.value(index); }

QLayoutItem *GridFlowLayout::takeAt(int index)
{
    if (index < 0 || index >= m_items.size())
        return nullptr;
    return m_items.takeAt(index);
}

Qt::Orientations GridFlowLayout::expandingDirections() const { return {}; }

int GridFlowLayout::heightForWidth(int width) const { return doLayout(QRect(0, 0, width, 0), false); }

void GridFlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    doLayout(rect, true);
}

QSize GridFlowLayout::sizeHint() const { return minimumSize(); }

QSize GridFlowLayout::minimumSize() const
{
    QSize s(m_minWidth, 0);
    for (const QLayoutItem *item : m_items)
        s = s.expandedTo(QSize(m_minWidth, item->minimumSize().height()));
    const QMargins m = contentsMargins();
    return s + QSize(m.left() + m.right(), m.top() + m.bottom());
}

void GridFlowLayout::clear()
{
    while (QLayoutItem *item = takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
}

int GridFlowLayout::doLayout(const QRect &rect, bool apply) const
{
    const QMargins m = contentsMargins();
    const QRect r = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
    QList<QLayoutItem *> visible;
    for (QLayoutItem *item : m_items)
        if (!item->widget() || item->widget()->isVisibleTo(parentWidget()))
            visible.append(item);
    if (visible.isEmpty())
        return m.top() + m.bottom();

    const int cols = std::max(1, (r.width() + m_spacing) / (m_minWidth + m_spacing));
    const int itemW = std::max(1, (r.width() - (cols - 1) * m_spacing) / cols);
    int y = r.top();
    for (int start = 0; start < visible.size(); start += cols) {
        int rowH = 0;
        for (int c = 0; c < cols && start + c < visible.size(); ++c) {
            QLayoutItem *item = visible[start + c];
            const int h = item->hasHeightForWidth() ? item->heightForWidth(itemW) : item->sizeHint().height();
            rowH = std::max(rowH, h);
        }
        if (apply) {
            for (int c = 0; c < cols && start + c < visible.size(); ++c)
                visible[start + c]->setGeometry(QRect(r.left() + c * (itemW + m_spacing), y, itemW, rowH));
        }
        y += rowH + m_spacing;
    }
    return y - m_spacing - rect.top() + m.bottom();
}

} // namespace r6
