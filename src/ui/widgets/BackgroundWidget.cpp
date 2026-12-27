#include "ui/widgets/BackgroundWidget.h"

#include "core/appearance/StyleSheet.h"
#include "ui/theme/ThemeManager.h"

#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QPaintEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <vector>

namespace r6 {

BackgroundWidget::BackgroundWidget(QWidget *parent) : QWidget(parent), m_debounce(new QTimer(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(120);
    connect(m_debounce, &QTimer::timeout, this, &BackgroundWidget::requestRender);
    if (auto *tm = ThemeManager::instance()) {
        connect(tm, &ThemeManager::changed, this, qOverload<>(&QWidget::update));
        connect(tm, &ThemeManager::backgroundChanged, this, &BackgroundWidget::settingsChanged);
    }
    settingsChanged();
}

QImage BackgroundWidget::loadScaled(const QString &path, const QSize &maxSize)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && (sz.width() > maxSize.width() || sz.height() > maxSize.height()))
        reader.setScaledSize(sz.scaled(maxSize, Qt::KeepAspectRatioByExpanding).boundedTo(sz));
    return reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void BackgroundWidget::settingsChanged()
{
    auto *tm = ThemeManager::instance();
    if (!tm)
        return;
    const BackgroundSettings &s = tm->settings().background;
    if (!s.enabled()) {
        m_source = QImage();
        m_sourcePath.clear();
        m_cache = QPixmap();
        m_rendered = s;
        ++m_generation;
        update();
        return;
    }
    if (s.path != m_sourcePath || s.layoutDiffers(m_rendered) || m_cache.isNull())
        requestRender(); // decode (if needed) + compose off the UI thread
    else
        update();        // opacity / dim are applied while painting
}

void BackgroundWidget::resizeEvent(QResizeEvent *)
{
    if (!m_sourcePath.isEmpty())
        m_debounce->start();
}

void BackgroundWidget::requestRender()
{
    auto *tm = ThemeManager::instance();
    if (!tm || !tm->settings().background.enabled())
        return;
    const BackgroundSettings s = tm->settings().background;
    const qreal dpr = devicePixelRatioF();
    const QSize wanted = size();
    const QSize target = wanted * dpr;
    QSize screenMax(3840, 2160);
    if (const QScreen *scr = screen())
        screenMax = (scr->size() * scr->devicePixelRatio()).expandedTo(QSize(1280, 720));
    const QImage source = (s.path == m_sourcePath) ? m_source : QImage();
    const int generation = ++m_generation;

    auto *watcher = new QFutureWatcher<QPair<QImage, QImage>>(this);
    connect(watcher, &QFutureWatcher<QPair<QImage, QImage>>::finished, this, [this, watcher, generation, s, dpr, wanted] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (generation != m_generation)
            return; // a newer request superseded this one
        m_source = result.first;
        m_sourcePath = s.path;
        m_cache = QPixmap::fromImage(result.second);
        m_cache.setDevicePixelRatio(dpr);
        m_cacheSize = wanted;
        m_rendered = s;
        update();
        if (wanted != size())
            m_debounce->start(); // the window changed size while the picture was still loading
    });
    watcher->setFuture(QtConcurrent::run([s, source, target, screenMax, dpr]() -> QPair<QImage, QImage> {
        QImage src = source.isNull() ? loadScaled(s.path, screenMax) : source;
        return {src, compose(src, target, s.mode, s.position, int(s.blur * dpr))};
    }));
}

QImage BackgroundWidget::blurred(const QImage &input, int radius)
{
    if (radius <= 0 || input.isNull())
        return input;
    QImage img = input.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width(), h = img.height();
    std::vector<uint32_t> tmp(size_t(std::max(w, h)));
    // Three box-blur passes approximate a Gaussian blur.
    for (int pass = 0; pass < 3; ++pass) {
        for (int dir = 0; dir < 2; ++dir) {
            const int lines = dir == 0 ? h : w;
            const int len = dir == 0 ? w : h;
            for (int line = 0; line < lines; ++line) {
                auto px = [&](int i) -> uint32_t & {
                    return dir == 0 ? reinterpret_cast<uint32_t *>(img.scanLine(line))[i] : reinterpret_cast<uint32_t *>(img.scanLine(i))[line];
                };
                int sum[4] = {0, 0, 0, 0};
                const int win = radius * 2 + 1;
                for (int i = -radius; i <= radius; ++i) {
                    const uint32_t c = px(std::clamp(i, 0, len - 1));
                    sum[0] += (c >> 24) & 0xff; sum[1] += (c >> 16) & 0xff; sum[2] += (c >> 8) & 0xff; sum[3] += c & 0xff;
                }
                for (int i = 0; i < len; ++i) {
                    tmp[size_t(i)] = (uint32_t(sum[0] / win) << 24) | (uint32_t(sum[1] / win) << 16) | (uint32_t(sum[2] / win) << 8) | uint32_t(sum[3] / win);
                    const uint32_t out = px(std::clamp(i - radius, 0, len - 1));
                    const uint32_t in = px(std::clamp(i + radius + 1, 0, len - 1));
                    sum[0] += int((in >> 24) & 0xff) - int((out >> 24) & 0xff);
                    sum[1] += int((in >> 16) & 0xff) - int((out >> 16) & 0xff);
                    sum[2] += int((in >> 8) & 0xff) - int((out >> 8) & 0xff);
                    sum[3] += int(in & 0xff) - int(out & 0xff);
                }
                for (int i = 0; i < len; ++i)
                    px(i) = tmp[size_t(i)];
            }
        }
    }
    return img;
}

QImage BackgroundWidget::compose(const QImage &source, const QSize &size, const QString &mode, const QString &position, int blur)
{
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (source.isNull() || size.isEmpty())
        return out;
    QSize target;
    if (mode == QLatin1String("stretch"))
        target = size;
    else
        target = source.size().scaled(size, mode == QLatin1String("contain") ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding);
    // Blur at reduced resolution for speed, then scale up.
    QImage scaled;
    if (blur > 0) {
        const qreal factor = 0.35;
        QImage small = source.scaled(target * factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        small = blurred(small, std::max(1, int(blur * factor)));
        scaled = small.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
        scaled = source.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    const int freeX = size.width() - scaled.width();
    const int freeY = size.height() - scaled.height();
    int x = freeX / 2, y = freeY / 2;
    if (position.contains(QLatin1String("left"))) x = 0;
    if (position.contains(QLatin1String("right"))) x = freeX;
    if (position.contains(QLatin1String("top"))) y = 0;
    if (position.contains(QLatin1String("bottom"))) y = freeY;
    QPainter p(&out);
    p.drawImage(QPoint(x, y), scaled);
    return out;
}

void BackgroundWidget::paintEvent(QPaintEvent *e)
{
    auto *tm = ThemeManager::instance();
    QPainter p(this);
    p.setClipRegion(e->region());
    if (!tm) {
        p.fillRect(rect(), Qt::black);
        return;
    }
    const QColor bg = tm->color(ColorRole::Background);
    p.fillRect(e->rect(), bg);

    const auto &s = tm->settings().background;
    if (!m_cache.isNull() && s.enabled()) {
        p.setOpacity(s.opacity);
        if (m_cacheSize == size())
            p.drawPixmap(0, 0, m_cache);
        else
            p.drawPixmap(rect(), m_cache);
        p.setOpacity(1.0);
        p.fillRect(e->rect(), color::withAlpha(bg, s.dim));
    }
}

} // namespace r6
