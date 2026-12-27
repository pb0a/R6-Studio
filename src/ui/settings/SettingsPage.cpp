#include "ui/settings/SettingsPage.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/utilities/FileUtil.h"
#include "core/utilities/Paths.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/GameFolderDialog.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QtGlobal>

namespace r6 {

SettingsPage::SettingsPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 0);
    head->setSpacing(14);
    head->addWidget(new ui::PageHeader(QStringLiteral("Settings"), QString()));
    auto *tabs = ui::SegmentedControl::tabs({QStringLiteral("General"), QStringLiteral("Game folders"), QStringLiteral("Backups and data")});
    head->addWidget(tabs);
    outer->addLayout(head);
    auto *stack = new QStackedWidget;
    outer->addWidget(stack, 1);
    connect(tabs, &ui::SegmentedControl::currentChanged, stack, &QStackedWidget::setCurrentIndex);
    QVBoxLayout *root = nullptr;
    auto row = [](QVBoxLayout *into) {
        auto *l = new QHBoxLayout;
        l->setSpacing(10);
        into->addLayout(l);
        return l;
    };

    // ================================================================ General
    stack->addWidget(ui::page(root));
    QVBoxLayout *s = nullptr;
    root->addWidget(ui::section(QStringLiteral("When you open it"), QString(), s));
    m_startTab = new QComboBox;
    m_startTab->addItem(QStringLiteral("The page you used last"), -1);
    QList<QPair<QString, int>> pages = {{QStringLiteral("Home"), TabHome},         {QStringLiteral("Sensitivity"), TabSensitivity}, {QStringLiteral("Best settings"), TabPro},
                                        {QStringLiteral("Presets"), TabPresets},   {QStringLiteral("Game files"), TabIni},           {QStringLiteral("Community"), TabCommunity},
                                        {QStringLiteral("Recommended buys"), TabBuys},         {QStringLiteral("Appearance"), TabAppearance},
                                        {QStringLiteral("Settings"), TabSettings}, {QStringLiteral("Updates"), TabUpdates}};
    for (const auto &p : std::as_const(pages))
        m_startTab->addItem(p.first, p.second);
    m_startTab->setMinimumWidth(240);
    row(s)->addWidget(ui::field(QStringLiteral("Start on"), m_startTab), 0, Qt::AlignLeft);
    s->addWidget(ui::toggleRow(m_maximized, QStringLiteral("Fill the screen")));

    QVBoxLayout *help = nullptr;
    root->addWidget(ui::section(QStringLiteral("Messages"), QString(), help));
    m_toastSecs = new QSpinBox;
    m_toastSecs->setRange(2, 15);
    m_toastSecs->setSuffix(QStringLiteral(" seconds"));
    m_toastSecs->setMinimumWidth(160);
    row(help)->addWidget(ui::field(QStringLiteral("Show messages for"), m_toastSecs), 0, Qt::AlignLeft);
    help->addWidget(ui::toggleRow(m_tooltips, QStringLiteral("Tips when I point at something")));
    help->addWidget(ui::toggleRow(m_confirmDelete, QStringLiteral("Ask before deleting a preset")));
    connect(m_startTab, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        const int v = m_startTab->currentData().toInt();
        m_ctx.settings().rememberLastTab = v < 0;
        m_ctx.settings().startTab = std::max(0, v);
        m_ctx.settingsEdited();
    });
    connect(m_toastSecs, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_syncing) return;
        m_ctx.settings().toastSeconds = v;
        m_ctx.settingsEdited();
    });
    connect(m_maximized, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        m_ctx.settings().startMaximized = on;
        m_ctx.settingsEdited();
    });
    connect(m_tooltips, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        m_ctx.settings().showTooltips = on;
        m_ctx.settingsEdited();
    });
    connect(m_confirmDelete, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        m_ctx.settings().confirmPresetDelete = on;
        m_ctx.settingsEdited();
    });

    QVBoxLayout *use = nullptr;
    root->addWidget(ui::section(QStringLiteral("What Boa can see"),
                                QStringLiteral("That the app is open, its version, and your username if you posted. A random number makes sure you're counted once."), use));
    use->addWidget(ui::toggleRow(m_shareUse, QStringLiteral("Let Boa see this")));
    connect(m_shareUse, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_syncing)
            m_ctx.setShareUse(on);
    });
    use->addWidget(ui::toggleRow(m_findNames, QStringLiteral("Find account names"),
                                 QStringLiteral("Sends the IDs of your Siege accounts to Boa's site, fatassboa.com, to get their names.")));
    connect(m_findNames, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_syncing)
            m_ctx.setFindAccountNames(on);
    });

    QVBoxLayout *ie = nullptr;
    root->addWidget(ui::section(QStringLiteral("Copying and saving"), QString(), ie));
    m_copyFormat = new QComboBox;
    m_copyFormat->addItem(QStringLiteral("Lines for GameSettings.ini"), QStringLiteral("ini"));
    m_copyFormat->addItem(QStringLiteral("Text people can read"), QStringLiteral("text"));
    m_exportFormat = new QComboBox;
    m_exportFormat->addItem(QStringLiteral("R6 Studio preset (.r6preset)"), QStringLiteral("json"));
    m_exportFormat->addItem(QStringLiteral("Lines for GameSettings.ini (.ini)"), QStringLiteral("ini"));
    m_exportFormat->addItem(QStringLiteral("Text (.txt)"), QStringLiteral("txt"));
    auto *formats = row(ie);
    formats->addWidget(ui::field(QStringLiteral("\"Copy values\" gives you"), m_copyFormat), 1);
    formats->addWidget(ui::field(QStringLiteral("Files are saved as"), m_exportFormat), 1);
    m_exportDir = new QLineEdit;
    m_exportDir->setReadOnly(true);
    auto *chooseExport = ui::button(QStringLiteral("Change"));
    auto *er = row(ie);
    er->addWidget(ui::field(QStringLiteral("Folder for saved files"), m_exportDir), 1);
    er->addWidget(chooseExport, 0, Qt::AlignBottom);
    connect(chooseExport, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose a folder for saved files"), m_ctx.exportDir());
        if (d.isEmpty()) return;
        m_ctx.settings().exportDir = d;
        m_ctx.settingsEdited();
        sync();
    });
    connect(m_copyFormat, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_ctx.settings().copyFormat = m_copyFormat->currentData().toString();
        m_ctx.settingsEdited();
    });
    connect(m_exportFormat, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_ctx.settings().exportFormat = m_exportFormat->currentData().toString();
        m_ctx.settingsEdited();
    });

    QVBoxLayout *d = nullptr;
    root->addWidget(ui::section(QStringLiteral("Windows"), QString(), d));
    auto *shortcuts = row(d);
    auto *mkDesktop = ui::button(QStringLiteral("Put it on the desktop"));
    auto *mkStart = ui::button(QStringLiteral("Add it to the Start menu"));
    m_shortcutState = ui::label(QString(), QStringLiteral("muted"));
    shortcuts->addWidget(mkDesktop);
    shortcuts->addWidget(mkStart);
    shortcuts->addSpacing(6);
    shortcuts->addWidget(m_shortcutState, 1);
    d->addWidget(ui::toggleRow(m_assoc, QStringLiteral("Open preset files with R6 Studio")));
    auto makeShortcut = [this](const QString &path, const QString &what) {
        QString err;
        if (win::createShortcut(path, &err))
            m_ctx.notify(ToastType::Success, QStringLiteral("%1 created").arg(what), QDir::toNativeSeparators(path));
        else
            m_ctx.notify(ToastType::Error, QStringLiteral("Could not create %1").arg(what.toLower()), err);
        sync();
    };
    connect(mkDesktop, &QPushButton::clicked, this, [makeShortcut] { makeShortcut(win::desktopShortcutPath(), QStringLiteral("Desktop shortcut")); });
    connect(mkStart, &QPushButton::clicked, this, [makeShortcut] { makeShortcut(win::startMenuShortcutPath(), QStringLiteral("Start menu shortcut")); });
    connect(m_assoc, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        QString err;
        const bool ok = on ? win::registerPresetFileType(&err) : win::unregisterPresetFileType(&err);
        m_ctx.notify(ok ? ToastType::Success : ToastType::Error, ok ? (on ? QStringLiteral("Preset files now open with R6 Studio") : QStringLiteral("Preset files no longer open with R6 Studio"))
                                                                    : QStringLiteral("Windows did not accept the change"),
                     err);
        sync();
    });

    root->addStretch();

    // ================================================================ Game folders
    stack->addWidget(ui::page(root));
    QVBoxLayout *c = nullptr;
    root->addWidget(ui::section(QStringLiteral("Where your settings are"),
                                QString(), c));
    m_detected = ui::label(QString());
    m_detected->setWordWrap(true);
    c->addWidget(m_detected);
    m_dirs = new QListWidget;
    m_dirs->setMaximumHeight(120);
    m_dirs->setAccessibleName(QStringLiteral("Folders you added"));
    c->addWidget(m_dirs);
    auto *cr = row(c);
    auto *addDir = ui::button(QStringLiteral("Add a folder"));
    m_removeDir = ui::button(QStringLiteral("Stop looking there"), QStringLiteral("link"));
    auto *rescan = ui::button(QStringLiteral("Look again now"), QStringLiteral("link"));
    cr->addWidget(addDir);
    cr->addSpacing(8);
    cr->addWidget(rescan);
    cr->addSpacing(8);
    cr->addWidget(m_removeDir);
    cr->addStretch();
    c->addWidget(ui::toggleRow(m_rescanStartup, QStringLiteral("Look for accounts at every start")));
    connect(addDir, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Add a folder"));
        if (!d.isEmpty())
            m_ctx.addManualConfigDir(d);
    });
    connect(m_removeDir, &QPushButton::clicked, this, [this] {
        if (auto *item = m_dirs->currentItem())
            if (item->data(Qt::UserRole).isValid())
                m_ctx.removeManualConfigDir(item->data(Qt::UserRole).toString());
    });
    connect(rescan, &QPushButton::clicked, &m_ctx, &AppContext::rescan);
    connect(m_rescanStartup, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        m_ctx.settings().rescanOnStartup = on;
        m_ctx.settingsEdited();
    });

    connect(m_dirs, &QListWidget::itemSelectionChanged, this, [this] { m_removeDir->setEnabled(!m_dirs->selectedItems().isEmpty()); });

    QVBoxLayout *g = nullptr;
    root->addWidget(ui::section(QStringLiteral("Where the game is"), QString(), g));
    m_games = ui::label(QString());
    m_games->setWordWrap(true);
    m_games->setTextInteractionFlags(Qt::TextSelectableByMouse);
    g->addWidget(m_games);
    m_gameDir = new QLineEdit;
    m_gameDir->setReadOnly(true);
    m_gameDir->setPlaceholderText(QStringLiteral("Found by itself"));
    auto *browseGame = ui::button(QStringLiteral("Change"));
    m_clearGame = ui::button(QStringLiteral("Clear"), QStringLiteral("link"));
    auto *gr = row(g);
    gr->addWidget(ui::field(QStringLiteral("Folder you chose yourself"), m_gameDir), 1);
    gr->addWidget(browseGame, 0, Qt::AlignBottom);
    gr->addWidget(m_clearGame, 0, Qt::AlignBottom);
    g->addWidget(ui::toggleRow(m_autoDetect, QStringLiteral("Find the game by itself")));
    connect(browseGame, &QPushButton::clicked, this, [this] {
        chooseGameFolder(m_ctx, this, QStringLiteral("Choose the folder with RainbowSix.exe in it"));
    });
    connect(m_clearGame, &QPushButton::clicked, this, [this] { m_ctx.setManualGameDir(QString()); });
    connect(m_autoDetect, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_syncing) return;
        m_ctx.settings().autoDetectGame = on;
        m_ctx.settingsEdited();
        m_ctx.rescan();
    });

    root->addStretch();

    // ================================================================ Backups and data
    stack->addWidget(ui::page(root));
    QVBoxLayout *b = nullptr;
    root->addWidget(ui::section(QStringLiteral("Backups"), QStringLiteral("Every change makes one first."), b));
    m_backupInfo = ui::label(QString());
    b->addWidget(m_backupInfo);
    m_backupDir = new QLineEdit;
    m_backupDir->setReadOnly(true);
    auto *changeBk = ui::button(QStringLiteral("Change"));
    auto *defaultBk = ui::button(QStringLiteral("Use the normal folder"), QStringLiteral("link"));
    auto *br = row(b);
    br->addWidget(ui::field(QStringLiteral("Folder for backups"), m_backupDir), 1);
    br->addWidget(changeBk, 0, Qt::AlignBottom);
    m_maxBackups = new QSpinBox;
    m_maxBackups->setRange(0, 1000);
    m_maxBackups->setSpecialValueText(QStringLiteral("Keep all of them"));
    m_maxBackups->setSuffix(QStringLiteral(" per account"));
    m_maxBackups->setMinimumWidth(200);
    row(b)->addWidget(ui::field(QStringLiteral("How many to keep"), m_maxBackups, QStringLiteral("The oldest ones go first")), 0, Qt::AlignLeft);
    auto *bl = row(b);
    auto *manage = ui::button(QStringLiteral("See your backups"), QStringLiteral("link"));
    auto *openBk = ui::button(QStringLiteral("Open the folder"), QStringLiteral("link"));
    bl->setSpacing(18);
    bl->addWidget(manage);
    bl->addWidget(openBk);
    bl->addWidget(defaultBk);
    bl->addStretch();
    connect(changeBk, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose backup folder"), m_ctx.backupDir());
        if (d.isEmpty())
            return;
        m_ctx.setBackupDir(d);
        m_ctx.notify(ToastType::Success, QStringLiteral("Backup folder changed"), QStringLiteral("The ones you have still work."));
        sync();
    });
    connect(defaultBk, &QPushButton::clicked, this, [this] {
        m_ctx.setBackupDir(Paths::defaultBackupDir());
        sync();
    });
    connect(openBk, &QPushButton::clicked, this, [this] { win::openFolder(Paths::ensure(m_ctx.backupDir())); });
    connect(manage, &QPushButton::clicked, this, [this] { m_ctx.showIniSubTab(3); });
    connect(m_maxBackups, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_syncing) return;
        const int previous = m_ctx.settings().maxBackupsPerFile;
        if (v > 0 && (previous == 0 || v < previous)) {
            // Lowering the limit deletes backups: ask once, explicitly.
            int wouldRemove = 0;
            QHash<QString, int> counts;
            for (const BackupEntry &e : m_ctx.backups().entries())
                if (++counts[fileutil::normalizedPath(e.originalPath)] > v)
                    ++wouldRemove;
            if (wouldRemove > 0
                && !dialogs::confirm(this, QStringLiteral("Delete %1?").arg(ui::count(wouldRemove, QStringLiteral("old backup"))),
                                     QStringLiteral("Keeping %1 per account deletes the oldest ones now. They can't be brought back.").arg(v),
                                     QStringLiteral("Delete old backups"), true)) {
                m_syncing = true;
                m_maxBackups->setValue(previous);
                m_syncing = false;
                return;
            }
            m_ctx.settings().maxBackupsPerFile = v;
            const int removed = m_ctx.backups().prune(v);
            if (removed > 0) {
                m_ctx.backupsEdited();
                m_ctx.notify(ToastType::Success, QStringLiteral("%1 deleted").arg(ui::count(removed, QStringLiteral("old backup"))));
            }
        }
        m_ctx.settings().maxBackupsPerFile = v;
        m_ctx.settingsEdited();
        sync();
    });

    QVBoxLayout *ds = nullptr;
    root->addWidget(ui::section(QStringLiteral("Your data"), QString(), ds));
    m_dataDir = ui::label(QString());
    m_dataDir->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_dataDir->setWordWrap(true);
    ds->addWidget(m_dataDir);
    auto *dsr = row(ds);
    auto *exportD = ui::button(QStringLiteral("Save my data to a file"), QString(), QString(), QStringLiteral("For another PC"));
    auto *importD = ui::button(QStringLiteral("Bring data in"));
    auto *openData = ui::button(QStringLiteral("Open the folder"), QStringLiteral("link"));
    dsr->addWidget(exportD);
    dsr->addWidget(importD);
    dsr->addSpacing(8);
    dsr->addWidget(openData);
    dsr->addStretch();
    connect(openData, &QPushButton::clicked, this, [] { win::openFolder(Paths::dataDir()); });
    connect(exportD, &QPushButton::clicked, this, &SettingsPage::exportData);
    connect(importD, &QPushButton::clicked, this, &SettingsPage::importData);

    QVBoxLayout *rs = nullptr;
    root->addWidget(ui::section(QStringLiteral("Start over"), QString(), rs));
    auto *rr = row(rs);
    auto *resetSettings = ui::button(QStringLiteral("Reset the settings"), QStringLiteral("danger"), QString(),
                                     QString());
    auto *deletePresets = ui::button(QStringLiteral("Delete all presets"), QStringLiteral("danger"));
    auto *deleteBackups = ui::button(QStringLiteral("Delete all backups"), QStringLiteral("danger"));
    rr->addWidget(resetSettings);
    rr->addWidget(deletePresets);
    rr->addWidget(deleteBackups);
    rr->addStretch();
    connect(resetSettings, &QPushButton::clicked, this, [this] {
        if (!dialogs::confirm(this, QStringLiteral("Reset the settings?"),
                              QStringLiteral("Your presets, backups and values stay."),
                              QStringLiteral("Reset them"), true))
            return;
        // Choices about privacy: only their switches change them.
        const bool shared = m_ctx.settings().shareUse, names = m_ctx.settings().findAccountNames;
        m_ctx.settings().resetPreferences();
        m_ctx.settings().shareUse = shared;
        m_ctx.settings().findAccountNames = names;
        m_ctx.saveNow();
        m_ctx.backups().setBackupDir(m_ctx.backupDir());
        m_ctx.theme().apply();
        Q_EMIT m_ctx.theme().backgroundChanged();
        m_ctx.rescan();
        sync();
        m_ctx.notify(ToastType::Success, QStringLiteral("Settings reset"));
    });
    connect(deletePresets, &QPushButton::clicked, this, [this] {
        const int n = m_ctx.presets().presets().size();
        if (n == 0) {
            m_ctx.notify(ToastType::Info, QStringLiteral("No presets to delete"));
            return;
        }
        if (!dialogs::confirm(this, QStringLiteral("Delete all %1 presets?").arg(n), QStringLiteral("They can't be brought back."),
                              QStringLiteral("Delete %1 presets").arg(n), true))
            return;
        bool ok = false;
        const QString typed = dialogs::askText(this, QStringLiteral("Are you sure?"), QStringLiteral("Type DELETE to go on"), QString(), &ok, QStringLiteral("Delete them"));
        if (!ok || typed != QLatin1String("DELETE")) {
            m_ctx.notify(ToastType::Info, QStringLiteral("Nothing was deleted"));
            return;
        }
        const auto all = m_ctx.presets().presets();
        for (const Preset &p : all)
            m_ctx.presets().remove(p.id);
        m_ctx.presetsEdited();
        m_ctx.notify(ToastType::Success, QStringLiteral("%1 presets deleted").arg(n));
    });
    connect(deleteBackups, &QPushButton::clicked, this, [this] {
        const auto all = m_ctx.backups().entries();
        if (all.isEmpty()) {
            m_ctx.notify(ToastType::Info, QStringLiteral("No backups to delete"));
            return;
        }
        if (!dialogs::confirm(this, QStringLiteral("Delete all %1 backups?").arg(all.size()),
                              QStringLiteral("You can't undo earlier changes after this."),
                              QStringLiteral("Delete all backups"), true))
            return;
        int removed = 0;
        for (const BackupEntry &e : all)
            removed += m_ctx.backups().remove(e.id, nullptr) ? 1 : 0;
        m_ctx.backupsEdited();
        m_ctx.notify(ToastType::Success, QStringLiteral("%1 backups deleted").arg(removed));
        sync();
    });

    root->addStretch();

    connect(&m_ctx, &AppContext::discoveryChanged, this, &SettingsPage::sync);
    connect(&m_ctx, &AppContext::backupsChanged, this, &SettingsPage::sync);
    connect(&m_ctx.theme(), &ThemeManager::changed, this, &SettingsPage::sync);
    sync();
}

void SettingsPage::sync()
{
    m_syncing = true;
    auto &s = m_ctx.settings();
    QStringList games;
    for (const GameInstall &gi : m_ctx.games())
        games << QStringLiteral("Found with %1: %2").arg(gi.source, QDir::toNativeSeparators(gi.path));
    m_games->setText(games.isEmpty() ? QStringLiteral("Not found.") : games.join(QLatin1Char('\n')));
    m_gameDir->setText(QDir::toNativeSeparators(s.manualGameDir));
    m_clearGame->setVisible(!s.manualGameDir.isEmpty());
    m_autoDetect->setChecked(s.autoDetectGame);
    m_dirs->clear();
    for (const QString &d : s.manualConfigDirs) {
        auto *item = new QListWidgetItem(QDir::toNativeSeparators(d), m_dirs);
        item->setData(Qt::UserRole, d);
        if (!QDir(d).exists())
            item->setForeground(m_ctx.theme().color(ColorRole::Error));
    }
    m_dirs->setVisible(!s.manualConfigDirs.isEmpty());
    m_removeDir->setVisible(!s.manualConfigDirs.isEmpty());
    m_removeDir->setEnabled(false);
    const auto accounts = m_ctx.targets().size();
    m_detected->setText(accounts == 0 ? QStringLiteral("No accounts found yet. Start Siege once.") : QStringLiteral("Found %1.").arg(ui::count(accounts, QStringLiteral("account"))));
    m_rescanStartup->setChecked(s.rescanOnStartup);
    m_shareUse->setChecked(s.shareUse);
    m_findNames->setChecked(s.findAccountNames);
    m_backupDir->setText(QDir::toNativeSeparators(m_ctx.backupDir()));
    m_maxBackups->setValue(s.maxBackupsPerFile);
    m_backupInfo->setText(m_ctx.backups().entries().isEmpty() ? QStringLiteral("No backups yet.")
                                                                : QStringLiteral("You have %1, %2 in total.").arg(ui::count(m_ctx.backups().entries().size(), QStringLiteral("backup")), fileutil::humanSize(m_ctx.backups().totalSize())));
    m_startTab->setCurrentIndex(s.rememberLastTab ? 0 : std::max(1, m_startTab->findData(s.startTab)));
    m_toastSecs->setValue(s.toastSeconds);
    m_maximized->setChecked(s.startMaximized);
    m_tooltips->setChecked(s.showTooltips);
    m_confirmDelete->setChecked(s.confirmPresetDelete);
    m_exportDir->setText(QDir::toNativeSeparators(m_ctx.exportDir()));
    m_copyFormat->setCurrentIndex(std::max(0, m_copyFormat->findData(s.copyFormat)));
    m_exportFormat->setCurrentIndex(std::max(0, m_exportFormat->findData(s.exportFormat)));
    const bool desktop = win::shortcutExists(win::desktopShortcutPath()), start = win::shortcutExists(win::startMenuShortcutPath());
    m_shortcutState->setText(desktop && start ? QStringLiteral("Both are there already") : desktop ? QStringLiteral("Already on the desktop") : start ? QStringLiteral("Already in the Start menu") : QString());
    m_assoc->setChecked(win::isPresetFileTypeRegistered());
    m_dataDir->setText(QDir::toNativeSeparators(Paths::dataDir()));
    m_syncing = false;
}

void SettingsPage::exportData()
{
    m_ctx.saveNow();
    QJsonArray presets;
    for (const Preset &p : m_ctx.presets().presets())
        presets.append(p.toJson());
    QJsonArray community;
    for (const ProPlayer &p : m_ctx.pros().players())
        if (p.userAdded)
            community.append(p.toJson());
    QJsonObject settings;
    QFile f(Paths::settingsFile());
    if (f.open(QIODevice::ReadOnly))
        settings = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-data")},
                           {QStringLiteral("version"), 1},
                           {QStringLiteral("exported"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                           {QStringLiteral("presets"), presets},
                           {QStringLiteral("communityPlayers"), community},
                           {QStringLiteral("settings"), settings}};
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save my data"),
                                                      m_ctx.exportDir() + QStringLiteral("/r6studio_data_%1.json").arg(QDate::currentDate().toString(QStringLiteral("yyyyMMdd"))),
                                                      QStringLiteral("JSON (*.json)"));
    if (file.isEmpty())
        return;
    QString err;
    if (fileutil::writeAtomic(file, QJsonDocument(root).toJson(QJsonDocument::Indented), &err)) {
        m_ctx.rememberExportDir(file);
        m_ctx.notify(ToastType::Success, QStringLiteral("Your data is saved"), QStringLiteral("%1 and %2").arg(ui::count(presets.size(), QStringLiteral("preset")), ui::count(community.size(), QStringLiteral("player"))));
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not save"), err);
    }
}

void SettingsPage::importData()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Bring data in"), QString(), QStringLiteral("JSON (*.json)"));
    if (file.isEmpty())
        return;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("That file can't be opened"), f.errorString());
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("r6studio-data")) {
        dialogs::message(this, QStringLiteral("That is not R6 Studio data"), QStringLiteral("Choose a file made with \"Save my data to a file\"."), QStringLiteral("warning"));
        return;
    }
    const QJsonArray presets = root.value(QStringLiteral("presets")).toArray();
    const QJsonArray community = root.value(QStringLiteral("communityPlayers")).toArray();
    const QJsonObject settings = root.value(QStringLiteral("settings")).toObject();
    if (!dialogs::confirm(this, QStringLiteral("Bring this data in?"),
                          QStringLiteral("Adds %1 and %2. Your look, favourites and values are replaced.")
                              .arg(ui::count(presets.size(), QStringLiteral("preset")), ui::count(community.size(), QStringLiteral("player"))),
                          QStringLiteral("Bring it in")))
        return;
    for (const QJsonValue &v : presets) {
        Preset p = Preset::fromJson(v.toObject());
        p.name = m_ctx.presets().uniqueName(p.name);
        m_ctx.presets().add(p);
    }
    for (const QJsonValue &v : community) {
        ProPlayer p = ProPlayer::fromJson(v.toObject());
        p.id.clear();
        m_ctx.pros().addOrUpdateCommunity(p, nullptr);
    }
    if (!settings.isEmpty()) {
        m_ctx.settings().appearance = AppearanceSettings::fromJson(settings.value(QStringLiteral("appearance")).toObject());
        if (!QFileInfo::exists(m_ctx.settings().appearance.background.path))
            m_ctx.settings().appearance.background.path.clear();
        const QJsonObject prof = settings.value(QStringLiteral("profile")).toObject();
        if (!prof.isEmpty())
            m_ctx.setActiveProfile(SensitivityProfile::fromJson(prof.value(QStringLiteral("settings")).toObject()), prof.value(QStringLiteral("name")).toString());
        for (const QJsonValue &v : settings.value(QStringLiteral("favoritePros")).toArray())
            m_ctx.setFavoritePro(v.toString(), true);
        m_ctx.theme().apply();
        Q_EMIT m_ctx.theme().backgroundChanged();
        m_ctx.settingsEdited();
    }
    m_ctx.presetsEdited();
    Q_EMIT m_ctx.prosChanged();
    m_ctx.recordImport(file, QStringLiteral("Data"));
    m_ctx.notify(ToastType::Success, QStringLiteral("Your data is in"), QStringLiteral("%1 and %2 added").arg(ui::count(presets.size(), QStringLiteral("preset")), ui::count(community.size(), QStringLiteral("player"))));
}

} // namespace r6
