#pragma once

#include "core/multiplier/MultiplierCalculator.h"
#include "core/sensitivity/SensitivityProfile.h"

#include <QWidget>

class QSpinBox;
class QDoubleSpinBox;
class QLabel;
class QStackedWidget;
class QTableWidget;

namespace r6 {

class AppContext;
namespace ui {
class SegmentedControl;
}

/// Mouse multiplier calculator (MouseSensitivityMultiplierUnit) with reference validation.
class MultiplierView : public QWidget
{
    Q_OBJECT
public:
    explicit MultiplierView(AppContext &ctx, QWidget *parent = nullptr);
    void setProfile(const SensitivityProfile &p);

Q_SIGNALS:
    void useInGenerator(const r6::SensitivityProfile &p);

private:
    void recalc();
    SensitivityProfile resultProfile() const;
    void fillReferences();

    AppContext &m_ctx;
    QSpinBox *m_dpi;
    QDoubleSpinBox *m_h;
    QDoubleSpinBox *m_v;
    QDoubleSpinBox *m_mult;
    ui::SegmentedControl *m_mode;
    QStackedWidget *m_modeStack;
    QSpinBox *m_targetSlider;
    QSpinBox *m_newDpi;
    QDoubleSpinBox *m_targetCm;
    QDoubleSpinBox *m_desired;
    QDoubleSpinBox *m_measured;
    QSpinBox *m_measuredSlider;
    QLabel *m_recommended;
    QLabel *m_current;
    QLabel *m_resultSliders;
    QLabel *m_resultCm;
    QLabel *m_explanation;
    QLabel *m_warnings;
    QLabel *m_error;
    QTableWidget *m_refs;
    MultiplierCalculator::Result m_result;
    SensitivityProfile m_base;
};

} // namespace r6
