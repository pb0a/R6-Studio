#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QFrame>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QVariant>
#include <QWidget>

class QScrollArea;
class QMimeData;
class QVariantAnimation;
class QDateTime;
class QHBoxLayout;
class QLayout;
class QVBoxLayout;
class QButtonGroup;
class QTableWidget;

namespace r6::ui {

/// Space between a page's content and the window edge.
inline constexpr int kPageMargin = 40;

// ----------------------------------------------------------------- helpers
QLabel *label(const QString &text, const QString &role = QString(), QWidget *parent = nullptr);
QLabel *badge(const QString &text, const QString &kind = QStringLiteral("neutral"));
void setBadge(QLabel *l, const QString &text, const QString &kind);
QLabel *notice(const QString &text, const QString &kind = QStringLiteral("info"));
void setNotice(QLabel *l, const QString &text, const QString &kind);
QPushButton *button(const QString &text, const QString &variant = QString(), const QString &icon = QString(), const QString &tooltip = QString());
QPushButton *iconButton(const QString &icon, const QString &tooltip, const QString &role = QStringLiteral("textSecondary"), int size = 16);
QFrame *card(QWidget *parent = nullptr);
QFrame *divider();
/// Bar along the bottom of a page: a sentence on the left, its buttons on the right.
QFrame *actionBar(QLabel *text, const QList<QWidget *> &buttons);
/// The app's own icon as a picture, sharp at this size.
QLabel *appIcon(int size);
void clearLayout(QLayout *layout);
void repolish(QWidget *w);
void setProp(QWidget *w, const char *name, const QVariant &value);
QWidget *field(const QString &caption, QWidget *input, const QString &tooltip = QString());
QScrollArea *scroll(QWidget *content);
/// A titled group of settings, without a box around it. Add its content to `body`.
QWidget *section(const QString &title, const QString &text, QVBoxLayout *&body);
/// A scrolling page body with the usual margins and a comfortable width. Add sections to `body`.
QScrollArea *page(QVBoxLayout *&body, int maxWidth = 760);
class ToggleSwitch;
/// A switch with its name and, if given, a line that explains it.
QWidget *toggleRow(ToggleSwitch *&toggle, const QString &title, const QString &text = QString());
/// The look every table shares: thin lines between rows, headers on the left, no grid.
void styleTable(QTableWidget *table);
/// "today at 16:02", "yesterday at 21:14", "on 3 Dec at 09:30".
QString whenText(const QDateTime &t);
QString num(double v, int maxDecimals = 2);
/// "1 change", "4 changes".
QString count(qsizetype n, const QString &noun);

/// Makes every number box that shows "Unknown" (a spin box's special value) editable by simply
/// typing: clicking into it selects the word and the first digit replaces it. Without this the
/// typed digits are appended to "Unknown" and rejected. Installed once on the application.
void installUnknownFieldTyping(QObject *application);
QString pct(double v, int decimals = 1);

// ----------------------------------------------------------------- widgets

/// Paints a table cell with a second, quieter line: the plain name of a setting over its name in the file.
class TwoLineDelegate : public QStyledItemDelegate
{
public:
    static constexpr int SecondLineRole = Qt::UserRole + 40;
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

/// Segmented selector for option groups, or underlined tabs (see tabs()).
class SegmentedControl : public QFrame
{
    Q_OBJECT
public:
    explicit SegmentedControl(const QStringList &items, QWidget *parent = nullptr);
    int current() const;
    void setCurrent(int index, bool emitSignal = false);
    void setItemToolTip(int index, const QString &tip);
    void setItemEnabled(int index, bool enabled);
    void setItemText(int index, const QString &text);
    /// Plain row of underlined tabs, for switching views inside a page.
    static SegmentedControl *tabs(const QStringList &items, QWidget *parent = nullptr);
Q_SIGNALS:
    void currentChanged(int index);
private:
    QButtonGroup *m_group;
};

/// Animated on/off switch.
class ToggleSwitch : public QAbstractButton
{
    Q_OBJECT
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    QVariantAnimation *m_anim;
    qreal m_pos = 0;
    bool m_hover = false;
};

/// A turning arc for "busy".
class Spinner : public QWidget
{
    Q_OBJECT
public:
    explicit Spinner(int size, QWidget *parent = nullptr);
    void setSpinning(bool on);
    QSize sizeHint() const override { return size(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVariantAnimation *m_anim;
};

/// Semi-transparent overlay with a spinner and a message, shown during long operations.
class LoadingOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit LoadingOverlay(QWidget *target);
    void showMessage(const QString &message);
    void finish();
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void paintEvent(QPaintEvent *) override;
private:
    Spinner *m_spinner;
    QLabel *m_text;
};

/// Grid of clickable colour swatches, painted in one widget (no per-swatch widgets).
class SwatchGrid : public QWidget
{
    Q_OBJECT
public:
    struct Swatch
    {
        QColor color;
        QString name;
    };
    SwatchGrid(const QList<Swatch> &swatches, int columns, int size = 22, QWidget *parent = nullptr);
    void setCurrent(const QColor &c);
    QSize sizeHint() const override;
    /// All accent family shades; `byShade` = rows of light / base / deep.
    static QList<Swatch> accentSwatches(bool byShade);
Q_SIGNALS:
    void picked(const QColor &c, const QString &name);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    bool event(QEvent *e) override;
private:
    int indexAt(const QPoint &p) const;
    QRectF rectFor(int i) const;
    QList<Swatch> m_swatches;
    int m_columns;
    int m_size;
    int m_hover = -1;
    QColor m_current;
};

/// Shows a colour and opens a swatch popup (with "More colours..." for a full picker) when clicked.
class ColorSwatchButton : public QPushButton
{
    Q_OBJECT
public:
    explicit ColorSwatchButton(QWidget *parent = nullptr);
    void setColor(const QColor &c);
    QColor color() const { return m_color; }
    void setDialogTitle(const QString &t) { m_title = t; }
Q_SIGNALS:
    void colorPicked(const QColor &c);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QColor m_color;
    QString m_title;
};

/// Drag-and-drop target that also opens a file browser when clicked.
class DropZone : public QFrame
{
    Q_OBJECT
public:
    DropZone(const QString &title, const QString &subtitle, const QStringList &extensions, QWidget *parent = nullptr);
    void setFileFilter(const QString &filter) { m_filter = filter; }
    /// Turns it into one low row: icon, two lines of text, then `buttons`.
    void makeStrip(const QList<QWidget *> &buttons, const QString &icon = QStringLiteral("ini"));
    void setTexts(const QString &title, const QString &subtitle);
    void browse();
Q_SIGNALS:
    void fileDropped(const QString &path);
    void rejected(const QString &reason);
protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    QString acceptedFile(const QMimeData *mime, QString *reason) const;
    QStringList m_ext;
    QString m_filter;
    bool m_dragOver = false;
    bool m_hover = false;
    QLabel *m_icon;
    QLabel *m_title;
    QLabel *m_subtitle;
};

/// Title + subtitle row at the top of every page, with room for actions on the right.
class PageHeader : public QWidget
{
    Q_OBJECT
public:
    PageHeader(const QString &title, const QString &subtitle, QWidget *parent = nullptr);
    QHBoxLayout *actions() const { return m_actions; }
    void setSubtitle(const QString &text);
private:
    QLabel *m_subtitle;
    QHBoxLayout *m_actions;
};

} // namespace r6::ui
