#include "ui/dialogs/Dialogs.h"

#include "app/WindowsIntegration.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace r6 {

R6Dialog::R6Dialog(QWidget *parent, const QString &title, const QString &subtitle, const QString &icon) : QDialog(parent)
{
    setWindowTitle(title.isEmpty() ? QStringLiteral("R6 Studio") : title);
    setModal(true);
    if (auto *tm = ThemeManager::instance())
        tm->registerRoot(this); // styled on its own: opening a dialog never re-polishes the main window
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 20);
    root->setSpacing(16);

    auto *header = new QHBoxLayout;
    header->setSpacing(14);
    // Only messages about something that went wrong or right carry a picture.
    if (icon == QLatin1String("warning") || icon == QLatin1String("error") || icon == QLatin1String("check-circle")) {
        auto *ic = new QLabel;
        ThemeManager::setLabelIcon(ic, icon, icon == QLatin1String("check-circle") ? QStringLiteral("success") : icon, 26);
        ic->setAlignment(Qt::AlignTop);
        header->addWidget(ic, 0, Qt::AlignTop);
    }
    auto *texts = new QVBoxLayout;
    texts->setSpacing(3);
    auto *t = ui::label(title, QStringLiteral("h2"));
    t->setWordWrap(true);
    texts->addWidget(t);
    if (!subtitle.isEmpty()) {
        auto *s = ui::label(subtitle, QStringLiteral("muted"));
        s->setWordWrap(true);
        texts->addWidget(s);
    }
    header->addLayout(texts, 1);
    root->addLayout(header);

    m_body = new QVBoxLayout;
    m_body->setSpacing(12);
    root->addLayout(m_body, 1);

    root->addWidget(ui::divider());
    m_footer = new QHBoxLayout;
    m_footer->setSpacing(10);
    m_footer->addStretch();
    root->addLayout(m_footer);
}

QPushButton *R6Dialog::addButton(const QString &text, const QString &variant, const QString &icon)
{
    auto *b = ui::button(text, variant, icon);
    m_footer->addWidget(b);
    return b;
}

QPushButton *R6Dialog::addCancel(const QString &text)
{
    auto *b = addButton(text, QStringLiteral("ghost"));
    connect(b, &QPushButton::clicked, this, &R6Dialog::reject);
    m_cancel = b;
    return b;
}

void R6Dialog::setBusy(bool busy)
{
    m_busy = busy;
    if (m_cancel)
        m_cancel->setEnabled(!busy);
}

void R6Dialog::reject() // also reached by Esc and the window's close button
{
    if (!m_busy)
        QDialog::reject();
}

void R6Dialog::showEvent(QShowEvent *e)
{
    QDialog::showEvent(e);
    win::styleWindowFrame(this);
}

namespace dialogs {

bool confirm(QWidget *parent, const QString &title, const QString &text, const QString &confirmText, bool danger, const QString &details)
{
    R6Dialog d(parent, title, QString(), danger ? QStringLiteral("warning") : QString());
    d.setMinimumWidth(460);
    auto *msg = ui::label(text);
    msg->setWordWrap(true);
    d.body()->addWidget(msg);
    if (!details.isEmpty()) {
        auto *det = new QPlainTextEdit(details);
        det->setReadOnly(true);
        det->setMinimumHeight(120);
        det->setMaximumHeight(240);
        d.body()->addWidget(det);
    }
    d.addCancel();
    auto *ok = d.addButton(confirmText, danger ? QStringLiteral("danger") : QStringLiteral("primary"));
    ok->setDefault(true);
    QObject::connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
    return d.exec() == QDialog::Accepted;
}

void message(QWidget *parent, const QString &title, const QString &text, const QString &kind, const QString &details)
{
    const QString icon = kind == QLatin1String("error")     ? QStringLiteral("error")
                         : kind == QLatin1String("warning") ? QStringLiteral("warning")
                         : kind == QLatin1String("success") ? QStringLiteral("check-circle")
                                                            : QStringLiteral("info");
    R6Dialog d(parent, title, QString(), icon);
    d.setMinimumWidth(440);
    auto *msg = ui::label(text);
    msg->setWordWrap(true);
    msg->setTextInteractionFlags(Qt::TextSelectableByMouse);
    d.body()->addWidget(msg);
    if (!details.isEmpty()) {
        auto *det = new QPlainTextEdit(details);
        det->setReadOnly(true);
        det->setMinimumHeight(120);
        d.body()->addWidget(det);
    }
    auto *ok = d.addButton(QStringLiteral("OK"), QStringLiteral("primary"));
    ok->setDefault(true);
    QObject::connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
}

QString askText(QWidget *parent, const QString &title, const QString &labelText, const QString &initial, bool *ok, const QString &confirmText)
{
    R6Dialog d(parent, title, QString(), QStringLiteral("edit"));
    d.setMinimumWidth(420);
    auto *edit = new QLineEdit(initial);
    edit->selectAll();
    d.body()->addWidget(ui::field(labelText, edit));
    d.addCancel();
    auto *save = d.addButton(confirmText, QStringLiteral("primary"));
    save->setDefault(true);
    QObject::connect(save, &QPushButton::clicked, &d, [&] {
        if (!edit->text().trimmed().isEmpty())
            d.accept();
        else
            ui::setProp(edit, "invalid", true);
    });
    const bool accepted = d.exec() == QDialog::Accepted;
    if (ok)
        *ok = accepted;
    return accepted ? edit->text().trimmed() : QString();
}

} // namespace dialogs

} // namespace r6
