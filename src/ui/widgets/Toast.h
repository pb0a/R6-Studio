#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QWidget>

class QLabel;
class QTimer;

namespace r6 {

enum class ToastType { Info = 0, Success = 1, Warning = 2, Error = 3 };

class Toast : public QWidget
{
    Q_OBJECT
public:
    Toast(ToastType type, const QString &title, const QString &message, int durationMs, QWidget *host);
    void dismiss();
Q_SIGNALS:
    void closed(Toast *self);
protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    ToastType m_type;
    QTimer *m_timer;
    bool m_closing = false;
};

/// Stacks success / warning / error notifications in the bottom-right corner, above the navigation.
class ToastManager : public QObject
{
    Q_OBJECT
public:
    explicit ToastManager(QWidget *host);
    void show(ToastType type, const QString &title, const QString &message = QString());
    void setBottomOffset(int px) { m_bottom = px; }
    void setDurationSeconds(int s) { m_seconds = s; }
protected:
    bool eventFilter(QObject *o, QEvent *e) override;
private:
    void layoutToasts();
    QWidget *m_host;
    QList<QPointer<Toast>> m_toasts;
    int m_bottom = 90;
    int m_seconds = 4;
};

} // namespace r6
