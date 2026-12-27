#pragma once

#include "core/presets/PresetStore.h"
#include "ui/dialogs/Dialogs.h"

#include <QWidget>
#include <array>

class QSpinBox;
class QDoubleSpinBox;
class QComboBox;
class QCheckBox;
class QLineEdit;
class QPlainTextEdit;
class QLabel;
class QWidget;

namespace r6 {

class AppContext;

/// Editor for a full sensitivity configuration. Every field can be "Unknown".
class ProfileForm : public QWidget
{
    Q_OBJECT
public:
    explicit ProfileForm(bool showAds = true, QWidget *parent = nullptr);
    void setProfile(const SensitivityProfile &p);
    SensitivityProfile profile() const;
    void setAdsExpanded(bool on);
    /// Sets the DPI as if the user had typed it (emits dpiEdited).
    void setDpi(int dpi);
    /// Puts the cursor in the DPI box with its text selected, ready to type.
    void focusDpi();
Q_SIGNALS:
    void changed();
    /// The user changed the DPI (not emitted by setProfile).
    void dpiEdited(int dpi);
private:
    void refresh();
    SensitivityProfile m_extra; ///< fields the form does not edit (kept as loaded)
    QSpinBox *m_dpi;
    QDoubleSpinBox *m_h;
    QDoubleSpinBox *m_v;
    QDoubleSpinBox *m_mult;
    QSpinBox *m_fov;
    QComboBox *m_aspect;
    QSpinBox *m_adsGlobal;
    QComboBox *m_adsMode;
    std::array<QDoubleSpinBox *, kScopeCount> m_scopes{};
    QDoubleSpinBox *m_adsMult;
    QDoubleSpinBox *m_xfactor;
    QWidget *m_adsBox = nullptr;
    class QPushButton *m_adsToggle = nullptr;
    QLabel *m_metrics;
};

class PresetEditorDialog : public R6Dialog
{
    Q_OBJECT
public:
    enum class Mode { Create, Edit, Review };
    PresetEditorDialog(AppContext &ctx, const Preset &preset, Mode mode, QWidget *parent, const QStringList &ignored = {});
    Preset preset() const;
private:
    AppContext &m_ctx;
    Preset m_preset;
    QLineEdit *m_name;
    QComboBox *m_category;
    QPlainTextEdit *m_description;
    QCheckBox *m_game = nullptr; ///< keep the other settings of the file it came from
    ProfileForm *m_form;
};

} // namespace r6
