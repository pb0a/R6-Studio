#include "ui/updates/UpdatesPage.h"

#include "app/AppContext.h"
#include "core/online/Updates.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <utility>

namespace r6 {

using online::Release;
using online::UpdateManager;
using S = online::UpdateManager::State;

namespace {
/// Releases share a version number, so the moment they came out tells them apart.
QString dateText(const QDateTime &t) { return QLocale(QLocale::English).toString(t.toLocalTime(), QStringLiteral("d MMM yyyy, HH:mm")); }
} // namespace

UpdatesPage::UpdatesPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 0);
    head->addWidget(new ui::PageHeader(QStringLiteral("Updates"), QString()));
    outer->addLayout(head);
    QVBoxLayout *root = nullptr;
    outer->addWidget(ui::page(root), 1);

    auto *now = new QVBoxLayout;
    now->setSpacing(10);
    now->addWidget(ui::label(QStringLiteral("Version %1").arg(UpdateManager::shownVersion()), QStringLiteral("h2")));
    m_issued = ui::label(QString(), QStringLiteral("muted"));
    now->addWidget(m_issued);
    m_status = ui::label(QString());
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    now->addWidget(m_status);
    m_notes = ui::label(QString(), QStringLiteral("muted"));
    m_notes->setTextFormat(Qt::PlainText); // written by whoever publishes: never as markup
    m_notes->setWordWrap(true);
    now->addWidget(m_notes);
    m_bar = new QProgressBar;
    m_bar->setRange(0, 1000);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(6);
    now->addWidget(m_bar);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    m_update = ui::button(QStringLiteral("Update now"), QStringLiteral("primary"));
    m_restart = ui::button(QStringLiteral("Restart now"), QStringLiteral("primary"));
    m_check = ui::button(QStringLiteral("Look for updates"));
    buttons->addWidget(m_update);
    buttons->addWidget(m_restart);
    buttons->addWidget(m_check);
    buttons->addStretch();
    now->addLayout(buttons);
    root->addLayout(now);

    root->addWidget(ui::toggleRow(m_auto, QStringLiteral("Update by itself")));
    connect(m_auto, &QAbstractButton::toggled, this, [this](bool on) {
        m_ctx.settings().updateAutoCheck = on;
        m_ctx.settings().updatesHeldBack = false; // the user's own choice from here on
        m_ctx.settingsEdited();
    });

    m_earlier = ui::section(QStringLiteral("Earlier versions"), QString(), m_list);
    root->addWidget(m_earlier);
    root->addStretch();

    auto &up = m_ctx.updates();
    connect(&up, &UpdateManager::changed, this, &UpdatesPage::refresh);
    connect(m_check, &QPushButton::clicked, &up, &UpdateManager::check);
    connect(m_update, &QPushButton::clicked, this, [this] {
        if (const auto r = m_ctx.updates().available())
            use(r->version);
    });
    connect(m_restart, &QPushButton::clicked, this, &UpdatesPage::restart);
    refresh();
}

void UpdatesPage::use(const QString &version)
{
    auto &up = m_ctx.updates();
    const bool newest = !up.releases().isEmpty() && up.releases().first().version == version;
    if (!newest && !dialogs::confirm(this, QStringLiteral("Go back to this version?"),
                                     QStringLiteral("R6 Studio restarts and stops updating by itself. Your settings and presets stay."),
                                     QStringLiteral("Go back")))
        return;
    m_restartInto = version;
    up.installRelease(version); // refresh() takes over when it is installed
}

void UpdatesPage::useKept()
{
    // After going back, the version kept on this PC is the newer one.
    const bool newer = online::compareVersions(m_ctx.updates().previousVersion(), m_ctx.updates().currentVersion()) == 1;
    if (!newer && !dialogs::confirm(this, QStringLiteral("Go back to this version?"),
                          QStringLiteral("R6 Studio restarts and stops updating by itself. Your settings and presets stay."), QStringLiteral("Go back")))
        return;
    QString err;
    if (!m_ctx.updates().rollBack(&err)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not go back"), err);
        return;
    }
    m_ctx.updateChosen(!newer);
    restart();
}

void UpdatesPage::restart()
{
    // Closes normally (asks about unsaved edits), then starts the installed version.
    QWidget *w = window();
    if (w && !w->close())
        return;
    if (m_ctx.updates().restart())
        qApp->quit();
    else
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not restart"), QStringLiteral("Close R6 Studio and open it again."));
}

void UpdatesPage::refresh()
{
    auto &up = m_ctx.updates();
    const S state = up.state();
    if (!m_restartInto.isEmpty() && state != S::Downloading) {
        const QString version = std::exchange(m_restartInto, QString());
        if (state == S::ReadyToRestart) {
            m_ctx.updateChosen(up.releases().isEmpty() || up.releases().first().version != version);
            // Not from inside the updater's own signal: restarting tears the window down.
            QMetaObject::invokeMethod(this, &UpdatesPage::restart, Qt::QueuedConnection);
        }
    }

    QString why;
    const bool configured = up.configured(&why);
    if (state != S::Downloading) // writes a test file, so not on every step of the progress bar
        m_canInstall = up.canInstall(&why);
    const bool busy = state == S::Checking || state == S::Downloading;
    m_issued->setText(QStringLiteral("From %1").arg(QLocale(QLocale::English).toString(up.currentIssued().toLocalTime().date(), QStringLiteral("d MMM yyyy"))));
    QString status = state == S::Idle ? QString() : up.message();
    if (!configured || (state == S::Available && !m_canInstall))
        status = why;
    m_status->setText(status);
    m_status->setVisible(!status.isEmpty());
    const auto fresh = up.available();
    m_notes->setText(fresh ? fresh->notes : QString());
    m_notes->setVisible(state == S::Available && !m_notes->text().isEmpty());
    m_bar->setVisible(state == S::Downloading);
    m_bar->setValue(up.progress());
    m_update->setVisible(state == S::Available && m_canInstall);
    m_restart->setVisible(state == S::ReadyToRestart);
    m_check->setVisible(state != S::ReadyToRestart && state != S::Available);
    m_check->setEnabled(configured && !busy);
    {
        const QSignalBlocker block(m_auto);
        m_auto->setChecked(m_ctx.settings().updateAutoCheck);
    }
    refreshList();
    m_earlier->setEnabled(!busy);
}

void UpdatesPage::refreshList()
{
    auto &up = m_ctx.updates();
    const QString kept = up.releases().isEmpty() ? up.previousVersion() : QString();
    QString key = QStringLiteral("%1|%2").arg(m_canInstall).arg(kept);
    for (const Release &r : up.releases())
        key += QLatin1Char('|') + r.version;
    if (key == m_listKey)
        return;
    m_listKey = key;
    ui::clearLayout(m_list);
    int rows = 0;
    for (const Release &r : up.releases()) {
        if (r.version == up.currentVersion() || r.version == up.releases().first().version)
            continue; // the one in use, and the newest, which has its own button above
        auto *go = ui::button(online::compareVersions(r.version, up.currentVersion()) == -1 ? QStringLiteral("Go back") : QStringLiteral("Use this"));
        go->setEnabled(m_canInstall);
        connect(go, &QPushButton::clicked, this, [this, version = r.version] { use(version); });
        const QString number = r.shown == UpdateManager::shownVersion() ? QString() : QStringLiteral("Version %1, ").arg(r.shown);
        addRow(number + dateText(r.issued), r.notes, go);
        ++rows;
    }
    if (!kept.isEmpty()) {
        auto *go = ui::button(online::compareVersions(kept, up.currentVersion()) == 1 ? QStringLiteral("Use this") : QStringLiteral("Go back"));
        connect(go, &QPushButton::clicked, this, &UpdatesPage::useKept);
        addRow(QStringLiteral("The version you had before"), QString(), go);
        ++rows;
    }
    m_earlier->setVisible(rows > 0);
}

void UpdatesPage::addRow(const QString &title, const QString &notes, QWidget *right)
{
    auto *row = new QWidget;
    auto *l = new QHBoxLayout(row);
    l->setContentsMargins(0, 6, 0, 6);
    l->setSpacing(16);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->addWidget(ui::label(title));
    if (!notes.isEmpty()) {
        auto *n = ui::label(notes, QStringLiteral("muted"));
        n->setTextFormat(Qt::PlainText);
        n->setWordWrap(true);
        texts->addWidget(n);
    }
    l->addLayout(texts, 1);
    l->addWidget(right, 0, Qt::AlignVCenter);
    m_list->addWidget(row);
}

} // namespace r6
