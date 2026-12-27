#pragma once

#include "core/ini/ApplyEngine.h"
#include "ui/dialogs/Dialogs.h"

#include <QMap>
#include <QSet>

class QTreeWidget;
class QTableWidget;
class QLabel;
class QCheckBox;
class QPushButton;
class QHBoxLayout;

namespace r6 {

class AppContext;
namespace ui {
class TurnTable;
}

/// Shows what changes in which account; its button writes it.
class ApplyDialog : public R6Dialog
{
    Q_OBJECT
public:
    ApplyDialog(AppContext &ctx, const QList<IniValue> &values, const QString &sourceLabel, const QString &title,
                const QStringList &onlyTargets, bool handPicked, QWidget *parent);
    const ApplyPlan &plan() const { return m_plan; }
    const ApplyOptions &options() const { return m_opts; }
    /// Siege was open when the user said yes, so the change has to wait until it closes.
    bool waitForSiege() const { return m_wait; }

private:
    void replan();
    void checkSiege();
    void updateTurn(int planIndex);
    bool resolutionIgnored() const;
    void showChangesFor(int targetIndex);
    QStringList checkedTargets() const;

    AppContext &m_ctx;
    QList<IniValue> m_given;  ///< what was asked for
    QList<IniValue> m_values; ///< the same, with fullscreen added when that is needed and ticked
    QStringList m_onlyTargets;
    ApplyPlan m_plan;
    ApplyOptions m_opts;
    QTreeWidget *m_targets;
    QTableWidget *m_changes;
    QLabel *m_changesTitle;
    QLabel *m_summary;
    QLabel *m_problems;
    QCheckBox *m_allowRo;
    QCheckBox *m_onlyExisting;
    QCheckBox *m_fullscreen;
    QLabel *m_siege;
    ui::TurnTable *m_turn;
    bool m_wait = false;
    QPushButton *m_apply;
    QMap<Category, QPushButton *> m_chips;
    int m_shownTarget = 0;
    bool m_updating = false;
};

namespace applyflow {
/// Shows the preview dialog; its button backs up and writes asynchronously. Only a failure is reported per file.
/// While Siege is open it would write its own settings over the change when it closes, so then the
/// change waits for that and is made right after.
/// `onlyTargets` limits the operation to specific files (empty = every detected configuration).
/// `handPicked`: the user already chose these values one by one, so none are left out up front.
void run(AppContext &ctx, QWidget *parent, const QList<IniValue> &values, const QString &sourceLabel,
         const QString &title = QStringLiteral("Put these settings in your game"), const QStringList &onlyTargets = {}, bool handPicked = false);
/// Writes to every ticked account right away, for dialogs whose own button already says so.
/// Falls back to the preview when an account can't be written as it is.
/// `onlyFile` writes to that file instead, new settings included.
void runNow(AppContext &ctx, QWidget *parent, const QList<IniValue> &values, const QString &sourceLabel, const QString &onlyFile = {});
/// "Apply to 3 accounts": what runNow is about to do, for that button.
QString nowText(const AppContext &ctx);
void showResult(AppContext &ctx, QWidget *parent, const ApplyResult &result);
} // namespace applyflow

} // namespace r6
