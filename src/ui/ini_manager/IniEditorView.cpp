#include "ui/ini_manager/IniEditorView.h"

#include "app/AppContext.h"
#include "core/ini/IniDiff.h"
#include "core/ini/IniValidator.h"
#include "core/ini/SiegeKeys.h"
#include "core/utilities/FileUtil.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QCheckBox>
#include <QDateTime>
#include <QSet>
#include <cmath>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

namespace r6 {

namespace {
QString editKey(const QString &section, const QString &key) { return section.toLower() + QLatin1Char('\n') + key.toLower(); }
constexpr int kColSetting = 0, kColValue = 1, kColSection = 2, kColCategory = 3, kColInfo = 4;
} // namespace

IniEditorView::IniEditorView(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *page = new QVBoxLayout;
    page->setContentsMargins(ui::kPageMargin, 22, ui::kPageMargin, 16);
    page->setSpacing(16);
    root->addLayout(page, 1);

    auto *bl = new QHBoxLayout;
    bl->setSpacing(12);
    m_file = new QComboBox;
    m_file->setMinimumWidth(220);
    m_file->setAccessibleName(QStringLiteral("File to edit"));
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search settings"));
    m_search->setClearButtonEnabled(true);
    m_category = new QComboBox;
    m_category->addItem(QStringLiteral("Every kind"));
    for (Category c : allCategories())
        m_category->addItem(categoryName(c));
    m_verifiedOnly = new QCheckBox(QStringLiteral("Only explained settings"));
    m_verifiedOnly->setToolTip(QString());
    bl->addWidget(m_file);
    bl->addWidget(m_search, 1);
    bl->addWidget(m_category);
    bl->addWidget(m_verifiedOnly);
    page->addLayout(bl);

    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(32);
    m_table = new QTableWidget(0, 5);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Setting"), QStringLiteral("Value"), QStringLiteral("Group in the file"), QStringLiteral("Kind"),
                                        QStringLiteral("Explained")});
    ui::styleTable(m_table);
    m_table->verticalHeader()->setDefaultSectionSize(54);
    m_table->setItemDelegateForColumn(kColSetting, new ui::TwoLineDelegate(m_table));
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    m_table->horizontalHeader()->setSectionResizeMode(kColSetting, QHeaderView::Stretch);
    m_table->setSortingEnabled(false);
    split->addWidget(m_table);

    auto *detail = ui::card();
    detail->setMinimumWidth(260);
    detail->setMaximumWidth(380);
    auto *dl = new QVBoxLayout(detail);
    dl->setContentsMargins(24, 18, 24, 18);
    dl->setSpacing(8);
    m_detailTitle = ui::label(QStringLiteral("Pick a setting"), QStringLiteral("h3"));
    m_detailTitle->setWordWrap(true);
    m_detailBody = ui::label(QStringLiteral("Double-click a value to change it."),
                             QStringLiteral("muted"));
    m_detailBody->setWordWrap(true);
    m_detailBody->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dl->addWidget(m_detailTitle);
    dl->addWidget(m_detailBody);
    dl->addStretch();
    split->addWidget(detail);
    split->setStretchFactor(0, 4);
    split->setStretchFactor(1, 1);
    page->addWidget(split, 1);

    m_status = ui::label(QString());
    m_importVals = ui::button(QStringLiteral("Take values from a file"), QStringLiteral("link"));
    m_export = ui::button(QStringLiteral("Save a copy"), QStringLiteral("link"));
    m_reset = ui::button(QStringLiteral("Back to defaults"), QStringLiteral("link"));
    m_revert = ui::button(QStringLiteral("Undo edits"));
    m_save = ui::button(QStringLiteral("Save"), QStringLiteral("primary"));
    root->addWidget(ui::actionBar(m_status, {m_importVals, m_export, m_reset, m_revert, m_save}));

    connect(m_file, &QComboBox::activated, this, [this](int index) {
        const QString data = m_file->itemData(index).toString();
        if (data == QLatin1String("__browse__")) {
            const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Open a file"), QString(), QStringLiteral("INI files (*.ini);;All files (*.*)"));
            if (!f.isEmpty())
                openFile(f);
            else
                refreshFiles();
            return;
        }
        if (fileutil::samePath(data, m_path))
            return;
        if (hasUnsavedChanges() && !dialogs::confirm(this, QStringLiteral("Discard unsaved edits?"),
                                                     QStringLiteral("You have %1 in %2.").arg(ui::count(m_edits.size(), QStringLiteral("unsaved edit")), m_ctx.accountName(m_path)),
                                                     QStringLiteral("Discard"), true)) {
            refreshFiles();
            return;
        }
        load(data);
    });
    connect(m_search, &QLineEdit::textChanged, this, &IniEditorView::applyFilter);
    connect(m_category, &QComboBox::currentIndexChanged, this, &IniEditorView::applyFilter);
    connect(m_verifiedOnly, &QCheckBox::toggled, this, &IniEditorView::applyFilter);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &IniEditorView::showDetails);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_populating || item->column() != kColValue)
            return;
        const QString section = m_table->item(item->row(), kColSection)->text();
        const QString key = m_table->item(item->row(), kColSetting)->data(Qt::UserRole).toString();
        setEdit(section, key, item->text().trimmed());
    });
    connect(m_save, &QPushButton::clicked, this, &IniEditorView::save);
    connect(m_revert, &QPushButton::clicked, this, &IniEditorView::revert);
    connect(m_export, &QPushButton::clicked, this, &IniEditorView::exportAs);
    connect(m_importVals, &QPushButton::clicked, this, &IniEditorView::importValues);
    connect(m_reset, &QPushButton::clicked, this, &IniEditorView::resetSupported);
    connect(&m_ctx, &AppContext::discoveryChanged, this, [this] {
        refreshFiles();
        if (m_path.isEmpty())
            if (const auto p = m_ctx.primaryTarget())
                load(p->filePath);
    });
    // After an apply/restore the file on disk may have changed: reload if we have no pending edits.
    connect(&m_ctx, &AppContext::backupsChanged, this, [this] {
        if (m_path.isEmpty())
            return;
        QByteArray bytes;
        if (!fileutil::readAll(m_path, &bytes, nullptr) || fileutil::sha256Hex(bytes) == m_loadedHash)
            return;
        if (!hasUnsavedChanges())
            load(m_path);
        else
            m_ctx.notify(ToastType::Warning, QStringLiteral("File changed on disk"), QStringLiteral("Your unsaved edits were kept."));
    });
    refreshFiles();
    if (const auto p = m_ctx.primaryTarget())
        load(p->filePath);
    updateButtons();
}

bool IniEditorView::isSiegeTarget() const
{
    return !m_path.isEmpty() && QFileInfo(m_path).fileName().compare(QStringLiteral("GameSettings.ini"), Qt::CaseInsensitive) == 0;
}

void IniEditorView::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    // Both are also in the panel on the right and in the filters, so they make room for the setting's name.
    m_table->setColumnHidden(kColSection, width() < 1040);
    m_table->setColumnHidden(kColInfo, width() < 900);
}

void IniEditorView::refreshFiles()
{
    const QSignalBlocker b(m_file);
    m_file->clear();
    bool currentListed = false;
    for (const ConfigTarget &t : m_ctx.targets()) {
        if (t.cloudOnly)
            continue; // online-only OneDrive placeholder: nothing to read until downloaded
        m_file->addItem(icons::icon(QStringLiteral("ini"), m_ctx.theme().color(ColorRole::TextSecondary), 16), m_ctx.accountName(t), t.filePath);
        m_file->setItemData(m_file->count() - 1, QDir::toNativeSeparators(t.filePath), Qt::ToolTipRole);
        currentListed |= fileutil::samePath(t.filePath, m_path);
    }
    if (!m_path.isEmpty() && !currentListed) {
        m_file->addItem(icons::icon(QStringLiteral("folder"), m_ctx.theme().color(ColorRole::TextSecondary), 16), QFileInfo(m_path).fileName(), m_path);
        m_file->setItemData(m_file->count() - 1, QDir::toNativeSeparators(m_path), Qt::ToolTipRole);
    }
    m_file->insertSeparator(m_file->count());
    m_file->addItem(icons::icon(QStringLiteral("folder"), m_ctx.theme().color(ColorRole::TextSecondary), 16), QStringLiteral("Open another file..."),
                    QStringLiteral("__browse__"));
    for (int i = 0; i < m_file->count(); ++i)
        if (fileutil::samePath(m_file->itemData(i).toString(), m_path))
            m_file->setCurrentIndex(i);
}

void IniEditorView::openFile(const QString &path)
{
    if (hasUnsavedChanges() && !fileutil::samePath(path, m_path)
        && !dialogs::confirm(this, QStringLiteral("Discard unsaved edits?"), QStringLiteral("You have %1.").arg(ui::count(m_edits.size(), QStringLiteral("unsaved edit"))),
                             QStringLiteral("Discard"), true))
        return;
    load(path);
}

void IniEditorView::load(const QString &path)
{
    QByteArray bytes;
    QString err;
    if (!fileutil::readAll(path, &bytes, &err)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not open file"), err);
        return;
    }
    m_path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    m_loadedHash = fileutil::sha256Hex(bytes);
    m_doc = IniDocument::fromBytes(bytes);
    m_edits.clear();
    m_errors.clear();
    refreshFiles();
    populate();
}

QString IniEditorView::currentValue(const QString &section, const QString &key) const
{
    const QString k = editKey(section, key);
    if (m_edits.contains(k))
        return m_edits.value(k);
    return m_doc.value(section, key).value_or(QString());
}

void IniEditorView::populate()
{
    m_populating = true;
    m_table->setRowCount(0);
    auto *tm = ThemeManager::instance();
    QSet<QString> seen;
    for (const auto &e : m_doc.entries()) {
        const QString k = editKey(e.section, e.key);
        if (seen.contains(k) || isOldScopeKey(e.key))
            continue;
        seen.insert(k);
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        const KeySpec *spec = findVerifiedKey(e.key);
        auto *name = new QTableWidgetItem(readableKey(e.key));
        name->setData(ui::TwoLineDelegate::SecondLineRole, readableKey(e.key) == e.key ? QString() : e.key);
        name->setData(Qt::UserRole, e.key);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        if (spec)
            name->setToolTip(spec->description);
        m_table->setItem(r, kColSetting, name);
        auto *val = new QTableWidgetItem(currentValue(e.section, e.key));
        val->setToolTip(QStringLiteral("Double-click to edit"));
        m_table->setItem(r, kColValue, val);
        auto *sec = new QTableWidgetItem(e.section);
        sec->setForeground(tm->color(ColorRole::TextSecondary));
        sec->setFlags(sec->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(r, kColSection, sec);
        auto *cat = new QTableWidgetItem(categoryName(categorize(e.section, e.key)));
        cat->setForeground(tm->color(ColorRole::TextSecondary));
        cat->setFlags(cat->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(r, kColCategory, cat);
        const QString gameDoc = spec ? QString() : m_doc.commentDocFor(e.key);
        auto *info = new QTableWidgetItem(spec || !gameDoc.isEmpty() ? QStringLiteral("Yes") : QStringLiteral("No"));
        info->setFlags(info->flags() & ~Qt::ItemIsEditable);
        info->setForeground(tm->color(ColorRole::TextSecondary));
        info->setToolTip(spec ? spec->source
                              : (!gameDoc.isEmpty() ? gameDoc
                                                    : QStringLiteral("Nobody has explained this setting.")));
        if (!gameDoc.isEmpty())
            name->setToolTip(gameDoc);
        m_table->setItem(r, kColInfo, info);
        const QString kk = editKey(e.section, e.key);
        if (m_edits.contains(kk)) {
            QFont f = val->font();
            f.setBold(true);
            val->setFont(f);
            val->setForeground(m_errors.contains(kk) ? tm->color(ColorRole::Error) : tm->color(ColorRole::PrimaryAccent));
            if (m_errors.contains(kk))
                val->setToolTip(m_errors.value(kk));
        }
    }
    m_populating = false;
    applyFilter();
    updateButtons();
}

void IniEditorView::applyFilter()
{
    const QString q = m_search->text().trimmed();
    const int catIndex = m_category->currentIndex();
    int shown = 0;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString key = m_table->item(r, kColSetting)->text();
        const QString val = m_table->item(r, kColValue)->text();
        const QString sec = m_table->item(r, kColSection)->text();
        bool visible = q.isEmpty() || key.contains(q, Qt::CaseInsensitive) || m_table->item(r, kColSetting)->data(Qt::UserRole).toString().contains(q, Qt::CaseInsensitive) || val.contains(q, Qt::CaseInsensitive) || sec.contains(q, Qt::CaseInsensitive);
        if (catIndex > 0)
            visible &= m_table->item(r, kColCategory)->text() == categoryName(allCategories()[catIndex - 1]);
        if (m_verifiedOnly->isChecked())
            visible &= m_table->item(r, kColInfo)->text() == QLatin1String("Yes");
        m_table->setRowHidden(r, !visible);
        shown += visible;
    }
    if (m_path.isEmpty())
        m_status->setText(QStringLiteral("Choose an account or a file above."));
    else
        m_status->setText(m_edits.isEmpty() ? (shown == m_table->rowCount() ? ui::count(shown, QStringLiteral("setting"))
                                                                             : QStringLiteral("%1 of %2 settings").arg(shown).arg(m_table->rowCount()))
                                              : ui::count(m_edits.size(), QStringLiteral("unsaved edit")));
}

void IniEditorView::showDetails()
{
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return;
    const int r = rows.first().row();
    const QString key = m_table->item(r, kColSetting)->data(Qt::UserRole).toString();
    const QString section = m_table->item(r, kColSection)->text();
    const KeySpec *spec = findVerifiedKey(key);
    m_detailTitle->setText(readableKey(key));
    QStringList lines;
    lines << QStringLiteral("%1, in [%2]").arg(key, section);
    const QString original = m_doc.value(section, key).value_or(QString());
    lines << QStringLiteral("Value in file: %1").arg(original);
    if (m_edits.contains(editKey(section, key)))
        lines << QStringLiteral("Your edit: %1, not saved yet").arg(m_edits.value(editKey(section, key)));
    if (spec) {
        lines << QString() << spec->description;
        if (!spec->defaultValue.isEmpty())
            lines << QStringLiteral("Default: %1").arg(spec->defaultValue);
        if (spec->maxValue > 0)
            lines << QStringLiteral("From %1 to %2").arg(spec->minValue).arg(spec->maxValue);
        lines << QStringLiteral("Source: %1").arg(spec->source);
    } else if (const QString gameDoc = m_doc.commentDocFor(key); !gameDoc.isEmpty()) {
        lines << QString() << QStringLiteral("The game's file says:") << gameDoc;
    } else {
        lines << QString() << QStringLiteral("Nobody has explained this setting.");
    }
    if (m_errors.contains(editKey(section, key)))
        lines << QString() << QStringLiteral("Problem: %1").arg(m_errors.value(editKey(section, key)));
    m_detailBody->setText(lines.join(QLatin1Char('\n')));
}

void IniEditorView::setEdit(const QString &section, const QString &key, const QString &value)
{
    const QString k = editKey(section, key);
    const QString original = m_doc.value(section, key).value_or(QString());
    if (value == original)
        m_edits.remove(k);
    else
        m_edits.insert(k, value);
    bool isError = false;
    const QString msg = IniValidator::checkValue(key, value, &isError);
    if (isError)
        m_errors.insert(k, msg);
    else
        m_errors.remove(k);
    if (!msg.isEmpty() && !isError)
        m_ctx.notify(ToastType::Warning, QStringLiteral("Check this value"), msg);
    // Repaint the row without rebuilding the table.
    m_populating = true;
    auto *tm = ThemeManager::instance();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (m_table->item(r, kColSection)->text().compare(section, Qt::CaseInsensitive) != 0
            || m_table->item(r, kColSetting)->data(Qt::UserRole).toString().compare(key, Qt::CaseInsensitive) != 0)
            continue;
        auto *val = m_table->item(r, kColValue);
        val->setText(currentValue(section, key));
        QFont f = val->font();
        f.setBold(m_edits.contains(k));
        val->setFont(f);
        val->setForeground(m_errors.contains(k) ? tm->color(ColorRole::Error) : (m_edits.contains(k) ? tm->color(ColorRole::PrimaryAccent) : tm->color(ColorRole::Text)));
        val->setToolTip(m_errors.value(k, QStringLiteral("Double-click to edit")));
    }
    m_populating = false;
    applyFilter();
    showDetails();
    updateButtons();
}

void IniEditorView::updateButtons()
{
    const bool loaded = !m_path.isEmpty();
    m_save->setEnabled(loaded && !m_edits.isEmpty() && m_errors.isEmpty() && isSiegeTarget());
    m_save->setToolTip(!isSiegeTarget() && loaded ? QStringLiteral("Not a GameSettings.ini. Save a copy instead.")
                       : !m_errors.isEmpty()      ? QStringLiteral("Fix the highlighted values first.")
                                                  : QString());
    m_revert->setEnabled(!m_edits.isEmpty());
    m_export->setEnabled(loaded);
    m_reset->setEnabled(loaded);
    m_importVals->setEnabled(loaded);
}

void IniEditorView::save()
{
    if (m_edits.isEmpty() || !m_errors.isEmpty() || !isSiegeTarget())
        return;
    QList<IniValue> values;
    for (const auto &e : m_doc.entries()) {
        const QString k = editKey(e.section, e.key);
        if (m_edits.contains(k)) {
            bool dup = false;
            for (const IniValue &v : values)
                dup |= editKey(v.section, v.key) == k;
            if (!dup)
                values.append({e.section, e.key, m_edits.value(k)});
        }
    }
    applyflow::runNow(m_ctx, this, values, QStringLiteral("Your edits to %1").arg(m_ctx.accountName(m_path)), m_path);
}

void IniEditorView::revert()
{
    if (m_edits.isEmpty())
        return;
    if (!dialogs::confirm(this, QStringLiteral("Undo your edits?"), QStringLiteral("%1 will be thrown away.").arg(ui::count(m_edits.size(), QStringLiteral("unsaved edit"))), QStringLiteral("Undo edits"), true))
        return;
    m_edits.clear();
    m_errors.clear();
    populate();
}

void IniEditorView::exportAs()
{
    IniDocument copy = m_doc;
    for (const auto &e : m_doc.entries()) {
        const QString k = editKey(e.section, e.key);
        if (m_edits.contains(k))
            copy.setValue(e.section, e.key, m_edits.value(k));
    }
    const QString suggested = m_ctx.exportDir() + QStringLiteral("/%1_%2.ini")
                                                      .arg(fileutil::sanitizeFileName(QFileInfo(QFileInfo(m_path).absolutePath()).fileName()),
                                                           QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd")));
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save a copy"), suggested, QStringLiteral("INI files (*.ini)"));
    if (file.isEmpty())
        return;
    if (QFileInfo(file).fileName().compare(QStringLiteral("GameSettings.ini"), Qt::CaseInsensitive) == 0 && QFileInfo::exists(file)) {
        dialogs::message(this, QStringLiteral("Use Save instead"),
                         QStringLiteral("Choose another name, or open that file here and press Save."),
                         QStringLiteral("warning"));
        return;
    }
    QString err;
    if (fileutil::writeAtomic(file, copy.serialize(), &err)) {
        m_ctx.rememberExportDir(file);
        m_ctx.notify(ToastType::Success, QStringLiteral("Copy saved"), QDir::toNativeSeparators(file));
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not save the copy"), err);
    }
}

void IniEditorView::importValues()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Take values from a file"), QString(), QStringLiteral("INI files (*.ini);;All files (*.*)"));
    if (file.isEmpty())
        return;
    QString err;
    const auto src = IniDocument::load(file, &err);
    if (!src) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not read file"), err);
        return;
    }
    int changed = 0, added = 0;
    for (const IniValue &v : IniDiff::valuesOf(*src)) {
        if (!m_doc.value(v.section, v.key)) {
            // New key: add it to the working document so it shows up and can be saved.
            m_doc.setValue(v.section, v.key, QString());
            ++added;
        }
        if (currentValue(v.section, v.key) != v.value) {
            const QString k = editKey(v.section, v.key);
            m_edits.insert(k, v.value);
            bool isError = false;
            const QString msg = IniValidator::checkValue(v.key, v.value, &isError);
            if (isError)
                m_errors.insert(k, msg);
            ++changed;
        }
    }
    populate();
    m_ctx.notify(ToastType::Info, QStringLiteral("%1 changed").arg(ui::count(changed, QStringLiteral("value"))),
                 (added > 0 ? QStringLiteral("%1 added. ").arg(ui::count(added, QStringLiteral("new setting"))) : QString()) + QStringLiteral("Press Save to write them."));
}

void IniEditorView::resetSupported()
{
    QStringList lines;
    QList<QPair<QString, QString>> toReset; // section, key
    for (const auto &e : m_doc.entries()) {
        const KeySpec *spec = findVerifiedKey(e.key);
        if (!spec || spec->defaultValue.isEmpty())
            continue;
        const QString cur = currentValue(e.section, e.key);
        bool okA = false, okB = false;
        const double a = cur.toDouble(&okA), b = spec->defaultValue.toDouble(&okB);
        if ((okA && okB && std::abs(a - b) < 1e-9) || cur == spec->defaultValue)
            continue;
        toReset.append({e.section, e.key});
        lines << QStringLiteral("%1: from %2 to %3").arg(readableKey(e.key), readableValue(e.key, cur), readableValue(e.key, spec->defaultValue));
    }
    if (toReset.isEmpty()) {
        m_ctx.notify(ToastType::Info, QStringLiteral("Nothing to reset"), QString());
        return;
    }
    if (!dialogs::confirm(this, QStringLiteral("Set %1 back to the default?").arg(ui::count(toReset.size(), QStringLiteral("setting"))),
                          QString(),
                          QStringLiteral("Set them back"), false, lines.join(QLatin1Char('\n'))))
        return;
    for (const auto &[section, key] : toReset) {
        const KeySpec *spec = findVerifiedKey(key);
        const QString k = editKey(section, key);
        if (spec->defaultValue == m_doc.value(section, key).value_or(QString()))
            m_edits.remove(k);
        else
            m_edits.insert(k, spec->defaultValue);
        m_errors.remove(k);
    }
    populate();
}

} // namespace r6
