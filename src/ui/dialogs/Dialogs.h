#pragma once

#include <QDialog>
#include <QString>

class QVBoxLayout;
class QHBoxLayout;
class QPushButton;

namespace r6 {

/// Base dialog: header (icon, title, subtitle), body, footer buttons, themed frame.
class R6Dialog : public QDialog
{
    Q_OBJECT
public:
    R6Dialog(QWidget *parent, const QString &title, const QString &subtitle = QString(), const QString &icon = QString());
    QVBoxLayout *body() const { return m_body; }
    QHBoxLayout *footer() const { return m_footer; }
    QPushButton *addButton(const QString &text, const QString &variant = QString(), const QString &icon = QString());
    QPushButton *addCancel(const QString &text = QStringLiteral("Cancel"));
    /// While busy the dialog cannot be cancelled or closed (something is being sent that cannot be recalled).
    void setBusy(bool busy);
    void reject() override;
protected:
    void showEvent(QShowEvent *e) override;
private:
    QVBoxLayout *m_body;
    QHBoxLayout *m_footer;
    QPushButton *m_cancel = nullptr;
    bool m_busy = false;
};

namespace dialogs {
/// Clear confirmation for potentially destructive actions. Returns true if confirmed.
bool confirm(QWidget *parent, const QString &title, const QString &text, const QString &confirmText = QStringLiteral("Confirm"),
             bool danger = false, const QString &details = QString());
/// Informational / error message with optional details.
void message(QWidget *parent, const QString &title, const QString &text, const QString &kind = QStringLiteral("info"),
             const QString &details = QString());
QString askText(QWidget *parent, const QString &title, const QString &label, const QString &initial, bool *ok, const QString &confirmText = QStringLiteral("Save"));
} // namespace dialogs

} // namespace r6
