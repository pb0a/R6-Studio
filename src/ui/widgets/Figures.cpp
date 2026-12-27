#include "ui/widgets/Figures.h"

#include "core/appearance/StyleSheet.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6::ui {

namespace {
qreal corner(qreal roundest) { return ThemeManager::instance() ? ThemeManager::instance()->corner(roundest) : 0; }
QColor role(ColorRole r) { return ThemeManager::instance() ? ThemeManager::instance()->color(r) : QColor(Qt::white); }

QFont textFont(const QWidget *w, double points, int weight = QFont::Medium)
{
    QFont f = w->font();
    f.setPointSizeF(points);
    f.setWeight(QFont::Weight(weight));
    return f;
}
} // namespace

QFont numberFont(double points, int weight)
{
    QFont f(QStringList{QStringLiteral("Sofia Sans R6 Condensed"), QStringLiteral("Segoe UI")});
    f.setPointSizeF(points);
    f.setWeight(QFont::Weight(weight));
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QColor barColor()
{
    // Over a picture the quiet bars need more contrast to stay visible.
    const auto *tm = ThemeManager::instance();
    return color::mix(role(ColorRole::Button), role(ColorRole::TextSecondary), tm && tm->settings().background.enabled() ? 0.45 : 0.18);
}
QColor thinBarColor() { return color::mix(role(ColorRole::Button), role(ColorRole::TextSecondary), 0.65); }

// ----------------------------------------------------------------- ScopeBars

ScopeBars::ScopeBars(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(112);
    setMaximumWidth(900);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void ScopeBars::setBars(const QList<Bar> &bars)
{
    m_bars = bars;
    QStringList spoken;
    for (const Bar &b : bars)
        spoken << QStringLiteral("%1: %2%3").arg(b.label, num(b.value, 1), b.note.isEmpty() ? QString() : QStringLiteral(", ") + b.note);
    setAccessibleName(QStringLiteral("Aiming down sights by scope. ") + spoken.join(QStringLiteral(", ")));
    update();
}

void ScopeBars::paintEvent(QPaintEvent *)
{
    if (m_bars.isEmpty())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool notes = std::any_of(m_bars.begin(), m_bars.end(), [](const Bar &b) { return !b.note.isEmpty(); });
    constexpr qreal gap = 8, valueH = 24;
    const qreal labelH = notes ? 42 : 22;
    const qreal w = std::min(92.0, (width() - gap * (m_bars.size() - 1)) / m_bars.size());
    const qreal base = height() - labelH;
    const qreal full = base - valueH;
    const QFont valueFont = textFont(this, 11.5, QFont::Bold), labelFont = textFont(this, 10);
    double tallest = 1;
    for (const Bar &b : m_bars)
        tallest = std::max(tallest, b.value);
    for (int i = 0; i < m_bars.size(); ++i) {
        const Bar &b = m_bars[i];
        const qreal x = i * (w + gap);
        const qreal h = std::max(3.0, full * std::max(0.0, b.value / tallest));
        p.setPen(Qt::NoPen);
        p.setBrush(barColor());
        const qreal round = std::min({corner(10), w / 2, h / 2});
        p.drawRoundedRect(QRectF(x, base - h, w, h), round, round);
        p.fillRect(QRectF(x, base - round, w, round), barColor()); // flat at the bottom
        p.setPen(role(ColorRole::Text));
        p.setFont(valueFont);
        p.drawText(QRectF(x - 4, base - h - valueH, w + 8, valueH - 2), Qt::AlignHCenter | Qt::AlignVCenter, num(b.value, 1));
        p.setPen(role(ColorRole::TextSecondary));
        p.setFont(labelFont);
        p.drawText(QRectF(x - 4, base + 3, w + 8, 19), Qt::AlignCenter, b.label);
        if (!b.note.isEmpty()) {
            p.setPen(role(ColorRole::Text));
            p.drawText(QRectF(x - 4, base + 21, w + 8, 19), Qt::AlignCenter, b.note);
        }
    }
}

// ------------------------------------------------------------------- TurnTable

TurnTable::TurnTable(QWidget *parent) : QWidget(parent)
{
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(4);
    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(6);
    for (int c = 0; c < kColumns; ++c) {
        grid->addWidget(label(c == 0 ? QStringLiteral("Hipfire") : QString::fromLatin1(scopes()[c - 1].label), QStringLiteral("caption")), 0, c + 1);
        grid->setColumnStretch(c + 1, 1);
    }
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c <= kColumns; ++c) {
            m_cells[r][c] = label(QString(), c == 0 ? QStringLiteral("muted") : QStringLiteral("valueSmall"));
            if (c > 0)
                m_cells[r][c]->setTextInteractionFlags(Qt::TextSelectableByMouse);
            grid->addWidget(m_cells[r][c], r + 1, c);
        }
    l->addLayout(grid);
    m_hint = label(QString(), QStringLiteral("muted"));
    m_hint->setWordWrap(true);
    l->addWidget(m_hint);
}

void TurnTable::setLines(const QList<QPair<QString, SensitivityProfile>> &lines)
{
    bool noDpi = false, noFov = false;
    for (int r = 0; r < 2; ++r) {
        const bool used = r < lines.size();
        for (QLabel *cell : m_cells[r])
            cell->setVisible(used);
        if (!used)
            continue;
        const SensitivityProfile &p = lines[r].second;
        m_cells[r][0]->setText(lines[r].first);
        m_cells[r][0]->setVisible(!lines[r].first.isEmpty());
        for (int c = 0; c < kColumns; ++c) {
            const auto cm = c == 0 ? p.hipfireCm() : p.scopeCm(c - 1);
            m_cells[r][c + 1]->setText(cm ? QStringLiteral("%1 cm").arg(*cm, 0, 'f', 1) : QStringLiteral("?"));
        }
        noDpi |= !p.dpi;
        noFov |= !p.fov;
    }
    m_hint->setText(noDpi   ? QStringLiteral("Set your mouse DPI on Home to see how many centimetres a full turn takes.")
                    : noFov ? QStringLiteral("The scopes also need your field of view. Fill it in to see their centimetres.")
                            : QString());
    m_hint->setVisible(!m_hint->text().isEmpty());
}

// ----------------------------------------------------------------- TravelRuler

TravelRuler::TravelRuler(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(118);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void TravelRuler::setTravel(double nowCm, double newCm)
{
    m_now = nowCm;
    m_new = newCm;
    setAccessibleName(QStringLiteral("Mouse travel for one full turn: now %1 cm, new %2 cm").arg(nowCm, 0, 'f', 2).arg(newCm, 0, 'f', 2));
    update();
}

void TravelRuler::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    constexpr qreal valueW = 142, barH = 25, gap = 11;
    const qreal plotW = std::max(60.0, width() - valueW);
    const double longest = std::max({m_now, m_new, 1.0});
    // The scale leaves room to the right and only changes in steps, so dragging moves the bar, not the ruler.
    static const double steps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500};
    double step = 5;
    const double reach = std::max(m_now, 1.0) * 1.5;
    for (double s : steps) {
        step = s;
        if (reach / s <= 8)
            break;
    }
    double span = std::ceil(std::max(reach, longest * 1.04) / step) * step;
    auto x = [&](double cm) { return plotW * cm / span; };

    auto bar = [&](qreal y, double cm, const QColor &fill, const QColor &ink, const QString &word) {
        if (cm <= 0)
            return;
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(0, y, x(cm), barH), corner(barH / 2), corner(barH / 2));
        const QString text = QStringLiteral("%1 cm").arg(cm, 0, 'f', 2);
        const QFont f = numberFont(15);
        p.setFont(f);
        p.setPen(ink);
        const qreal left = plotW + 16;
        p.drawText(QRectF(left, y - 4, valueW, barH + 8), Qt::AlignLeft | Qt::AlignVCenter, text);
        const qreal used = QFontMetricsF(f).horizontalAdvance(text);
        p.setFont(textFont(this, 11));
        p.setPen(role(ColorRole::TextSecondary));
        p.drawText(QRectF(left + used + 6, y - 4, valueW, barH + 8), Qt::AlignLeft | Qt::AlignVCenter, word);
    };
    bar(0, m_now, barColor(), role(ColorRole::Text), QStringLiteral("now"));
    bar(barH + gap, m_new, role(ColorRole::PrimaryAccent), role(ColorRole::PrimaryAccent), QStringLiteral("new"));

    const qreal axis = 2 * barH + gap + 13;
    p.setPen(QPen(role(ColorRole::TextSecondary), 1));
    p.setRenderHint(QPainter::Antialiasing, false);
    p.drawLine(QPointF(0, axis), QPointF(plotW, axis));
    for (double cm = 0; cm <= span + 1e-9; cm += step)
        p.drawLine(QPointF(std::min(x(cm), plotW - 1), axis), QPointF(std::min(x(cm), plotW - 1), axis + 8));
    p.setFont(textFont(this, 10));
    for (double cm = 0; cm < span - 1e-9; cm += step) {
        const QString t = cm == 0 ? QStringLiteral("0 cm") : num(cm, 1);
        const qreal w = 50;
        p.drawText(cm == 0 ? QRectF(0, axis + 10, w, 20) : QRectF(x(cm) - w / 2, axis + 10, w, 20), (cm == 0 ? Qt::AlignLeft : Qt::AlignHCenter) | Qt::AlignTop, t);
    }
}

// ------------------------------------------------------------------ TravelDelegate

void TravelDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyledItemDelegate::paint(p, option, index); // background and row line; the item has no text of its own
    const double cm = index.data(TravelRole).toDouble();
    const double longest = std::max(1.0, index.data(LongestRole).toDouble());
    const bool mine = index.data(MineRole).toBool();
    auto *tm = ThemeManager::instance();
    constexpr int valueWidth = 76;
    const QRectF r = QRectF(option.rect).adjusted(11, 0, -8, 0);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const double room = r.width() - valueWidth;
    if (cm > 0 && room > 20) {
        p->setPen(Qt::NoPen);
        p->setBrush(mine ? tm->color(ColorRole::PrimaryAccent) : thinBarColor());
        p->drawRoundedRect(QRectF(r.left(), r.center().y() - 4.5, std::max(3.0, room * std::min(1.0, cm / longest)), 9), corner(4.5), corner(4.5));
    }
    p->setFont(option.font);
    p->setPen(tm->color(cm > 0 ? ColorRole::Text : ColorRole::TextSecondary));
    p->drawText(r, Qt::AlignRight | Qt::AlignVCenter, cm > 0 ? QStringLiteral("%1 cm").arg(cm, 0, 'f', mine ? 2 : 1) : QStringLiteral("Unknown"));
    p->restore();
}

} // namespace r6::ui
