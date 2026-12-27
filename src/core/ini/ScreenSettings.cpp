#include "core/ini/ScreenSettings.h"

#include "core/ini/IniDocument.h"
#include "core/ini/SiegeKeys.h"

#include <QRegularExpression>
#include <array>
#include <cmath>

namespace r6 {

namespace {

/// The game's menu order, starting at AspectRatio=2.
constexpr std::array<const char *, 8> kRatios{"5:4", "4:3", "3:2", "16:10", "5:3", "16:9", "19:10", "21:9"};

double ratioOf(const QString &text)
{
    const QStringList parts = text.trimmed().split(QLatin1Char(':'));
    if (parts.size() == 2)
        return parts[1].toDouble() > 0 ? parts[0].toDouble() / parts[1].toDouble() : 0;
    return parts.size() == 1 ? parts[0].toDouble() : 0;
}

std::optional<double> number(const IniDocument &doc, const QString &key)
{
    auto v = doc.value(keys::DisplaySettings, key);
    if (!v)
        v = doc.findValue(key);
    bool ok = false;
    const double d = v ? v->trimmed().toDouble(&ok) : 0;
    return ok ? std::optional<double>(d) : std::nullopt;
}

} // namespace

ScreenSettings ScreenSettings::fromIni(const IniDocument &doc)
{
    ScreenSettings s;
    s.fov = number(doc, keys::Fov);
    const int w = int(number(doc, keys::ResolutionWidth).value_or(0)), h = int(number(doc, keys::ResolutionHeight).value_or(0));
    if (w > 0 && h > 0)
        s.resolution = QSize(w, h);
    if (const auto m = number(doc, keys::WindowMode))
        s.windowMode = int(*m);
    if (const auto a = number(doc, keys::AspectRatio))
        s.aspect = int(*a);
    return s;
}

QList<IniValue> ScreenSettings::toIniValues() const
{
    QList<IniValue> out;
    if (fov)
        out.append({keys::DisplaySettings, keys::Fov, QString::number(*fov, 'f', 6)});
    if (!resolution.isEmpty()) {
        out.append({keys::DisplaySettings, keys::ResolutionWidth, QString::number(resolution.width())});
        out.append({keys::DisplaySettings, keys::ResolutionHeight, QString::number(resolution.height())});
    }
    if (windowMode)
        out.append({keys::DisplaySettings, keys::WindowMode, QString::number(*windowMode)});
    if (aspect)
        out.append({keys::DisplaySettings, keys::AspectRatio, QString::number(*aspect)});
    return out;
}

QString ScreenSettings::windowModeName(int mode)
{
    switch (mode) {
    case Fullscreen: return QStringLiteral("Fullscreen");
    case Window: return QStringLiteral("Window");
    case Borderless: return QStringLiteral("Borderless window");
    default: return {};
    }
}

QString ScreenSettings::aspectName(int aspect)
{
    if (aspect == AsScreen)
        return QStringLiteral("Same as the screen");
    if (aspect == AsResolution)
        return QStringLiteral("Same as the resolution");
    return aspect >= FirstRatio && aspect <= LastRatio ? QString::fromLatin1(kRatios[aspect - FirstRatio]) : QString();
}

std::optional<int> ScreenSettings::aspectFor(const QString &ratio)
{
    const double wanted = ratioOf(ratio);
    for (int i = 0; wanted > 0 && i < int(kRatios.size()); ++i)
        if (std::abs(ratioOf(QString::fromLatin1(kRatios[i])) - wanted) < 0.004)
            return FirstRatio + i;
    return std::nullopt;
}

QString ScreenSettings::sizeText(const QSize &size)
{
    return size.isEmpty() ? QString() : QStringLiteral("%1 x %2").arg(size.width()).arg(size.height());
}

QSize ScreenSettings::sizeFrom(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(\\d{3,5})\\s*[x*\u00d7]\\s*(\\d{3,5})\\b"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    const QSize s(m.captured(1).toInt(), m.captured(2).toInt());
    return m.hasMatch() && s.width() >= 640 && s.height() >= 480 && s.width() <= 16384 && s.height() <= 16384 ? s : QSize();
}

double ScreenSettings::pictureRatio(const QSize &screen) const
{
    const int a = aspect.value_or(AsScreen);
    if (a >= FirstRatio && a <= LastRatio)
        return ratioOf(QString::fromLatin1(kRatios[a - FirstRatio]));
    const QSize s = a == AsResolution && !resolution.isEmpty() ? resolution : screen;
    return s.isEmpty() ? 16.0 / 9.0 : double(s.width()) / s.height();
}

} // namespace r6
