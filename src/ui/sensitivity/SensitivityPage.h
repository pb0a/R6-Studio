#pragma once

#include "core/sensitivity/SensitivityGenerator.h"

#include <QMap>
#include <QWidget>
#include <optional>

class QLabel;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QPushButton;
class QSlider;
class QStackedWidget;
class QGridLayout;
class QVBoxLayout;
class QScrollArea;
class QTimer;

namespace r6 {

class AppContext;
class ProfileForm;
class MultiplierView;
namespace ui {
class SegmentedControl;
class TravelRuler;
class TurnTable;
}

/// Sensitivity tab: faster or slower, and the mouse multiplier calculator.
class SensitivityPage : public QWidget
{
    Q_OBJECT
public:
    explicit SensitivityPage(AppContext &ctx, QWidget *parent = nullptr);
    void loadProfile(const SensitivityProfile &p, const QString &label);
    void showSubTab(int index);
    /// Recalculates from the values on screen and adds the result to the history.
    void runGenerate();

private:
    QWidget *buildGenerator();
    QWidget *buildStart();
    void ensureMultiplier();
    void recalc();
    void remember();
    void showResult();
    void updateBar();
    void updateChips();
    void importFromIni();
    void refreshHistory();
    GenerationRequest currentRequest() const;
    /// Fills a missing DPI with the remembered mouse DPI.
    SensitivityProfile withMouseDpi(SensitivityProfile p) const;
    void updateDpiPrompt();
    void saveTypedDpi();
    void askForDpi();

    AppContext &m_ctx;
    ui::SegmentedControl *m_tabs;
    QStackedWidget *m_stack;
    QScrollArea *m_scroll = nullptr;
    // What the change starts from
    QString m_startName;
    QLabel *m_startText;
    QPushButton *m_editStart;
    ProfileForm *m_form;
    QTimer *m_formChanged;
    QWidget *m_dpiPrompt;
    QTimer *m_dpiSave;
    QLabel *m_overallNote;
    // How much
    QLabel *m_headline;
    QSlider *m_slider;
    QMap<int, QPushButton *> m_steps;
    QDoubleSpinBox *m_percent;
    QLabel *m_error;
    // What it does
    QWidget *m_result;
    ui::TurnTable *m_turn = nullptr;
    ui::TravelRuler *m_ruler;
    QGridLayout *m_changes;
    QPushButton *m_showAll;
    QPushButton *m_again;
    QComboBox *m_method;
    QComboBox *m_ads;
    QWidget *m_historyBox;
    QVBoxLayout *m_history;
    QFrame *m_bar = nullptr;
    QLabel *m_barText;
    QPushButton *m_apply;
    MultiplierView *m_multiplier = nullptr;
    SensitivityProfile m_pendingMultiplierProfile;

    std::optional<GenerationResult> m_generated;
    bool m_remembered = false;
    int m_variant = 0;
};

} // namespace r6
