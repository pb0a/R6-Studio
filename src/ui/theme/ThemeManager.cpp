#include "ui/theme/ThemeManager.h"

#include "core/appearance/StyleSheet.h"
#include "core/utilities/Paths.h"
#include "ui/theme/Icons.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <QWidget>

namespace r6 {

ThemeManager *ThemeManager::s_instance = nullptr;

namespace {
QSet<QWidget *> &iconRegistry()
{
    static QSet<QWidget *> s;
    return s;
}
} // namespace

ThemeManager::ThemeManager(AppearanceSettings *settings, QObject *parent)
    : QObject(parent), m_settings(settings), m_applyTimer(new QTimer(this))
{
    s_instance = this;
    m_palette = Palette::from(*m_settings);
    m_applyTimer->setSingleShot(true);
    m_applyTimer->setInterval(90);
    connect(m_applyTimer, &QTimer::timeout, this, &ThemeManager::apply);
}

ThemeManager *ThemeManager::instance() { return s_instance; }

QColor ThemeManager::onPrimary() const { return Palette::onColor(m_palette[ColorRole::PrimaryAccent]); }

QColor ThemeManager::roleColor(const QString &role) const
{
    if (role == QLatin1String("onPrimary"))
        return onPrimary();
    if (const auto r = roleFromKey(role))
        return m_palette[*r];
    return m_palette[ColorRole::Text];
}

void ThemeManager::writeGlyphs()
{
    // Theme-coloured SVG glyphs referenced from the style sheet (combo/spin arrows, check mark).
    const QColor arrow = m_palette[ColorRole::TextSecondary];
    const QColor check = Palette::onColor(m_palette[ColorRole::Toggle]);
    const QString key = QString::fromLatin1(QCryptographicHash::hash((arrow.name() + check.name()).toUtf8(), QCryptographicHash::Md5).toHex().left(10));
    m_glyphDir = QDir::fromNativeSeparators(Paths::ensure(Paths::cacheDir() + QStringLiteral("/theme/") + key));
    auto write = [&](const QString &name, const QString &svg) {
        QFile f(m_glyphDir + QLatin1Char('/') + name);
        if (!f.exists() && f.open(QIODevice::WriteOnly))
            f.write(svg.toUtf8());
    };
    write(QStringLiteral("chevron-down.svg"), chevronSvg(false, arrow));
    write(QStringLiteral("chevron-up.svg"), chevronSvg(true, arrow));
    write(QStringLiteral("check.svg"), checkSvg(check));
}

void ThemeManager::applyQtPalette()
{
    QPalette pal;
    const QColor bg = m_palette[ColorRole::Background];
    const QColor text = m_palette[ColorRole::Text];
    pal.setColor(QPalette::Window, bg);
    pal.setColor(QPalette::WindowText, text);
    pal.setColor(QPalette::Base, m_palette[ColorRole::Input]);
    pal.setColor(QPalette::AlternateBase, m_palette[ColorRole::BackgroundSecondary]);
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::Button, m_palette[ColorRole::Button]);
    pal.setColor(QPalette::ButtonText, text);
    pal.setColor(QPalette::Highlight, m_palette[ColorRole::Selection]);
    pal.setColor(QPalette::HighlightedText, Palette::onColor(m_palette[ColorRole::Selection]));
    pal.setColor(QPalette::ToolTipBase, m_palette[ColorRole::Dropdown]);
    pal.setColor(QPalette::ToolTipText, text);
    pal.setColor(QPalette::PlaceholderText, m_palette[ColorRole::TextSecondary]);
    pal.setColor(QPalette::Link, m_palette[ColorRole::PrimaryAccent]);
    pal.setColor(QPalette::Disabled, QPalette::Text, m_palette[ColorRole::TextSecondary]);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, m_palette[ColorRole::TextSecondary]);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, m_palette[ColorRole::TextSecondary]);
    if (QApplication::palette() != pal)
        QApplication::setPalette(pal);
}

void ThemeManager::restyle(Root &root)
{
    if (!root.widget)
        return;
    root.widget->setStyleSheet(m_qss);
    root.version = m_version;
}

void ThemeManager::apply()
{
    m_applyTimer->stop();
    m_palette = Palette::from(*m_settings);
    writeGlyphs();
    StyleOptions opt;
    opt.roundness = m_settings->roundness;
    opt.hasBackground = m_settings->background.enabled();
    opt.cardOpacity = m_settings->cardOpacity;
    opt.iconDir = m_glyphDir;
    const QString qss = buildStyleSheet(m_palette, opt);
    applyQtPalette();
    if (qss != m_qss) {
        m_qss = qss;
        ++m_version;
        for (int i = m_roots.size() - 1; i >= 0; --i) {
            if (!m_roots[i].widget) {
                m_roots.removeAt(i);
                continue;
            }
            if (m_roots[i].widget->isVisible())
                restyle(m_roots[i]); // hidden roots catch up in eventFilter(Show)
        }
    }
    refreshIcons();
    Q_EMIT changed();
}

void ThemeManager::scheduleApply() { m_applyTimer->start(); }

void ThemeManager::registerRoot(QWidget *w)
{
    if (!w)
        return;
    for (const Root &r : m_roots)
        if (r.widget == w)
            return;
    m_roots.append({w, -1});
    restyle(m_roots.last());
    w->installEventFilter(this);
}

bool ThemeManager::eventFilter(QObject *obj, QEvent *ev)
{
    if (ev->type() == QEvent::Show) {
        for (Root &r : m_roots) {
            if (r.widget == obj) {
                if (r.version != m_version)
                    restyle(r);
                break;
            }
        }
    }
    return QObject::eventFilter(obj, ev);
}

void ThemeManager::setTheme(const QString &id, bool clearOverrides)
{
    m_settings->themeId = themeById(id).id;
    m_settings->customThemeId.clear();
    if (clearOverrides)
        m_settings->overrides.clear();
    apply();
    Q_EMIT settingsEdited();
}

void ThemeManager::resetAppearance()
{
    AppearanceSettings fresh;
    fresh.customThemes = m_settings->customThemes;
    *m_settings = fresh;
    apply();
    Q_EMIT backgroundChanged();
    Q_EMIT settingsEdited();
}

void ThemeManager::setOverride(ColorRole role, const QColor &c)
{
    m_settings->overrides.insert(roleKey(role), c.name(QColor::HexRgb));
    apply();
    Q_EMIT settingsEdited();
}

void ThemeManager::applyAccent(const QColor &c)
{
    // One colour drives the whole accent family; derived roles (progress, selection) follow automatically.
    const bool veryLight = c.lightnessF() > 0.82;
    const QColor secondary = veryLight ? c.darker(125) : color::lighter(c, 0.30);
    auto &o = m_settings->overrides;
    o.insert(roleKey(ColorRole::PrimaryAccent), c.name());
    o.insert(roleKey(ColorRole::SecondaryAccent), secondary.name());
    o.insert(roleKey(ColorRole::NavActive), (veryLight ? c : color::lighter(c, 0.10)).name());
    o.insert(roleKey(ColorRole::Slider), c.name());
    o.insert(roleKey(ColorRole::Toggle), c.name());
    o.remove(roleKey(ColorRole::Progress));
    o.remove(roleKey(ColorRole::Selection));
    apply();
    Q_EMIT settingsEdited();
}

void ThemeManager::clearOverride(ColorRole role)
{
    m_settings->overrides.remove(roleKey(role));
    apply();
    Q_EMIT settingsEdited();
}

void ThemeManager::clearAllOverrides()
{
    m_settings->overrides.clear();
    apply();
    Q_EMIT settingsEdited();
}

void ThemeManager::setRoundness(int r)
{
    if (m_settings->roundness == r)
        return;
    m_settings->roundness = r;
    scheduleApply();
    Q_EMIT settingsEdited();
}

void ThemeManager::setCardOpacity(double o)
{
    if (qFuzzyCompare(m_settings->cardOpacity, o))
        return;
    m_settings->cardOpacity = o;
    if (m_settings->background.enabled())
        scheduleApply(); // only visible with a background image
    Q_EMIT settingsEdited();
}

void ThemeManager::setAnimations(bool on)
{
    m_settings->animations = on;
    Q_EMIT changed();
    Q_EMIT settingsEdited();
}

void ThemeManager::setBackground(const BackgroundSettings &bg)
{
    const bool hadImage = m_settings->background.enabled();
    m_settings->background = bg;
    if (hadImage != bg.enabled())
        apply(); // card translucency depends on whether an image is shown
    Q_EMIT backgroundChanged();
    Q_EMIT settingsEdited();
}

// ------------------------------------------------------------------ custom themes

QString ThemeManager::saveCustomTheme(const QString &name)
{
    CustomTheme t;
    t.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    t.name = name.trimmed().isEmpty() ? QStringLiteral("My theme") : name.trimmed();
    t.base = m_settings->themeId;
    t.overrides = m_settings->overrides;
    m_settings->customThemes.append(t);
    m_settings->customThemeId = t.id;
    Q_EMIT customThemesChanged();
    Q_EMIT settingsEdited();
    return t.id;
}

bool ThemeManager::updateCustomTheme(const QString &id)
{
    for (CustomTheme &t : m_settings->customThemes) {
        if (t.id == id) {
            t.base = m_settings->themeId;
            t.overrides = m_settings->overrides;
            m_settings->customThemeId = id;
            Q_EMIT customThemesChanged();
            Q_EMIT settingsEdited();
            return true;
        }
    }
    return false;
}

void ThemeManager::applyCustomTheme(const QString &id)
{
    const CustomTheme *t = m_settings->findCustom(id);
    if (!t)
        return;
    m_settings->themeId = t->base;
    m_settings->overrides = t->overrides;
    m_settings->customThemeId = id;
    apply();
    Q_EMIT customThemesChanged();
    Q_EMIT settingsEdited();
}

bool ThemeManager::renameCustomTheme(const QString &id, const QString &name)
{
    for (CustomTheme &t : m_settings->customThemes) {
        if (t.id == id && !name.trimmed().isEmpty()) {
            t.name = name.trimmed();
            Q_EMIT customThemesChanged();
            Q_EMIT settingsEdited();
            return true;
        }
    }
    return false;
}

bool ThemeManager::deleteCustomTheme(const QString &id)
{
    for (int i = 0; i < m_settings->customThemes.size(); ++i) {
        if (m_settings->customThemes[i].id == id) {
            m_settings->customThemes.removeAt(i);
            if (m_settings->customThemeId == id)
                m_settings->customThemeId.clear(); // colours stay as they are
            Q_EMIT customThemesChanged();
            Q_EMIT settingsEdited();
            return true;
        }
    }
    return false;
}

QString ThemeManager::duplicateCustomTheme(const QString &id)
{
    const CustomTheme *src = m_settings->findCustom(id);
    if (!src)
        return {};
    CustomTheme copy = *src;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.name = src->name + QStringLiteral(" copy");
    m_settings->customThemes.append(copy);
    Q_EMIT customThemesChanged();
    Q_EMIT settingsEdited();
    return copy.id;
}

void ThemeManager::resetTheme()
{
    if (const CustomTheme *t = m_settings->findCustom(m_settings->customThemeId)) {
        m_settings->themeId = t->base;
        m_settings->overrides = t->overrides;
    } else {
        m_settings->overrides.clear();
    }
    apply();
    Q_EMIT customThemesChanged();
    Q_EMIT settingsEdited();
}

bool ThemeManager::hasUnsavedChanges() const
{
    if (const CustomTheme *t = m_settings->findCustom(m_settings->customThemeId))
        return t->base != m_settings->themeId || t->overrides != m_settings->overrides;
    return !m_settings->overrides.isEmpty();
}

// ------------------------------------------------------------------ icons

void ThemeManager::registerIconWidget(QWidget *w)
{
    auto &reg = iconRegistry();
    if (reg.contains(w))
        return;
    reg.insert(w);
    QObject::connect(w, &QObject::destroyed, qApp, [w] { iconRegistry().remove(w); });
}

void ThemeManager::setIcon(QAbstractButton *button, const QString &iconName, const QString &role, int size)
{
    button->setProperty("r6Icon", iconName);
    button->setProperty("r6IconRole", role);
    button->setProperty("r6IconSize", size);
    button->setIconSize(QSize(size, size));
    registerIconWidget(button);
    if (s_instance)
        button->setIcon(icons::icon(iconName, s_instance->roleColor(role), size));
}

void ThemeManager::setLabelIcon(QLabel *label, const QString &iconName, const QString &role, int size)
{
    label->setProperty("r6Icon", iconName);
    label->setProperty("r6IconRole", role);
    label->setProperty("r6IconSize", size);
    registerIconWidget(label);
    if (s_instance)
        label->setPixmap(icons::pixmap(iconName, s_instance->roleColor(role), size));
}

void ThemeManager::refreshIcons()
{
    for (QWidget *w : std::as_const(iconRegistry())) {
        const QString name = w->property("r6Icon").toString();
        const QString role = w->property("r6IconRole").toString();
        const int size = w->property("r6IconSize").toInt();
        if (auto *b = qobject_cast<QAbstractButton *>(w))
            b->setIcon(icons::icon(name, roleColor(role), size));
        else if (auto *l = qobject_cast<QLabel *>(w))
            l->setPixmap(icons::pixmap(name, roleColor(role), size));
    }
}

} // namespace r6
