#include "ui/ini_manager/IniCompareView.h"

#include "app/AppContext.h"
#include "core/ini/IniDiff.h"
#include "core/ini/SiegeKeys.h"
#include "core/utilities/FileUtil.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace r6 {

IniCompareView::IniCompareView(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(ui::kPageMargin, 22, ui::kPageMargin, 16);
    root->setSpacing(16);

    auto *bl = new QHBoxLayout;
    bl->setSpacing(10);
    m_a = new QComboBox;
    m_b = new QComboBox;
    m_a->setMinimumWidth(240);
    m_b->setMinimumWidth(240);
    auto *swap = ui::iconButton(QStringLiteral("swap"), QStringLiteral("Swap the two"));
    bl->addWidget(ui::label(QStringLiteral("Compare"), QStringLiteral("muted")));
    bl->addWidget(m_a, 1);
    bl->addWidget(swap);
    bl->addWidget(ui::label(QStringLiteral("with"), QStringLiteral("muted")));
    bl->addWidget(m_b, 1);
    root->addLayout(bl);

    auto *filters = new QHBoxLayout;
    filters->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search settings"));
    m_search->setClearButtonEnabled(true);
    m_category = new QComboBox;
    m_category->addItem(QStringLiteral("Every kind"));
    for (Category c : allCategories())
        m_category->addItem(categoryName(c));
    m_onlyDiff = new QCheckBox(QStringLiteral("Only what is different"));
    m_onlyDiff->setChecked(true);
    m_summary = ui::label(QString(), QStringLiteral("muted"));
    filters->addWidget(m_search, 1);
    filters->addWidget(m_category);
    filters->addWidget(m_onlyDiff);
    filters->addWidget(m_summary);
    root->addLayout(filters);

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Setting"), QStringLiteral("First"), QStringLiteral("Second"), QStringLiteral("Group in the file")});
    ui::styleTable(m_table);
    m_table->verticalHeader()->setDefaultSectionSize(54);
    m_table->setItemDelegateForColumn(0, new ui::TwoLineDelegate(m_table));
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    connect(swap, &QPushButton::clicked, this, [this] {
        const QString a = m_a->currentData().toString();
        const QString b = m_b->currentData().toString();
        setSources(b, a);
    });
    connect(m_a, &QComboBox::activated, this, [this] { handleBrowse(m_a); });
    connect(m_b, &QComboBox::activated, this, [this] { handleBrowse(m_b); });
    connect(m_search, &QLineEdit::textChanged, this, &IniCompareView::compareNow);
    connect(m_category, &QComboBox::currentIndexChanged, this, &IniCompareView::compareNow);
    connect(m_onlyDiff, &QCheckBox::toggled, this, &IniCompareView::compareNow);
    connect(&m_ctx, &AppContext::discoveryChanged, this, &IniCompareView::refreshSources);
    connect(&m_ctx, &AppContext::backupsChanged, this, &IniCompareView::refreshSources);
    refreshSources();
}

QString IniCompareView::labelFor(const QString &source) const
{
    if (source.startsWith(QStringLiteral("backup:"))) {
        const auto e = m_ctx.backups().find(source.mid(7));
        return e ? QStringLiteral("Backup of %1, %2").arg(m_ctx.accountName(e->originalPath), e->created.toString(QStringLiteral("d MMM yyyy HH:mm"))) : source;
    }
    const QString path = source.mid(5);
    for (const ConfigTarget &t : m_ctx.targets())
        if (fileutil::samePath(t.filePath, path))
            return m_ctx.accountName(t);
    return QStringLiteral("%1 in %2").arg(QFileInfo(path).fileName(), QFileInfo(path).dir().dirName());
}

void IniCompareView::refreshSources()
{
    const QString a = m_a->currentData().toString();
    const QString b = m_b->currentData().toString();
    QStringList sources;
    for (const ConfigTarget &t : m_ctx.targets())
        sources << QStringLiteral("file:") + t.filePath;
    for (const QString &f : m_extraFiles)
        sources << QStringLiteral("file:") + f;
    const auto backups = m_ctx.backups().entries();
    for (int i = 0; i < std::min<qsizetype>(40, backups.size()); ++i)
        sources << QStringLiteral("backup:") + backups[i].id;
    for (QComboBox *c : {m_a, m_b}) {
        const QSignalBlocker blk(c);
        c->clear();
        for (const QString &s : sources) {
            c->addItem(labelFor(s), s);
            c->setItemData(c->count() - 1, s.startsWith(QStringLiteral("file:")) ? QDir::toNativeSeparators(s.mid(5)) : QString(), Qt::ToolTipRole);
        }
        c->insertSeparator(c->count());
        c->addItem(QStringLiteral("Choose a file..."), QStringLiteral("__browse__"));
    }
    setSources(a.isEmpty() ? (sources.value(0)) : a, b.isEmpty() ? sources.value(1, sources.value(0)) : b);
}

void IniCompareView::setSources(const QString &a, const QString &b)
{
    auto ensure = [this](const QString &s) {
        if (s.startsWith(QStringLiteral("file:")) && !s.mid(5).isEmpty()) {
            const QString path = s.mid(5);
            bool known = false;
            for (const ConfigTarget &t : m_ctx.targets())
                known |= fileutil::samePath(t.filePath, path);
            for (const QString &f : m_extraFiles)
                known |= fileutil::samePath(f, path);
            if (!known) {
                m_extraFiles << path;
                return true;
            }
        }
        return false;
    };
    if (ensure(a) | ensure(b)) {
        // Rebuild with the new file in the lists, then select.
        const QSignalBlocker ba(m_a), bb(m_b);
        for (QComboBox *c : {m_a, m_b}) {
            for (const QString &s : {a, b}) {
                if (!s.isEmpty() && c->findData(s) < 0)
                    c->insertItem(std::max(0, c->count() - 2), labelFor(s), s);
            }
        }
    }
    {
        const QSignalBlocker ba(m_a), bb(m_b);
        const int ia = m_a->findData(a);
        const int ib = m_b->findData(b);
        if (ia >= 0)
            m_a->setCurrentIndex(ia);
        if (ib >= 0)
            m_b->setCurrentIndex(ib);
    }
    compareNow();
}

void IniCompareView::handleBrowse(QComboBox *combo)
{
    if (combo->currentData().toString() != QLatin1String("__browse__")) {
        compareNow();
        return;
    }
    const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Choose an INI file"), QString(), QStringLiteral("INI files (*.ini);;All files (*.*)"));
    if (f.isEmpty()) {
        combo->setCurrentIndex(0);
        compareNow();
        return;
    }
    const QString src = QStringLiteral("file:") + QDir::cleanPath(f);
    if (combo == m_a)
        setSources(src, m_b->currentData().toString());
    else
        setSources(m_a->currentData().toString(), src);
}

std::optional<IniDocument> IniCompareView::loadSource(const QString &source, QString *error) const
{
    if (source.startsWith(QStringLiteral("backup:"))) {
        QString err;
        const QByteArray bytes = m_ctx.backups().readBackup(source.mid(7), &err);
        if (!err.isEmpty()) {
            if (error) *error = err;
            return std::nullopt;
        }
        return IniDocument::fromBytes(bytes);
    }
    if (source.startsWith(QStringLiteral("file:")))
        return IniDocument::load(source.mid(5), error);
    if (error) *error = QStringLiteral("Nothing selected");
    return std::nullopt;
}

void IniCompareView::compareNow()
{
    m_table->setRowCount(0);
    QString errA, errB;
    const auto a = loadSource(m_a->currentData().toString(), &errA);
    const auto b = loadSource(m_b->currentData().toString(), &errB);
    if (!a || !b) {
        m_summary->setText(m_ctx.targets().isEmpty() && m_extraFiles.isEmpty() ? QStringLiteral("Choose two files to compare.")
                                                                                : QStringLiteral("Can't read it: %1").arg(!a ? errA : errB));
        return;
    }
    const auto diff = IniDiff::compare(*a, *b, true);
    const QString q = m_search->text().trimmed();
    const int catIndex = m_category->currentIndex();
    auto *tm = ThemeManager::instance();
    int changed = 0, onlyA = 0, onlyB = 0;
    for (const DiffEntry &d : diff) {
        if (isOldScopeKey(d.key)) // Siege has no such scope any more
            continue;
        changed += d.kind == DiffEntry::Kind::Changed;
        onlyA += d.kind == DiffEntry::Kind::OnlyA;
        onlyB += d.kind == DiffEntry::Kind::OnlyB;
        if (m_onlyDiff->isChecked() && d.kind == DiffEntry::Kind::Same)
            continue;
        if (catIndex > 0 && d.category != allCategories()[catIndex - 1])
            continue;
        if (!q.isEmpty() && !d.key.contains(q, Qt::CaseInsensitive) && !readableKey(d.key).contains(q, Qt::CaseInsensitive) && !d.section.contains(q, Qt::CaseInsensitive))
            continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        auto *name = new QTableWidgetItem(readableKey(d.key));
        name->setData(ui::TwoLineDelegate::SecondLineRole, readableKey(d.key) == d.key ? QString() : d.key);
        name->setToolTip(QStringLiteral("[%1] %2").arg(d.section, d.key));
        m_table->setItem(r, 0, name);
        const std::optional<QString> values[2] = {d.a, d.b};
        for (int i = 0; i < 2; ++i) {
            auto *cell = new QTableWidgetItem(values[i] ? readableValue(d.key, *values[i]) : QStringLiteral("Not there"));
            cell->setToolTip(values[i].value_or(QString()));
            if (!values[i])
                cell->setForeground(tm->color(ColorRole::TextSecondary));
            else if (i == 1 && d.kind != DiffEntry::Kind::Same)
                cell->setForeground(tm->color(ColorRole::PrimaryAccent));
            m_table->setItem(r, 1 + i, cell);
        }
        auto *group = new QTableWidgetItem(d.section);
        group->setForeground(tm->color(ColorRole::TextSecondary));
        m_table->setItem(r, 3, group);
    }
    QStringList parts;
    if (changed > 0)
        parts << QStringLiteral("%1 different").arg(changed);
    if (onlyA > 0)
        parts << QStringLiteral("%1 only in the first").arg(onlyA);
    if (onlyB > 0)
        parts << QStringLiteral("%1 only in the second").arg(onlyB);
    m_summary->setText(parts.isEmpty() ? QStringLiteral("Both have the same settings") : parts.join(QStringLiteral(", ")));
}

} // namespace r6
