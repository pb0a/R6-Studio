#include "ui/widgets/AnimatedStack.h"

#include "ui/theme/ThemeManager.h"

#include <QEasingCurve>
#include <QPainter>
#include <QVariantAnimation>

namespace r6 {

namespace {

/// Paints the outgoing page's snapshot with decreasing opacity over the live new page.
class FadeOverlay : public QWidget
{
public:
    FadeOverlay(QWidget *parent, QPixmap from) : QWidget(parent), m_from(std::move(from))
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setGeometry(parent->rect());
    }
    void setOpacity(qreal o)
    {
        m_opacity = o;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setOpacity(m_opacity);
        p.drawPixmap(0, 0, m_from);
    }

private:
    QPixmap m_from;
    qreal m_opacity = 1.0;
};

} // namespace

AnimatedStack::AnimatedStack(QWidget *parent) : QStackedWidget(parent) {}

void AnimatedStack::slideTo(int index)
{
    if (index == currentIndex() || index < 0 || index >= count())
        return;
    auto *tm = ThemeManager::instance();
    // Rapid switching: drop any running fade instead of queueing.
    if (m_anim)
        m_anim->stop();
    if (m_overlay)
        delete m_overlay.data();
    if (!isVisible() || !currentWidget() || (tm && !tm->animationsEnabled())) {
        setCurrentIndex(index);
        return;
    }
    const QPixmap from = currentWidget()->grab();
    setCurrentIndex(index); // the new page is live immediately
    auto *overlay = new FadeOverlay(this, from);
    overlay->show();
    overlay->raise();
    m_overlay = overlay;

    auto *anim = new QVariantAnimation(this);
    anim->setDuration(140);
    anim->setStartValue(1.0);
    anim->setEndValue(0.0);
    anim->setEasingCurve(QEasingCurve::OutQuad);
    connect(anim, &QVariantAnimation::valueChanged, overlay, [overlay](const QVariant &v) { overlay->setOpacity(v.toReal()); });
    connect(anim, &QVariantAnimation::finished, overlay, &QObject::deleteLater);
    m_anim = anim;
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace r6
