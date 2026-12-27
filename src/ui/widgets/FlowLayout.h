#pragma once

#include <QLayout>
#include <QList>

namespace r6 {

/// Responsive card grid: as many columns as fit `minItemWidth`, items stretched to
/// share the row width evenly, rows sized to their tallest item.
class GridFlowLayout : public QLayout
{
public:
    explicit GridFlowLayout(int minItemWidth, int spacing = 14, QWidget *parent = nullptr);
    ~GridFlowLayout() override;

    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    void setGeometry(const QRect &rect) override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;

    void clear(); ///< removes and deletes every widget

private:
    int doLayout(const QRect &rect, bool apply) const;
    QList<QLayoutItem *> m_items;
    int m_minWidth;
    int m_spacing;
};

} // namespace r6
