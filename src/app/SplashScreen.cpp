#include "app/SplashScreen.h"

#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QGuiApplication>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QVBoxLayout>

namespace r6 {

SplashScreen::SplashScreen() : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::SplashScreen)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedSize(460, 360);
    ThemeManager::instance()->registerRoot(this);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(30, 40, 30, 34);
    l->setSpacing(10);
    l->setAlignment(Qt::AlignCenter);
    l->addWidget(ui::appIcon(150), 0, Qt::AlignHCenter);
    l->addSpacing(8);
    auto *title = ui::label(QStringLiteral("R6 Studio"));
    QFont f = title->font();
    f.setPointSizeF(22);
    f.setWeight(QFont::ExtraBold);
    title->setFont(f);
    title->setAlignment(Qt::AlignCenter);
    l->addWidget(title);
    m_status = ui::label(QStringLiteral("Starting..."), QStringLiteral("muted"));
    m_status->setAlignment(Qt::AlignCenter);
    l->addWidget(m_status);
    if (QScreen *s = QGuiApplication::primaryScreen())
        move(s->availableGeometry().center() - rect().center());
}

void SplashScreen::setStatus(const QString &text) { m_status->setText(text); }

void SplashScreen::finish(QWidget *main)
{
    Q_UNUSED(main)
    auto *anim = new QPropertyAnimation(this, "windowOpacity", this);
    anim->setDuration(260);
    anim->setStartValue(1.0);
    anim->setEndValue(0.0);
    connect(anim, &QPropertyAnimation::finished, this, [this] {
        hide();
        deleteLater();
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void SplashScreen::paintEvent(QPaintEvent *)
{
    auto *tm = ThemeManager::instance();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(8, 8, -8, -8);
    const qreal corner = tm->corner(28);
    for (int i = 6; i >= 1; --i) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 14 * (7 - i)));
        p.drawRoundedRect(r.adjusted(-i, -i + 3, i, i + 3), corner + i, corner + i);
    }
    QPainterPath path;
    path.addRoundedRect(r, corner, corner);
    p.fillPath(path, tm->color(ColorRole::Background));
    p.setPen(QPen(tm->color(ColorRole::Border), 1));
    p.drawPath(path);
}

} // namespace r6
