#include "ui/theme/Icons.h"

#include <QHash>
#include <QPainter>
#include <QSvgRenderer>

namespace r6::icons {

namespace {

// Inner SVG markup for each icon (stroke = currentColor unless filled explicitly).
const QHash<QString, QString> &library()
{
    static const QHash<QString, QString> lib = {
        {QStringLiteral("home"), QStringLiteral("<path d='M3.5 10.5 12 3.5l8.5 7V19a1.5 1.5 0 0 1-1.5 1.5h-4v-6h-6v6H5A1.5 1.5 0 0 1 3.5 19z'/>")},
        {QStringLiteral("ini"), QStringLiteral("<path d='M6 2.5h8l5 5V20a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 5 20V4a1.5 1.5 0 0 1 1-1.5z'/><path d='M14 2.5V7.5h5'/><path d='M8.5 12h7M8.5 15.5h7M8.5 19h4'/><circle cx='11' cy='12' r='1.1' fill='currentColor'/><circle cx='13.5' cy='15.5' r='1.1' fill='currentColor'/>")},
        {QStringLiteral("sliders"), QStringLiteral("<path d='M4 7h9M17 7h3M4 17h3M11 17h9'/><circle cx='15' cy='7' r='2'/><circle cx='9' cy='17' r='2'/>")},
        {QStringLiteral("crosshair"), QStringLiteral("<circle cx='12' cy='12' r='7.5'/><path d='M12 1.5v5M12 17.5v5M1.5 12h5M17.5 12h5'/><circle cx='12' cy='12' r='1.3' fill='currentColor'/>")},
        {QStringLiteral("trophy"), QStringLiteral("<path d='M8 3.5h8v6a4 4 0 0 1-8 0z'/><path d='M8 5.5H5a3 3 0 0 0 3 4.5M16 5.5h3a3 3 0 0 1-3 4.5'/><path d='M12 13.5v3.5M8.5 20.5h7M9.5 17h5l.5 3.5h-6z'/>")},
        {QStringLiteral("layers"), QStringLiteral("<path d='M12 3 2.5 8 12 13l9.5-5z'/><path d='M2.5 12.5 12 17.5l9.5-5'/><path d='M2.5 16.5 12 21.5l9.5-5'/>")},
        {QStringLiteral("palette"), QStringLiteral("<path d='M12 3a9 9 0 1 0 0 18c1.2 0 2-.9 2-2 0-.6-.2-1-.5-1.4-.3-.3-.5-.8-.5-1.3 0-1.1.9-2 2-2h2.3A4.7 4.7 0 0 0 22 9.7C22 6 17.5 3 12 3z'/><circle cx='7.5' cy='11' r='1.3' fill='currentColor'/><circle cx='10' cy='7' r='1.3' fill='currentColor'/><circle cx='15' cy='7' r='1.3' fill='currentColor'/>")},
        {QStringLiteral("settings"), QStringLiteral("<circle cx='12' cy='12' r='6.3'/><circle cx='12' cy='12' r='2.4'/>"
                                                     "<g fill='currentColor' stroke='none'>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(45 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(90 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(135 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(180 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(225 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(270 12 12)'/>"
                                                     "<rect x='10.6' y='1.6' width='2.8' height='4' rx='.9' transform='rotate(315 12 12)'/></g>")},
        {QStringLiteral("search"), QStringLiteral("<circle cx='10.5' cy='10.5' r='6.5'/><path d='M15.5 15.5 21 21'/>")},
        {QStringLiteral("plus"), QStringLiteral("<path d='M12 5v14M5 12h14'/>")},
        {QStringLiteral("import"), QStringLiteral("<path d='M12 3.5v11M7.5 10l4.5 4.5 4.5-4.5'/><path d='M4 16.5v3a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-3'/>")},
        {QStringLiteral("export"), QStringLiteral("<path d='M12 14.5v-11M7.5 8 12 3.5 16.5 8'/><path d='M4 16.5v3a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-3'/>")},
        {QStringLiteral("copy"), QStringLiteral("<rect x='8.5' y='8.5' width='12' height='12' rx='2'/><path d='M15.5 8.5V5.5a2 2 0 0 0-2-2h-8a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h3'/>")},
        {QStringLiteral("more"), QStringLiteral("<path stroke-width='2.6' d='M5 12h.01M12 12h.01M19 12h.01'/>")},
        {QStringLiteral("trash"), QStringLiteral("<path d='M4 6.5h16M10 11v6M14 11v6'/><path d='M6 6.5l1 13a1.5 1.5 0 0 0 1.5 1.5h7a1.5 1.5 0 0 0 1.5-1.5l1-13'/><path d='M9 6.5v-3h6v3'/>")},
        {QStringLiteral("edit"), QStringLiteral("<path d='M4 20h4L19 9a2.1 2.1 0 0 0-3-3L5 17z'/><path d='M14 7l3 3'/>")},
        {QStringLiteral("star"), QStringLiteral("<path d='M12 3.3l2.7 5.5 6 .9-4.4 4.2 1 6-5.3-2.8-5.3 2.8 1-6-4.4-4.2 6-.9z'/>")},
        {QStringLiteral("star-filled"), QStringLiteral("<path fill='currentColor' d='M12 3.3l2.7 5.5 6 .9-4.4 4.2 1 6-5.3-2.8-5.3 2.8 1-6-4.4-4.2 6-.9z'/>")},
        {QStringLiteral("folder"), QStringLiteral("<path d='M3 6.5A1.5 1.5 0 0 1 4.5 5h4.2l2 2.2h8.8A1.5 1.5 0 0 1 21 8.7v9.8a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 18.5z'/>")},
        {QStringLiteral("refresh"), QStringLiteral("<path d='M20 12a8 8 0 1 1-2.4-5.7'/><path d='M20 4.5v5h-5'/>")},
        {QStringLiteral("reset"), QStringLiteral("<path d='M4 12a8 8 0 1 0 2.4-5.7'/><path d='M4 4.5v5h5'/>")},
        {QStringLiteral("check"), QStringLiteral("<path d='M5 12.5l4.5 4.5L19 7.5'/>")},
        {QStringLiteral("check-circle"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M8 12.3l2.8 2.8L16.2 9.6'/>")},
        {QStringLiteral("warning"), QStringLiteral("<path d='M12 3.5 2.5 20h19z'/><path d='M12 10v4.5'/><circle cx='12' cy='17.2' r='.9' fill='currentColor'/>")},
        {QStringLiteral("error"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M9 9l6 6M15 9l-6 6'/>")},
        {QStringLiteral("question"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M9.4 9.4a2.6 2.6 0 1 1 3.7 2.4c-.8.4-1.1.9-1.1 1.8'/><circle cx='12' cy='16.6' r='.9' fill='currentColor'/>")},
        {QStringLiteral("info"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M12 11v5.5'/><circle cx='12' cy='7.8' r='.9' fill='currentColor'/>")},
        {QStringLiteral("close"), QStringLiteral("<path d='M6 6l12 12M18 6 6 18'/>")},
        {QStringLiteral("chevron-down"), QStringLiteral("<path d='M6 9l6 6 6-6'/>")},
        {QStringLiteral("chevron-right"), QStringLiteral("<path d='M9 6l6 6-6 6'/>")},
        {QStringLiteral("history"), QStringLiteral("<path d='M3.5 12a8.5 8.5 0 1 0 2.5-6'/><path d='M3.5 4v4.5H8'/><path d='M12 7.5V12l3 2'/>")},
        {QStringLiteral("compare"), QStringLiteral("<rect x='3' y='4' width='7.5' height='16' rx='1.5'/><rect x='13.5' y='4' width='7.5' height='16' rx='1.5'/><path d='M5.5 8.5h2.5M5.5 12h2.5M16 12h2.5M16 15.5h2.5'/>")},
        {QStringLiteral("swap"), QStringLiteral("<path d='M7 4 3 8l4 4M3 8h14M17 12l4 4-4 4M21 16H7'/>")},
        {QStringLiteral("mouse"), QStringLiteral("<rect x='6' y='2.5' width='12' height='19' rx='6'/><path d='M12 6.5v4'/>")},
        {QStringLiteral("bolt"), QStringLiteral("<path d='M13 2.5 4.5 13.5h6.5l-1 8 8.5-11h-6.5z'/>")},
        {QStringLiteral("upload"), QStringLiteral("<path d='M7 18.5a4.5 4.5 0 0 1-.6-9 6 6 0 0 1 11.4 1.4 3.8 3.8 0 0 1 .2 7.6'/><path d='M12 12v8.5M9 15l3-3 3 3'/>")},
        {QStringLiteral("arrow-right"), QStringLiteral("<path d='M4.5 12h15M13.5 6l6 6-6 6'/>")},
        {QStringLiteral("tag"), QStringLiteral("<path d='M3.5 12.2V4.5a1 1 0 0 1 1-1h7.7l8.8 8.8-8.7 8.7z'/><circle cx='8' cy='8' r='1.5'/>")},
        {QStringLiteral("link"), QStringLiteral("<path d='M14 4h6v6M20 4l-9 9'/><path d='M18 14v5a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 4 19V8a1.5 1.5 0 0 1 1.5-1.5H10'/>")},
        {QStringLiteral("image"), QStringLiteral("<rect x='3' y='4' width='18' height='16' rx='2'/><circle cx='9' cy='10' r='2'/><path d='M21 16.5l-5-5-9 8.5'/>")},
        {QStringLiteral("user"), QStringLiteral("<circle cx='12' cy='8' r='4'/><path d='M4 21a8 8 0 0 1 16 0'/>")},
        {QStringLiteral("globe"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M3 12h18M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18'/>")},
        {QStringLiteral("shield"), QStringLiteral("<path d='M12 3l8 3v6c0 5-3.5 8-8 9-4.5-1-8-4-8-9V6z'/><path d='M8.5 12l2.5 2.5 4.5-5'/>")},
        {QStringLiteral("monitor"), QStringLiteral("<rect x='2.5' y='4' width='19' height='13' rx='2'/><path d='M8 21h8M12 17v4'/>")},
        {QStringLiteral("sparkles"), QStringLiteral("<path d='M11 3l1.8 4.7 4.7 1.8-4.7 1.8L11 16l-1.8-4.7L4.5 9.5l4.7-1.8z'/><path d='M18.5 14.5l.8 2 2 .8-2 .8-.8 2-.8-2-2-.8 2-.8z'/>")},
        {QStringLiteral("calculator"), QStringLiteral("<rect x='5' y='2.5' width='14' height='19' rx='2'/><path d='M8 6.5h8'/><circle cx='8.5' cy='11' r='.9' fill='currentColor'/><circle cx='12' cy='11' r='.9' fill='currentColor'/><circle cx='15.5' cy='11' r='.9' fill='currentColor'/><circle cx='8.5' cy='14.5' r='.9' fill='currentColor'/><circle cx='12' cy='14.5' r='.9' fill='currentColor'/><circle cx='15.5' cy='14.5' r='.9' fill='currentColor'/><path d='M8 18h8'/>")},
        {QStringLiteral("save"), QStringLiteral("<path d='M5 3.5h11l3.5 3.5v12a1.5 1.5 0 0 1-1.5 1.5H5A1.5 1.5 0 0 1 3.5 19V5A1.5 1.5 0 0 1 5 3.5z'/><path d='M7.5 3.5v5h8v-5M7.5 20.5v-6.5h9v6.5'/>")},
        {QStringLiteral("more"), QStringLiteral("<circle cx='5.5' cy='12' r='1.4' fill='currentColor'/><circle cx='12' cy='12' r='1.4' fill='currentColor'/><circle cx='18.5' cy='12' r='1.4' fill='currentColor'/>")},
        {QStringLiteral("filter"), QStringLiteral("<path d='M3.5 5h17l-6.5 7.5V19l-4 2v-8.5z'/>")},
        {QStringLiteral("gauge"), QStringLiteral("<path d='M4 17a8 8 0 1 1 16 0'/><path d='M12 17l4-5'/><circle cx='12' cy='17' r='1.3' fill='currentColor'/>")},
        {QStringLiteral("desktop"), QStringLiteral("<rect x='3' y='3.5' width='18' height='12.5' rx='2'/><path d='M3 12.5h18M9 20.5h6M12 16v4.5'/>")},
        {QStringLiteral("database"), QStringLiteral("<ellipse cx='12' cy='5.5' rx='7.5' ry='2.8'/><path d='M4.5 5.5v13c0 1.5 3.4 2.8 7.5 2.8s7.5-1.3 7.5-2.8v-13M4.5 12c0 1.5 3.4 2.8 7.5 2.8s7.5-1.3 7.5-2.8'/>")},
        {QStringLiteral("book"), QStringLiteral("<path d='M4 4.5A1.5 1.5 0 0 1 5.5 3H20v15H5.5A1.5 1.5 0 0 0 4 19.5z'/><path d='M4 19.5A1.5 1.5 0 0 0 5.5 21H20'/><path d='M8 7.5h8M8 11h6'/>")},
    };
    return lib;
}

} // namespace

bool exists(const QString &name) { return library().contains(name); }

QPixmap pixmap(const QString &name, const QColor &color, int size, qreal dpr)
{
    static QHash<QString, QPixmap> cache;
    const QString key = QStringLiteral("%1|%2|%3|%4").arg(name, color.name(QColor::HexArgb)).arg(size).arg(dpr);
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return *it;

    QString inner = library().value(name, library().value(QStringLiteral("info")));
    const QString svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='currentColor' "
                                       "stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>%1</svg>")
                            .arg(inner)
                            .replace(QStringLiteral("currentColor"), color.name(QColor::HexRgb));
    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pm(QSize(size, size) * dpr);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        if (color.alpha() < 255)
            p.setOpacity(color.alphaF());
        renderer.render(&p);
    }
    pm.setDevicePixelRatio(dpr);
    if (cache.size() > 800)
        cache.clear();
    cache.insert(key, pm);
    return pm;
}

QIcon icon(const QString &name, const QColor &color, int size)
{
    QIcon ic;
    ic.addPixmap(pixmap(name, color, size, 1.0));
    ic.addPixmap(pixmap(name, color, size, 2.0));
    return ic;
}

} // namespace r6::icons
