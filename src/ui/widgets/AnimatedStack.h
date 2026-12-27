#pragma once

#include <QPixmap>
#include <QPointer>
#include <QStackedWidget>

class QVariantAnimation;

namespace r6 {

/// QStackedWidget with an instant switch plus a short cross-fade.
/// The new page is shown and interactive immediately; only a snapshot of the
/// old page fades out on top of it (mouse events pass through).
class AnimatedStack : public QStackedWidget
{
    Q_OBJECT
public:
    explicit AnimatedStack(QWidget *parent = nullptr);
    void slideTo(int index);
    bool isAnimating() const { return !m_overlay.isNull(); }

private:
    QPointer<QWidget> m_overlay;
    QPointer<QVariantAnimation> m_anim;
};

} // namespace r6
