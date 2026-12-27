#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QWidget>

class QVariantAnimation;

namespace r6 {

/// The application's main navigation: the tabs along the bottom of the window, an icon with
/// its name under it. Custom painted and flat; the only marker is a line on top of the
/// current tab, which slides over when the tab changes.
class BottomNavBar : public QWidget
{
    Q_OBJECT
public:
    struct Item
    {
        int id = 0; ///< page this tab opens
        QString icon;
        QString label; ///< empty: only the icon
        QString shortLabel; ///< used where `label` does not fit
        QString tooltip;
    };

    explicit BottomNavBar(const QList<Item> &items, QWidget *parent = nullptr);

    int current() const { return m_current; } ///< id of the current tab
    void setCurrent(int id, bool animate = true);
    /// Marks a tab that needs the user's attention with a dot.
    void setAttention(int id, bool on);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    static constexpr int kHeight = 66;

Q_SIGNALS:
    void currentChanged(int id);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    bool event(QEvent *e) override;

private:
    int indexOf(int id) const;
    int namedTabs() const;
    QRectF tabRect(int index) const;
    int tabAt(const QPoint &p) const;
    void activate(int index);

    QList<Item> m_items;
    QSet<int> m_attention;
    int m_current = 0;
    int m_hover = -1;
    bool m_showFocus = false; ///< reached with the keyboard
    qreal m_markerX = 0; ///< animated left edge of the current tab
    QVariantAnimation *m_anim;
};

} // namespace r6
