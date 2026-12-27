#include "ui/ini_manager/BackupsView.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/utilities/FileUtil.h"
#include "core/utilities/Paths.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>

namespace r6 {

namespace {

/// The stored reason in plain words. The stored text stays as it is, so older backups read the same.
QString reasonText(const QString &reason)
{
    if (reason == QLatin1String("Apply to All"))
        return QStringLiteral("Before a change");
    if (reason == QLatin1String("Before restore"))
        return QStringLiteral("Before an undo");
    if (reason == QLatin1String("Manual backup"))
        return QStringLiteral("You asked for it");
    return reason;
}

} // namespace

BackupsView::BackupsView(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *page = new QVBoxLayout;
    page->setContentsMargins(ui::kPageMargin, 22, ui::kPageMargin, 16);
    page->setSpacing(16);
    root->addLayout(page, 1);

    auto *bl = new QHBoxLayout;
    bl->setSpacing(16);
    m_filter = new QComboBox;
    m_filter->setMinimumWidth(260);
    m_summary = ui::label(QString(), QStringLiteral("muted"));
    auto *now = ui::button(QStringLiteral("Back up now"), QString(), QString(), QStringLiteral("Make a backup of one or all accounts"));
    auto *folder = ui::button(QStringLiteral("Open backup folder"), QStringLiteral("link"));
    bl->addWidget(m_filter);
    bl->addWidget(m_summary, 1);
    bl->addWidget(folder);
    bl->addWidget(now);
    page->addLayout(bl);

    m_table = new QTableWidget(0, 5);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Made"), QStringLiteral("Account"), QStringLiteral("Why"), QStringLiteral("Size"),
                                        QStringLiteral("File")});
    ui::styleTable(m_table);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    page->addWidget(m_table, 1);
    page->addStretch();

    m_reveal = ui::button(QStringLiteral("Show file"), QStringLiteral("link"));
    m_compare = ui::button(QStringLiteral("Compare with now"), QStringLiteral("link"));
    m_delete = ui::button(QStringLiteral("Delete"), QStringLiteral("danger"));
    m_restore = ui::button(QStringLiteral("Put it back"), QStringLiteral("primary"));
    m_bar = ui::actionBar(ui::label(QString()), {m_reveal, m_compare, m_delete, m_restore});
    root->addWidget(m_bar);

    connect(m_filter, &QComboBox::currentIndexChanged, this, &BackupsView::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &BackupsView::updateButtons);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this] { restoreSelected(); });
    connect(m_restore, &QPushButton::clicked, this, &BackupsView::restoreSelected);
    connect(m_delete, &QPushButton::clicked, this, &BackupsView::deleteSelected);
    connect(m_compare, &QPushButton::clicked, this, [this] {
        if (const auto e = selected())
            Q_EMIT compareRequested(QStringLiteral("file:") + e->originalPath, QStringLiteral("backup:") + e->id);
    });
    connect(m_reveal, &QPushButton::clicked, this, [this] {
        if (const auto e = selected())
            win::revealInExplorer(e->backupPath);
    });
    connect(now, &QPushButton::clicked, this, &BackupsView::backupNow);
    connect(folder, &QPushButton::clicked, this, [this] {
        Paths::ensure(m_ctx.backupDir());
        win::openFolder(m_ctx.backupDir());
    });
    connect(&m_ctx, &AppContext::backupsChanged, this, &BackupsView::refresh);
    connect(&m_ctx, &AppContext::discoveryChanged, this, &BackupsView::refresh);
    refresh();
}

void BackupsView::refresh()
{
    const QString filter = m_filter->currentData().toString();
    const auto entries = m_ctx.backups().entries();
    {
        const QSignalBlocker b(m_filter);
        m_filter->clear();
        m_filter->addItem(QStringLiteral("All accounts"), QString());
        QSet<QString> seen;
        for (const BackupEntry &e : entries) {
            const QString key = fileutil::normalizedPath(e.originalPath);
            if (seen.contains(key))
                continue;
            seen.insert(key);
            m_filter->addItem(m_ctx.accountName(e.originalPath), e.originalPath);
            m_filter->setItemData(m_filter->count() - 1, QDir::toNativeSeparators(e.originalPath), Qt::ToolTipRole);
        }
        const int idx = m_filter->findData(filter);
        m_filter->setCurrentIndex(std::max(0, idx));
    }
    const QString active = m_filter->currentData().toString();
    m_table->setRowCount(0);
    int shown = 0;
    for (const BackupEntry &e : entries) {
        if (!active.isEmpty() && !fileutil::samePath(active, e.originalPath))
            continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        auto *when = new QTableWidgetItem(e.created.toString(QStringLiteral("d MMM yyyy, HH:mm:ss")));
        when->setData(Qt::UserRole, e.id);
        m_table->setItem(r, 0, when);
        m_table->setItem(r, 1, new QTableWidgetItem(m_ctx.accountName(e.originalPath)));
        m_table->setItem(r, 2, new QTableWidgetItem(reasonText(e.reason)));
        m_table->setItem(r, 3, new QTableWidgetItem(fileutil::humanSize(e.size)));
        auto *orig = new QTableWidgetItem(QDir::toNativeSeparators(e.originalPath));
        orig->setToolTip(QStringLiteral("Original: %1\nBackup: %2").arg(QDir::toNativeSeparators(e.originalPath), QDir::toNativeSeparators(e.backupPath)));
        if (!QFileInfo::exists(e.backupPath))
            orig->setForeground(ThemeManager::instance()->color(ColorRole::Error));
        m_table->setItem(r, 4, orig);
        ++shown;
    }
    m_summary->setText(entries.isEmpty() ? QStringLiteral("No backups yet. Every change makes one.")
                                         : QStringLiteral("%1, %2 in total").arg(ui::count(shown, QStringLiteral("backup")), fileutil::humanSize(m_ctx.backups().totalSize())));
    m_table->setVisible(!entries.isEmpty());
    m_filter->setVisible(!entries.isEmpty());
    m_bar->setVisible(!entries.isEmpty());
    updateButtons();
}

std::optional<BackupEntry> BackupsView::selected() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return std::nullopt;
    return m_ctx.backups().find(m_table->item(rows.first().row(), 0)->data(Qt::UserRole).toString());
}

void BackupsView::updateButtons()
{
    const bool has = selected().has_value();
    m_restore->setEnabled(has);
    m_compare->setEnabled(has);
    m_delete->setEnabled(has);
    m_reveal->setEnabled(has);
}

void BackupsView::restoreSelected()
{
    const auto e = selected();
    if (!e)
        return;
    if (!dialogs::confirm(this, QStringLiteral("Put this backup back?"),
                          QStringLiteral("%1 goes back to %2. You can undo this too.")
                              .arg(m_ctx.accountName(e->originalPath), e->created.toString(QStringLiteral("d MMM yyyy HH:mm:ss"))),
                          QStringLiteral("Put it back")))
        return;
    QString err;
    if (m_ctx.backups().restore(e->id, &err)) {
        m_ctx.notify(ToastType::Success, QStringLiteral("The backup is back"), m_ctx.accountName(e->originalPath));
        m_ctx.backupsEdited();
        m_ctx.rescan();
    } else {
        dialogs::message(this, QStringLiteral("Could not put it back"), err, QStringLiteral("error"));
    }
}

void BackupsView::deleteSelected()
{
    const auto e = selected();
    if (!e)
        return;
    if (!dialogs::confirm(this, QStringLiteral("Delete this backup?"),
                          QStringLiteral("%1, %2. It can't be brought back.")
                              .arg(e->created.toString(QStringLiteral("d MMM yyyy HH:mm:ss")), m_ctx.accountName(e->originalPath)),
                          QStringLiteral("Delete backup"), true))
        return;
    QString err;
    if (m_ctx.backups().remove(e->id, &err)) {
        m_ctx.notify(ToastType::Success, QStringLiteral("Backup deleted"));
        m_ctx.backupsEdited();
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not delete backup"), err);
    }
}

void BackupsView::backupNow()
{
    const auto targets = m_ctx.targets();
    if (targets.isEmpty()) {
        m_ctx.notify(ToastType::Warning, QStringLiteral("No accounts found"));
        return;
    }
    QMenu menu(this);
    menu.addAction(QStringLiteral("All %1 accounts").arg(targets.size()), this, [this, targets] {
        int ok = 0;
        QStringList errors;
        for (const ConfigTarget &t : targets) {
            QString err;
            if (m_ctx.backups().createFromFile(t.filePath, QStringLiteral("Manual backup"), &err))
                ++ok;
            else
                errors << err;
        }
        m_ctx.backupsEdited();
        m_ctx.notify(errors.isEmpty() ? ToastType::Success : ToastType::Warning, QStringLiteral("%1 made").arg(ui::count(ok, QStringLiteral("backup"))), errors.join(QLatin1Char('\n')));
    });
    menu.addSeparator();
    for (const ConfigTarget &t : targets) {
        menu.addAction(m_ctx.accountName(t), this, [this, t] {
            QString err;
            if (m_ctx.backups().createFromFile(t.filePath, QStringLiteral("Manual backup"), &err)) {
                m_ctx.backupsEdited();
                m_ctx.notify(ToastType::Success, QStringLiteral("Backup created"), m_ctx.accountName(t));
            } else {
                m_ctx.notify(ToastType::Error, QStringLiteral("Backup failed"), err);
            }
        });
    }
    menu.exec(QCursor::pos());
}

} // namespace r6
