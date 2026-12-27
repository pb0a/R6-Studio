#include "ui/widgets/Toast.h"

#include "core/appearance/StyleSheet.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QTimer>
#include <QVBoxLayout>

namespace r6 {

namespace {
QColor typeColor(ToastType t)
{
    auto *tm = ThemeManager::instance();
    switch (t) {
    case ToastType::Success: return tm->color(ColorRole::Success);
    case ToastType::Warning: return tm->color(ColorRole::Warning);
    case ToastType::Error: return tm->color(ColorRole::Error);
    case ToastType::Info: break;
    }
    return tm->color(ColorRole::PrimaryAccent);
}
QString typeIcon(ToastType t)
{
    switch (t) {
    case ToastType::Success: return QStringLiteral("check-circle");
    case ToastType::Warning: return QStringLiteral("warning");
    case ToastType::Error: return QStringLiteral("error");
    case ToastType::Info: break;
    }
    return QStringLiteral("info");
}
} // namespace

Toast::Toast(ToastType type, const QString &title, const QString &message, int durationMs, QWidget *host)
    : QWidget(host), m_type(type), m_timer(new QTimer(this))
{
    setAttribute(Qt::WA_StyledBackground, false);
    setFixedWidth(380);
    ThemeManager::instance()->registerRoot(this);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(18, 14, 10, 14);
    l->setSpacing(12);
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(typeIcon(type), typeColor(type), 22));
    icon->setAlignment(Qt::AlignTop);
    l->addWidget(icon, 0, Qt::AlignTop);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    auto *t = ui::label(title, QStringLiteral("strong"));
    t->setWordWrap(true);
    t->setTextFormat(Qt::PlainText);
    texts->addWidget(t);
    if (!message.isEmpty()) {
        auto *m = ui::label(message, QStringLiteral("muted"));
        m->setWordWrap(true);
        m->setTextFormat(Qt::PlainText);
        texts->addWidget(m);
    }
    l->addLayout(texts, 1);
    auto *close = ui::iconButton(QStringLiteral("close"), QStringLiteral("Close"), QStringLiteral("textSecondary"), 14);
    connect(close, &QPushButton::clicked, this, &Toast::dismiss);
    l->addWidget(close, 0, Qt::AlignTop);

    auto *fx = new QGraphicsOpacityEffect(this);
    fx->setOpacity(0.0);
    setGraphicsEffect(fx);
    auto *fade = new QPropertyAnimation(fx, "opacity", this);
    fade->setDuration(220);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->start(QAbstractAnimation::DeleteWhenStopped);

    m_timer->setSingleShot(true);
    m_timer->setInterval(durationMs);
    connect(m_timer, &QTimer::timeout, this, &Toast::dismiss);
    m_timer->start();
}

void Toast::dismiss()
{
    if (m_closing)
        return;
    m_closing = true;
    auto *fx = qobject_cast<QGraphicsOpacityEffect *>(graphicsEffect());
    if (!fx) {
        Q_EMIT closed(this);
        deleteLater();
        return;
    }
    auto *fade = new QPropertyAnimation(fx, "opacity", this);
    fade->setDuration(200);
    fade->setStartValue(fx->opacity());
    fade->setEndValue(0.0);
    connect(fade, &QPropertyAnimation::finished, this, [this] {
        Q_EMIT closed(this);
        deleteLater();
    });
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void Toast::enterEvent(QEnterEvent *) { m_timer->stop(); }
void Toast::leaveEvent(QEvent *)
{
    if (!m_closing)
        m_timer->start(1800);
}

void Toast::paintEvent(QPaintEvent *)
{
    auto *tm = ThemeManager::instance();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(4, 4, -4, -4);
    const qreal corner = tm->corner(20);
    // shadow
    for (int i = 4; i >= 1; --i) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 18 * (5 - i)));
        p.drawRoundedRect(r.adjusted(-i, -i + 2, i, i + 2), corner + i, corner + i);
    }
    QPainterPath path;
    path.addRoundedRect(r, corner, corner);
    p.fillPath(path, tm->color(ColorRole::Notification));
    p.setPen(QPen(color::mix(tm->color(ColorRole::Border), typeColor(m_type), 0.35), 1));
    p.drawPath(path);
}

ToastManager::ToastManager(QWidget *host) : QObject(host), m_host(host) { host->installEventFilter(this); }

void ToastManager::show(ToastType type, const QString &title, const QString &message)
{
    auto *t = new Toast(type, title, message, m_seconds * 1000 + (type == ToastType::Error ? 3000 : 0), m_host);
    connect(t, &Toast::closed, this, [this](Toast *self) {
        m_toasts.removeAll(QPointer<Toast>(self));
        layoutToasts();
    });
    m_toasts.prepend(t);
    while (m_toasts.size() > 4) {
        if (auto old = m_toasts.takeLast())
            old->dismiss();
    }
    t->adjustSize();
    t->show();
    t->raise();
    layoutToasts();
}

void ToastManager::layoutToasts()
{
    int y = m_host->height() - m_bottom;
    for (const auto &t : m_toasts) {
        if (!t)
            continue;
        t->adjustSize();
        y -= t->height() + 4;
        t->move(m_host->width() - t->width() - 18, y);
        t->raise();
    }
}

bool ToastManager::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_host && e->type() == QEvent::Resize)
        layoutToasts();
    return QObject::eventFilter(o, e);
}

} // namespace r6
