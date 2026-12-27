#include "ui/ini_manager/IniManagerPage.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/ini/IniDiff.h"
#include "core/ini/SiegeKeys.h"
#include "core/presets/PresetImporter.h"
#include "core/utilities/FileUtil.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PresetEditorDialog.h"
#include "ui/ini_manager/BackupsView.h"
#include "ui/ini_manager/IniCompareView.h"
#include "ui/ini_manager/IniEditorView.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/IniHighlighter.h"
#include "ui/widgets/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QStackedWidget>
#include <QTimer>
#include <QTableWidget>
#include <QVBoxLayout>

namespace r6 {

namespace {
QString valueId(const QString &section, const QString &key) { return section.toLower() + QLatin1Char('/') + key.toLower(); }
} // namespace

IniManagerPage::IniManagerPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 0);
    head->setSpacing(14);
    head->addWidget(new ui::PageHeader(QStringLiteral("Game files"), QString()));
    m_tabs = ui::SegmentedControl::tabs({QStringLiteral("Import"), QStringLiteral("Edit"), QStringLiteral("Compare"), QStringLiteral("Backups")});
    head->addWidget(m_tabs);
    root->addLayout(head);

    // Editor, Compare and Backups are created the first time they are opened.
    m_stack = new QStackedWidget;
    m_stack->addWidget(buildImportView());
    for (int i = 0; i < 3; ++i)
        m_stack->addWidget(new QWidget);
    root->addWidget(m_stack, 1);

    connect(m_tabs, &ui::SegmentedControl::currentChanged, this, &IniManagerPage::showSubTab);
    connect(&m_ctx, &AppContext::discoveryChanged, this, &IniManagerPage::refreshTargets);
    connect(&m_ctx, &AppContext::iniImportRequested, this, &IniManagerPage::importFile);
    connect(&m_ctx, &AppContext::iniSubTabRequested, this, &IniManagerPage::showSubTab);
    refreshTargets();
}

void IniManagerPage::replaceSubView(int index, QWidget *view)
{
    QWidget *old = m_stack->widget(index);
    const bool wasCurrent = m_stack->currentIndex() == index;
    m_stack->insertWidget(index, view);
    m_stack->removeWidget(old);
    old->deleteLater();
    if (wasCurrent)
        m_stack->setCurrentIndex(index);
}

IniEditorView *IniManagerPage::editor()
{
    if (!m_editor) {
        m_editor = new IniEditorView(m_ctx);
        replaceSubView(1, m_editor);
    }
    return m_editor;
}

IniCompareView *IniManagerPage::compareView()
{
    if (!m_compare) {
        m_compare = new IniCompareView(m_ctx);
        replaceSubView(2, m_compare);
    }
    return m_compare;
}

BackupsView *IniManagerPage::backupsView()
{
    if (!m_backupsView) {
        m_backupsView = new BackupsView(m_ctx);
        connect(m_backupsView, &BackupsView::compareRequested, this, [this](const QString &a, const QString &b) {
            compareView()->setSources(a, b);
            showSubTab(2);
        });
        connect(m_backupsView, &BackupsView::openInEditorRequested, this, [this](const QString &path) {
            editor()->openFile(path);
            showSubTab(1);
        });
        replaceSubView(3, m_backupsView);
    }
    return m_backupsView;
}

bool IniManagerPage::hasUnsavedEdits() const { return m_editor && m_editor->hasUnsavedChanges(); }

void IniManagerPage::showSubTab(int index)
{
    if (index == 1)
        editor();
    else if (index == 2)
        compareView();
    else if (index == 3)
        backupsView();
    m_tabs->setCurrent(index);
    m_stack->setCurrentIndex(index);
}

QWidget *IniManagerPage::buildImportView()
{
    auto *view = new QWidget;
    auto *outer = new QVBoxLayout(view);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *page = new QWidget;
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(ui::kPageMargin, 22, ui::kPageMargin, 16);
    root->setSpacing(20);
    outer->addWidget(page, 1);

    // ---- The file
    m_drop = new ui::DropZone(QString(), QString(), {QStringLiteral("ini")});
    m_drop->setFileFilter(QStringLiteral("INI files (*.ini);;All files (*.*)"));
    m_choose = ui::button(QString());
    m_fileMenu = ui::button(QStringLiteral("More"), QStringLiteral("link"));
    m_remove = ui::button(QStringLiteral("Remove"), QStringLiteral("link"));
    m_drop->makeStrip({m_choose, m_fileMenu, m_remove});
    connect(m_drop, &ui::DropZone::fileDropped, this, &IniManagerPage::importFile);
    connect(m_drop, &ui::DropZone::rejected, this, [this](const QString &why) { m_ctx.notify(ToastType::Warning, QStringLiteral("That file can't be used"), why); });
    connect(m_choose, &QPushButton::clicked, m_drop, &ui::DropZone::browse);
    connect(m_remove, &QPushButton::clicked, this, &IniManagerPage::clearImport);
    connect(m_fileMenu, &QPushButton::clicked, this, &IniManagerPage::showFileMenu);
    root->addWidget(m_drop);
    m_issues = ui::notice(QString(), QStringLiteral("warning"));
    m_issues->hide();
    root->addWidget(m_issues);

    // ---- What is different
    auto *cols = new QHBoxLayout;
    cols->setSpacing(48);
    auto *left = new QVBoxLayout;
    left->setSpacing(10);
    auto *head = new QHBoxLayout;
    head->setSpacing(16);
    m_title = ui::label(QString(), QStringLiteral("h3"));
    m_rest = ui::label(QString(), QStringLiteral("muted"));
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(m_title);
    titles->addWidget(m_rest);
    head->addLayout(titles, 1);
    m_category = new QComboBox;
    m_category->setAccessibleName(QStringLiteral("Kind of setting"));
    m_category->addItem(QStringLiteral("Every kind"));
    for (Category c : allCategories())
        m_category->addItem(categoryName(c));
    head->addWidget(m_category);
    m_showAll = new QCheckBox(QStringLiteral("Show the ones that match"));
    head->addWidget(m_showAll);
    left->addLayout(head);
    m_changes = new QTableWidget(0, 4);
    m_changes->setHorizontalHeaderLabels({QStringLiteral("Setting"), QStringLiteral("In game now"), QStringLiteral("In this file"), QStringLiteral("Use it")});
    ui::styleTable(m_changes);
    m_changes->setSelectionMode(QAbstractItemView::NoSelection);
    m_changes->verticalHeader()->setDefaultSectionSize(54);
    m_changes->setItemDelegateForColumn(0, new ui::TwoLineDelegate(m_changes));
    m_changes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    left->addWidget(m_changes, 1);
    left->addStretch(0); // keeps the heading at the top while the table is hidden
    connect(m_category, &QComboBox::currentIndexChanged, this, &IniManagerPage::refreshPreview);
    connect(m_showAll, &QCheckBox::toggled, this, &IniManagerPage::refreshPreview);
    connect(m_changes, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_filling || item->column() != 3)
            return;
        const QString id = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked)
            m_skipped.remove(id);
        else
            m_skipped.insert(id);
        updateBar();
    });

    // Without a file: what to do here, and the files used before.
    m_intro = new QWidget;
    auto *il = new QVBoxLayout(m_intro);
    il->setContentsMargins(0, 0, 0, 0);
    il->setSpacing(6);
    il->addWidget(ui::label(QStringLiteral("Put someone's settings in your game"), QStringLiteral("h3")));
    il->addWidget(ui::label(QStringLiteral("Choose a GameSettings.ini, tick what you want and press Apply.")));
    il->addSpacing(18);
    m_recentTitle = ui::label(QStringLiteral("Recent files"), QStringLiteral("h3"));
    il->addWidget(m_recentTitle);
    m_recent = new QVBoxLayout;
    m_recent->setSpacing(0);
    il->addLayout(m_recent);
    il->addStretch();

    m_body = new QStackedWidget;
    m_body->addWidget(m_intro);
    auto *table = new QWidget;
    left->setContentsMargins(0, 0, 0, 0);
    table->setLayout(left);
    m_body->addWidget(table);
    cols->addWidget(m_body, 1);

    // ---- Where it goes
    auto *right = new QWidget;
    right->setFixedWidth(290);
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(6);
    m_accountsTitle = ui::label(QString(), QStringLiteral("h3"));
    m_tickAll = ui::button(QString(), QStringLiteral("link"));
    connect(m_tickAll, &QPushButton::clicked, this, [this] {
        const bool on = m_ctx.selectedTargets().isEmpty();
        for (const ConfigTarget &t : m_ctx.targets())
            m_ctx.setSelected(t.filePath, on);
        refreshTargets();
    });
    auto *accountsHead = new QHBoxLayout;
    accountsHead->addWidget(m_accountsTitle);
    accountsHead->addStretch();
    accountsHead->addWidget(m_tickAll);
    rl->addLayout(accountsHead);
    auto *list = new QWidget;
    m_accounts = new QVBoxLayout(list);
    m_accounts->setContentsMargins(0, 0, 0, 0);
    m_accounts->setSpacing(0);
    m_accountScroll = ui::scroll(list);
    rl->addWidget(m_accountScroll, 1);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(16);
    auto *addFolder = ui::button(QStringLiteral("Add another folder"));
    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose a folder with Siege settings"));
        if (!dir.isEmpty())
            m_ctx.addManualConfigDir(dir);
    });
    auto *rescan = ui::button(QStringLiteral("Scan again"), QStringLiteral("link"));
    connect(rescan, &QPushButton::clicked, &m_ctx, &AppContext::rescan);
    connect(&m_ctx, &AppContext::scanningChanged, rescan, [rescan](bool on) { rescan->setEnabled(!on); });
    buttons->addWidget(addFolder);
    buttons->addWidget(rescan);
    buttons->addStretch();
    rl->addSpacing(8);
    rl->addLayout(buttons);
    rl->addStretch();
    cols->addWidget(right);
    root->addLayout(cols, 1);

    // ---- Bottom bar
    m_barText = ui::label(QString());
    m_savePreset = ui::button(QStringLiteral("Save as preset"));
    connect(m_savePreset, &QPushButton::clicked, this, &IniManagerPage::saveAsPreset);
    m_apply = ui::button(QString(), QStringLiteral("primary"));
    connect(m_apply, &QPushButton::clicked, this, &IniManagerPage::applyImport);
    m_bar = ui::actionBar(m_barText, {m_savePreset, m_apply});
    outer->addWidget(m_bar);
    connect(&m_ctx, &AppContext::recentChanged, this, &IniManagerPage::refreshRecent);
    refreshRecent();
    showFileState();
    return view;
}

void IniManagerPage::showFileState()
{
    const bool has = m_import.has_value();
    m_body->setCurrentIndex(has ? 1 : 0);
    m_bar->setVisible(has);
    m_fileMenu->setVisible(has);
    m_remove->setVisible(has);
    m_choose->setText(has ? QStringLiteral("Choose another file") : QStringLiteral("Choose a file"));
    m_accountsTitle->setText(has ? QStringLiteral("Put them in") : QStringLiteral("Accounts on this PC"));
    if (!has) {
        m_drop->setTexts(QStringLiteral("Drop a GameSettings.ini here"), QString());
        m_drop->setToolTip(QString());
        m_issues->hide();
        return;
    }
    const qsizetype warnings = m_report.count(ValidationIssue::Severity::Warning);
    m_drop->setTexts(QFileInfo(m_importPath).fileName(),
                     !m_report.ok()  ? QStringLiteral("This file has errors.")
                     : warnings > 0  ? QStringLiteral("%1, %2")
                                          .arg(ui::count(m_report.keyCount, QStringLiteral("setting")), ui::count(warnings, QStringLiteral("warning")))
                                     : ui::count(m_report.keyCount, QStringLiteral("setting")));
    m_drop->setToolTip(QDir::toNativeSeparators(m_importPath));
}

void IniManagerPage::showFileMenu()
{
    if (!m_import)
        return;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Edit this file"), this, [this] {
        editor()->openFile(m_importPath);
        showSubTab(1);
    });
    menu.addAction(QStringLiteral("Compare it with my settings"), this, [this] {
        const auto p = m_ctx.primaryTarget();
        compareView()->setSources(p ? QString(QStringLiteral("file:") + p->filePath) : QString(), QStringLiteral("file:") + m_importPath);
        showSubTab(2);
    });
    menu.addAction(QStringLiteral("Look inside the file"), this, &IniManagerPage::showRawFile);
    menu.addAction(QStringLiteral("Show in Explorer"), this, [this] { win::revealInExplorer(m_importPath); });
    menu.exec(m_fileMenu->mapToGlobal(QPoint(0, m_fileMenu->height() + 4)));
}

void IniManagerPage::showRawFile()
{
    R6Dialog d(this, QFileInfo(m_importPath).fileName(), QDir::toNativeSeparators(m_importPath), QStringLiteral("ini"));
    d.resize(820, 640);
    auto *raw = new QPlainTextEdit(m_import->toText());
    raw->setReadOnly(true);
    QFont mono;
    mono.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"), QStringLiteral("Courier New")}); // Cascadia: Windows 11 only
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSizeF(9.5);
    raw->setFont(mono);
    new IniHighlighter(raw->document());
    d.body()->addWidget(raw, 1);
    auto *close = d.addButton(QStringLiteral("Close"), QStringLiteral("primary"));
    connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
}

void IniManagerPage::saveAsPreset()
{
    if (!m_import)
        return;
    const PresetImportResult r = PresetImporter::fromIni(*m_import, QFileInfo(m_importPath).completeBaseName());
    if (!r.ok()) {
        dialogs::message(this, QStringLiteral("No sensitivity in this file"), r.error, QStringLiteral("warning"));
        return;
    }
    Preset p = r.presets.first();
    p.settings.dpi = m_ctx.activeProfile().dpi;
    PresetEditorDialog d(m_ctx, p, PresetEditorDialog::Mode::Review, this, r.ignored);
    if (d.exec() == QDialog::Accepted) {
        m_ctx.presets().add(d.preset());
        m_ctx.presetsEdited();
        m_ctx.notify(ToastType::Success, QStringLiteral("Preset saved"), d.preset().name);
    }
}

void IniManagerPage::refreshRecent()
{
    ui::clearLayout(m_recent);
    int shown = 0;
    for (const RecentImport &r : m_ctx.settings().recentImports) {
        if (r.kind != QLatin1String("INI") || shown == 6 || !QFileInfo::exists(r.path))
            continue;
        ++shown;
        auto *line = new QHBoxLayout;
        line->setContentsMargins(0, 9, 0, 9);
        line->setSpacing(14);
        // The folder tells apart files that are all called GameSettings.ini.
        const QFileInfo info(r.path);
        auto *name = ui::label(QStringLiteral("%1 in %2").arg(info.fileName(), info.dir().dirName()));
        name->setToolTip(QDir::toNativeSeparators(r.path));
        name->setMinimumWidth(0);
        name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        line->addWidget(name, 1);
        line->addWidget(ui::label(ui::whenText(r.when), QStringLiteral("muted")));
        auto *open = ui::button(QStringLiteral("Use again"), QStringLiteral("link"));
        const QString path = r.path;
        connect(open, &QPushButton::clicked, this, [this, path] { importFile(path); });
        line->addWidget(open);
        m_recent->addLayout(line);
        m_recent->addWidget(ui::divider());
    }
    m_recentTitle->setVisible(shown > 0);
}

void IniManagerPage::showAccountMenu(const ConfigTarget &t, QWidget *button)
{
    const QString path = t.filePath;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Edit these settings"), this, [this, path] {
        editor()->openFile(path);
        showSubTab(1);
    });
    menu.addAction(QStringLiteral("Back up now"), this, [this, path] {
        QString err;
        if (m_ctx.backups().createFromFile(path, QStringLiteral("Manual backup"), &err)) {
            m_ctx.backupsEdited();
            m_ctx.notify(ToastType::Success, QStringLiteral("Backup created"), m_ctx.accountName(path));
        } else {
            m_ctx.notify(ToastType::Error, QStringLiteral("Backup failed"), err);
        }
    });
    menu.addAction(QStringLiteral("Show in Explorer"), this, [path] { win::revealInExplorer(path); });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Rename..."), this, [this, path] {
        const QString now = m_ctx.accountName(path);
        bool ok = false;
        const QString name = dialogs::askText(this, QStringLiteral("Rename this account"), QStringLiteral("Name"), now, &ok);
        if (ok)
            m_ctx.setAccountName(path, name);
    });
    const auto primary = m_ctx.primaryTarget();
    auto *main = menu.addAction(QStringLiteral("Use as my main account"), this, [this, path] { m_ctx.setPrimaryTarget(path); });
    main->setCheckable(true);
    main->setChecked(primary && fileutil::samePath(primary->filePath, path));
    if (t.manual) {
        const QString root = t.rootPath;
        menu.addSeparator();
        menu.addAction(QStringLiteral("Stop using this folder"), this, [this, root] {
            if (dialogs::confirm(this, QStringLiteral("Stop using this folder?"),
                                 QStringLiteral("%1\nNo files are deleted.").arg(QDir::toNativeSeparators(root)), QStringLiteral("Stop using it")))
                m_ctx.removeManualConfigDir(root);
        });
    }
    menu.exec(button->mapToGlobal(QPoint(button->width() - menu.sizeHint().width(), button->height() + 4)));
}

void IniManagerPage::refreshTargets()
{
    ui::clearLayout(m_accounts);
    const auto targets = m_ctx.targetsMainFirst();
    const auto primary = m_ctx.primaryTarget();
    for (const ConfigTarget &t : targets) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 10, 0, 10);
        row->setSpacing(8);
        auto *texts = new QVBoxLayout;
        texts->setSpacing(1);
        auto *check = new QCheckBox(m_ctx.accountName(t));
        check->setChecked(m_ctx.isSelected(t.filePath) && !t.cloudOnly);
        check->setEnabled(!t.cloudOnly);
        check->setToolTip(QStringLiteral("%1\nWindows user: %2, %3").arg(QDir::toNativeSeparators(t.filePath), t.profileName.isEmpty() ? QStringLiteral("unknown") : t.profileName,
                                                                         fileutil::humanSize(t.size)));
        const QString path = t.filePath;
        connect(check, &QCheckBox::toggled, this, [this, path](bool on) {
            m_ctx.setSelected(path, on);
            refreshPreview();
        });
        texts->addWidget(check);
        QStringList about;
        if (targets.size() > 1 && primary && fileutil::samePath(primary->filePath, t.filePath))
            about << QStringLiteral("Your main account.");
        if (t.manual)
            about << QStringLiteral("In a folder you added.");
        if (t.readOnly)
            about << QStringLiteral("Read-only.");
        about << (t.cloudOnly ? QStringLiteral("Only on OneDrive. Open its folder once to download it.") : QStringLiteral("Changed %1").arg(ui::whenText(t.modified)));
        auto *meta = ui::label(about.join(QLatin1Char(' ')), t.cloudOnly || t.readOnly ? QStringLiteral("warning") : QStringLiteral("muted"));
        meta->setWordWrap(true);
        meta->setContentsMargins(28, 0, 0, 0);
        texts->addWidget(meta);
        row->addLayout(texts, 1);
        auto *more = ui::iconButton(QStringLiteral("more"), QStringLiteral("More for %1").arg(m_ctx.accountName(t)));
        connect(more, &QPushButton::clicked, this, [this, t, more] { showAccountMenu(t, more); });
        row->addWidget(more, 0, Qt::AlignTop);
        m_accounts->addLayout(row);
        m_accounts->addWidget(ui::divider());
    }
    if (targets.isEmpty()) {
        auto *none = ui::label(m_ctx.scanning() ? QStringLiteral("Looking for your accounts...")
                                                : QStringLiteral("No accounts found. Start Siege once, or add the folder."),
                               QStringLiteral("muted"));
        none->setWordWrap(true);
        m_accounts->addWidget(none);
    }
    m_accounts->addStretch();
    // New rows only count for the layout once they are shown, which happens on the next turn of the event loop.
    QTimer::singleShot(0, this, [this] {
        m_accounts->activate();
        m_accountScroll->setMaximumHeight(std::max(m_accounts->hasHeightForWidth() ? m_accounts->heightForWidth(290) : 0, m_accounts->sizeHint().height()) + 2);
    });
    refreshPreview();
}

void IniManagerPage::importFile(const QString &path)
{
    QString err;
    auto doc = IniDocument::load(path, &err);
    if (!doc) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not read this file"), err);
        return;
    }
    m_import = std::move(doc);
    m_importPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    m_report = IniValidator::validateImport(*m_import);
    m_skipped.clear();
    // File version, graphics card and hardware values belong to one PC: off unless asked for.
    for (const IniValue &v : IniDiff::valuesOf(*m_import))
        if (categorize(v.section, v.key) == Category::System)
            m_skipped.insert(valueId(v.section, v.key));
    m_ctx.recordImport(m_importPath, QStringLiteral("INI"));

    QStringList issues;
    for (const auto &i : m_report.issues)
        if (i.severity != ValidationIssue::Severity::Info)
            issues << (i.line >= 0 ? QStringLiteral("Line %1: %2").arg(i.line + 1).arg(i.message) : i.message);
    showFileState();
    ui::setNotice(m_issues, issues.mid(0, 5).join(QLatin1Char('\n')) + (issues.size() > 5 ? QStringLiteral("\nAnd %1 more.").arg(issues.size() - 5) : QString()),
                  m_report.ok() ? QStringLiteral("warning") : QStringLiteral("error"));
    refreshPreview();
    showSubTab(0);
}

void IniManagerPage::clearImport()
{
    m_import.reset();
    m_importPath.clear();
    m_skipped.clear();
    showFileState();
    refreshPreview();
}

void IniManagerPage::refreshPreview()
{
    m_filling = true;
    m_changes->setRowCount(0);
    m_different.clear();
    if (!m_import) {
        m_filling = false;
        updateBar();
        return;
    }
    // Compare with every ticked account at once; with none ticked, with all of them.
    QList<ConfigTarget> targets = m_ctx.selectedTargets();
    if (targets.isEmpty())
        targets = m_ctx.targets();
    QList<QPair<QString, IniDocument>> files;
    for (const ConfigTarget &t : std::as_const(targets))
        if (auto doc = t.cloudOnly ? std::nullopt : IniDocument::load(t.filePath, nullptr))
            files.append({m_ctx.accountName(t), std::move(*doc)});

    auto *tm = ThemeManager::instance();
    const int category = m_category->currentIndex();
    int same = 0, unknown = 0;
    const auto values = IniDiff::valuesOf(*m_import);
    for (const IniValue &v : values) {
        if (isOldScopeKey(v.key)) // Siege has no such scope any more
            continue;
        const QString id = valueId(v.section, v.key);
        QStringList now, perAccount;
        bool differs = false;
        for (const auto &f : std::as_const(files)) {
            const auto have = f.second.value(v.section, v.key);
            const QString shown = have ? readableValue(v.key, *have) : QStringLiteral("not there");
            if (have && *have != v.value)
                differs = true;
            if (have && !now.contains(shown))
                now << shown;
            perAccount << QStringLiteral("%1: %2").arg(f.first, shown);
        }
        const bool missing = now.isEmpty();
        if (differs)
            m_different.insert(id);
        else
            missing ? ++unknown : ++same;
        if ((!differs && !m_showAll->isChecked()) || (category > 0 && categorize(v.section, v.key) != allCategories()[category - 1]))
            continue;

        const int r = m_changes->rowCount();
        m_changes->insertRow(r);
        auto *name = new QTableWidgetItem(readableKey(v.key));
        name->setData(ui::TwoLineDelegate::SecondLineRole, readableKey(v.key) == v.key ? QString() : v.key);
        const KeySpec *spec = findVerifiedKey(v.key);
        name->setToolTip(QStringLiteral("[%1] %2%3").arg(v.section, v.key, spec ? QStringLiteral("\n") + spec->description : QString()));
        m_changes->setItem(r, 0, name);
        auto *current = new QTableWidgetItem(missing ? QStringLiteral("Not in your file") : now.size() > 2 ? QStringLiteral("Not the same everywhere") : now.join(QStringLiteral(" / ")));
        current->setToolTip(perAccount.join(QLatin1Char('\n')));
        if (missing)
            current->setForeground(tm->color(ColorRole::TextSecondary));
        m_changes->setItem(r, 1, current);
        auto *then = new QTableWidgetItem(readableValue(v.key, v.value));
        if (differs)
            then->setForeground(tm->color(ColorRole::PrimaryAccent));
        m_changes->setItem(r, 2, then);
        auto *use = new QTableWidgetItem;
        use->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        use->setCheckState(m_skipped.contains(id) ? Qt::Unchecked : Qt::Checked);
        use->setData(Qt::UserRole, id);
        use->setData(Qt::AccessibleTextRole, QStringLiteral("Use %1").arg(name->text()));
        m_changes->setItem(r, 3, use);
    }
    m_filling = false;
    m_changes->setVisible(m_changes->rowCount() > 0);
    const qsizetype n = m_different.size();
    m_title->setText(files.isEmpty() ? QStringLiteral("Nothing to compare with yet")
                     : n == 0        ? QStringLiteral("Everything already matches")
                     : n == 1        ? QStringLiteral("1 setting is different")
                                     : QStringLiteral("%1 settings are different").arg(n));
    QStringList rest;
    if (same > 0)
        rest << (n == 0 ? QStringLiteral("All %1 match").arg(same) : QStringLiteral("The other %1 already match").arg(same));
    if (unknown > 0 && !files.isEmpty())
        rest << QStringLiteral("%1 not in your files").arg(unknown);
    m_rest->setText(rest.join(QStringLiteral(", ")));
    m_rest->setVisible(!rest.isEmpty());
    m_showAll->setText(QStringLiteral("Show all"));
    updateBar();
}

void IniManagerPage::updateBar()
{
    const int accounts = int(m_ctx.selectedTargets().size());
    m_tickAll->setText(accounts > 0 ? QStringLiteral("Untick all") : QStringLiteral("Tick all"));
    m_tickAll->setVisible(m_ctx.targets().size() > 2);
    qsizetype chosen = 0;
    for (const QString &id : std::as_const(m_different))
        chosen += !m_skipped.contains(id);
    m_apply->setEnabled(m_import && m_report.ok() && accounts > 0 && chosen > 0);
    m_apply->setText(chosen > 0 && accounts > 0 ? QStringLiteral("Apply %1 to %2").arg(ui::count(chosen, QStringLiteral("setting")), ui::count(accounts, QStringLiteral("account")))
                                                : QStringLiteral("Apply"));
    m_barText->setText(!m_report.ok()        ? QStringLiteral("This file has errors.")
                       : m_ctx.targets().isEmpty() ? QStringLiteral("No accounts found yet.")
                       : accounts == 0       ? QStringLiteral("Tick at least one account.")
                       : m_different.isEmpty() ? QStringLiteral("Your game already has these settings.")
                       : chosen == 0         ? QStringLiteral("Tick at least one setting.")
                                             : QString());
}

void IniManagerPage::applyImport()
{
    if (!m_import || !m_report.ok())
        return;
    QList<IniValue> chosen;
    for (const IniValue &v : IniDiff::valuesOf(*m_import))
        if (!m_skipped.contains(valueId(v.section, v.key)) && !isOldScopeKey(v.key))
            chosen << v;
    applyflow::runNow(m_ctx, this, chosen, QFileInfo(m_importPath).fileName()); // this page already shows what changes
}

} // namespace r6
