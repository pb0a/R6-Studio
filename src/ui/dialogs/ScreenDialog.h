#pragma once

#include "core/ini/ScreenSettings.h"
#include "ui/dialogs/Dialogs.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;
class QSpinBox;

namespace r6 {

class AppContext;

/// Field of view, resolution, window and aspect ratio in one place, in the words of Siege's own menu.
/// It only asks; applyflow writes them.
class ScreenDialog : public R6Dialog
{
    Q_OBJECT
public:
    /// exec() result besides Accepted / Rejected: pick the accounts first.
    enum Result { ChooseAccounts = 2 };
    ScreenDialog(const ScreenSettings &now, const QString &applyText, QWidget *parent);
    ScreenSettings settings() const;

private:
    void refresh();

    ScreenSettings m_now;
    QSize m_screen;
    QSlider *m_fovSlider;
    QSpinBox *m_fov;
    QComboBox *m_resolution;
    QComboBox *m_window;
    QComboBox *m_aspect;
    QLabel *m_note;
    QLabel *m_view;
    QPushButton *m_next;
};

namespace screenflow {
/// Asks for the new values, starting from the main account's file, then applies them.
void run(AppContext &ctx, QWidget *parent);
} // namespace screenflow

} // namespace r6
