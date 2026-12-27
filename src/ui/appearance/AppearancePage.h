#pragma once

#include "core/appearance/Theme.h"

#include <QFrame>
#include <QImage>
#include <QMap>
#include <QWidget>

class QSlider;
class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

namespace r6 {

class AppContext;
class GridFlowLayout;
namespace ui {
class ColorSwatchButton;
class DropZone;
class ToggleSwitch;
class SwatchGrid;
}

/// The app in small, painted in the colours of one theme, with the name underneath.
class ThemePreview : public QFrame
{
    Q_OBJECT
public:
    ThemePreview(const ThemeDef &theme, bool custom = false, QWidget *parent = nullptr);
    void setSelected(bool on);
    void setModified(bool on);
    QString themeId() const { return m_theme.id; }
Q_SIGNALS:
    void chosen(const QString &id);
    void menuRequested(const QString &id, const QPoint &globalPos);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    QSize sizeHint() const override { return {230, 186}; }
private:
    ThemeDef m_theme;
    bool m_custom;
    bool m_selected = false;
    bool m_modified = false;
    bool m_hover = false;
};

class AppearancePage : public QWidget
{
    Q_OBJECT
public:
    explicit AppearancePage(AppContext &ctx, QWidget *parent = nullptr);
    void importBackground(const QString &path);

private:
    void resetLook();
    void syncFromSettings();
    void rebuildCustomThemes();
    void showCustomMenu(const QString &previewId, const QPoint &pos);
    void updateBackgroundPreview();
    void pushBackground();

    AppContext &m_ctx;
    QList<ThemePreview *> m_previews;
    QList<ThemePreview *> m_customPreviews;
    QWidget *m_customHost;
    GridFlowLayout *m_customGrid;
    QWidget *m_customSection;
    QFrame *m_saveBar;
    QLabel *m_themeState;
    QPushButton *m_saveTheme;
    QPushButton *m_updateTheme;
    QPushButton *m_resetTheme;
    ui::SwatchGrid *m_accentGrid;
    QMap<ColorRole, ui::ColorSwatchButton *> m_swatches;
    QMap<ColorRole, QPushButton *> m_resets;
    ui::DropZone *m_drop;
    QLabel *m_bgPreview;
    QPushButton *m_bgRemove;
    QSlider *m_opacity;
    QSlider *m_blur;
    QSlider *m_dim;
    QSlider *m_cardOpacity;
    QComboBox *m_mode;
    QComboBox *m_position;
    QSlider *m_roundness;
    ui::ToggleSwitch *m_animations;
    QLabel *m_opacityVal;
    QLabel *m_blurVal;
    QLabel *m_dimVal;
    QLabel *m_cardVal;
    QLabel *m_roundnessVal;
    QTimer *m_bgDebounce;
    bool m_syncing = false;
    // Background preview cache: decoded source (async) and composed image per layout.
    QImage m_previewSource;
    QString m_previewSourcePath;
    QString m_previewLoadingPath;
    QImage m_previewComposed;
    QString m_previewComposedKey;
};

} // namespace r6
