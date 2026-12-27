#pragma once

#include "core/sensitivity/SensitivityProfile.h"

#include <QList>
#include <QString>
#include <QStyledItemDelegate>
#include <QWidget>
#include <array>

class QLabel;

namespace r6::ui {

/// Condensed, bold font for big numbers. `points` is the size at 100 %.
QFont numberFont(double points, int weight = 700);
/// The quiet bar colour of charts, and the stronger one for thin bars.
QColor barColor();
QColor thinBarColor();

/// One column per scope with its aim-down-sights slider value.
class ScopeBars : public QWidget
{
    Q_OBJECT
public:
    struct Bar
    {
        QString label;
        double value = 0;
        QString note; ///< smaller, below the label
    };
    explicit ScopeBars(QWidget *parent = nullptr);
    void setBars(const QList<Bar> &bars);
    QSize sizeHint() const override { return {560, 132}; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QList<Bar> m_bars;
};

/// Two bars over a centimetre ruler: how far the mouse moves for one full turn, now and new.
class TravelRuler : public QWidget
{
    Q_OBJECT
public:
    explicit TravelRuler(QWidget *parent = nullptr);
    /// Values <= 0 hide that bar.
    void setTravel(double nowCm, double newCm);
    QSize sizeHint() const override { return {600, 118}; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    double m_now = 0;
    double m_new = 0;
};

/// Mouse travel for one full turn from the hip and with every scope, one line per set of values:
///
///          Hipfire    1.0x    2.5x ...
///     Now  38.1 cm  44.6 cm  61.0 cm
class TurnTable : public QWidget
{
    Q_OBJECT
public:
    explicit TurnTable(QWidget *parent = nullptr);
    /// At most two lines. The name may be empty when there is only one; the last line stands out.
    void setLines(const QList<QPair<QString, SensitivityProfile>> &lines);
private:
    static constexpr int kColumns = kScopeCount + 1;
    std::array<std::array<QLabel *, kColumns + 1>, 2> m_cells{};
    QLabel *m_hint;
};

/// Paints a table cell as a thin bar with the distance for one full turn behind it.
class TravelDelegate : public QStyledItemDelegate
{
public:
    enum Role { TravelRole = Qt::UserRole + 1, LongestRole, MineRole };
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

} // namespace r6::ui
