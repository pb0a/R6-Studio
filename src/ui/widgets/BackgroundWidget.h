#pragma once

#include "core/appearance/Theme.h"

#include <QImage>
#include <QPixmap>
#include <QWidget>

class QTimer;

namespace r6 {

/// Window background: theme colour with a subtle accent glow, plus the optional
/// user image (cover / contain / stretch, position, opacity, blur) and a dimming
/// layer that keeps the interface readable.
///
/// Decoding and blurring run on a worker thread; opacity and dim changes are
/// paint-time only, so dragging those sliders never re-processes the image.
class BackgroundWidget : public QWidget
{
    Q_OBJECT
public:
    explicit BackgroundWidget(QWidget *parent = nullptr);

    /// Renders an image the way the background would (used for previews and tests).
    static QImage compose(const QImage &source, const QSize &size, const QString &mode, const QString &position, int blur);
    static QImage blurred(const QImage &img, int radius);
    /// Decodes an image, downscaled so it is no larger than `maxSize` (keeps aspect ratio).
    static QImage loadScaled(const QString &path, const QSize &maxSize);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void settingsChanged();
    void requestRender();
    QImage m_source;
    QString m_sourcePath;
    BackgroundSettings m_rendered; ///< settings the current cache was rendered with
    QPixmap m_cache;
    QSize m_cacheSize;
    QTimer *m_debounce;
    int m_generation = 0;
};

} // namespace r6
