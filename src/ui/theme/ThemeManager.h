#pragma once

#include "core/appearance/Theme.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPixmap>
#include <QPointer>

class QAbstractButton;
class QLabel;
class QTimer;

namespace r6 {

/// Applies the current appearance (theme, colour overrides, roundness, background).
///
/// Performance design: instead of one application-wide style sheet (which forces Qt to
/// re-polish every widget of every page on each colour change), each page, dialog and
/// chrome element is registered as a *style root*. A theme change restyles only the roots
/// that are visible right now; hidden roots are restyled the moment they are shown.
class ThemeManager : public QObject
{
    Q_OBJECT
public:
    explicit ThemeManager(AppearanceSettings *settings, QObject *parent = nullptr);

    const AppearanceSettings &settings() const { return *m_settings; }
    const Palette &palette() const { return m_palette; }
    QColor color(ColorRole r) const { return m_palette[r]; }
    QColor onPrimary() const;
    bool animationsEnabled() const { return m_settings->animations; }
    int roundness() const { return m_settings->roundness; }
    /// Corner radius for something painted by hand that has a radius of `roundest` at full roundness.
    qreal corner(qreal roundest) const { return cornerRadius(m_settings->roundness, roundest); }
    const QString &styleSheet() const { return m_qss; }

    /// Rebuilds the style sheet; restyles visible roots now and hidden ones when shown.
    void apply();
    /// Keeps `w` (and its children) styled with the current theme.
    void registerRoot(QWidget *w);

    void setTheme(const QString &id, bool clearOverrides = true);
    void setOverride(ColorRole role, const QColor &c);
    /// Accent family: primary/secondary/active/slider/toggle derived from one colour, applied at once.
    void applyAccent(const QColor &c);
    void clearOverride(ColorRole role);
    void clearAllOverrides();
    void setRoundness(int r);        ///< 1 (square) to 100 (round), debounced
    void setCardOpacity(double o);   ///< debounced
    void setAnimations(bool on);
    void setBackground(const BackgroundSettings &bg);

    // ---- custom themes
    QString saveCustomTheme(const QString &name);
    bool updateCustomTheme(const QString &id);
    void applyCustomTheme(const QString &id);
    bool renameCustomTheme(const QString &id, const QString &name);
    bool deleteCustomTheme(const QString &id);
    QString duplicateCustomTheme(const QString &id);
    /// Reverts unsaved colour changes (back to the saved custom theme, or to the base theme).
    void resetTheme();
    /// Everything on the Appearance page back to how the app first looked; saved custom themes stay.
    void resetAppearance();
    bool hasUnsavedChanges() const;

    /// Gives a button a themed icon that follows theme changes.
    /// `role` is a ColorRole key ("text", "textSecondary", "primaryAccent", ...) or "onPrimary".
    static void setIcon(QAbstractButton *button, const QString &iconName, const QString &role = QStringLiteral("text"), int size = 16);
    static void setLabelIcon(QLabel *label, const QString &iconName, const QString &role, int size);
    QColor roleColor(const QString &role) const;

    static ThemeManager *instance();

Q_SIGNALS:
    void changed();
    void backgroundChanged();
    void customThemesChanged();
    void settingsEdited(); ///< something the user changed that must be saved

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    struct Root
    {
        QPointer<QWidget> widget;
        int version = -1;
    };
    void writeGlyphs();
    void refreshIcons();
    void applyQtPalette();
    void restyle(Root &root);
    void scheduleApply();
    static void registerIconWidget(QWidget *w);

    AppearanceSettings *m_settings;
    Palette m_palette;
    QString m_glyphDir;
    QString m_qss;
    int m_version = 0;
    QList<Root> m_roots;
    QTimer *m_applyTimer;
    static ThemeManager *s_instance;
};

} // namespace r6
