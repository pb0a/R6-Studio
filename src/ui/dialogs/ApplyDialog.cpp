#include "ui/dialogs/ApplyDialog.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/file_manager/GameDetector.h"
#include "core/ini/IniDocument.h"
#include "core/ini/ScreenSettings.h"
#include "core/sensitivity/SensitivityProfile.h"
#include "core/utilities/FileUtil.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Figures.h"
#include "ui/widgets/Widgets.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <algorithm>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace r6 {

ApplyDialog::ApplyDialog(AppContext &ctx, const QList<IniValue> &values, const QString &sourceLabel, const QString &title,
                         const QStringList &onlyTargets, bool handPicked, QWidget *parent)
    : R6Dialog(parent, title, title.contains(sourceLabel) ? QString() : sourceLabel, QStringLiteral("bolt")),
      m_ctx(ctx), m_given(values), m_values(values), m_onlyTargets(onlyTargets)
{
    resize(1080, 700);
    m_opts.protectedDirs = ctx.protectedDirs();

    m_siege = ui::notice(QString(), QStringLiteral("warning"));
    m_siege->hide();
    body()->addWidget(m_siege);

    // Category filter chips (only categories present in the values).
    QSet<Category> present;
    for (const IniValue &v : values)
        present.insert(categorize(v.section, v.key));
    auto *chipRow = new QHBoxLayout;
    chipRow->setSpacing(6);
    chipRow->addWidget(ui::label(QStringLiteral("Include"), QStringLiteral("muted")));
    for (Category c : allCategories()) {
        if (!present.contains(c))
            continue;
        auto *chip = new QPushButton(categoryName(c));
        chip->setProperty("chip", true);
        chip->setCheckable(true);
        // PC-specific values (file version, GPU identity, hardware info) are excluded unless asked for.
        chip->setChecked(handPicked || c != Category::System);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setToolTip(c == Category::System
                             ? QStringLiteral("Belongs to one PC. Best left out.")
                             : QString());
        connect(chip, &QPushButton::toggled, this, &ApplyDialog::replan);
        m_chips.insert(c, chip);
        chipRow->addWidget(chip);
    }
    chipRow->addStretch();
    body()->addLayout(chipRow);

    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);

    // Targets.
    auto *left = new QWidget;
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 8, 0);
    ll->setSpacing(8);
    ll->addWidget(ui::label(QStringLiteral("Accounts"), QStringLiteral("h3")));
    m_targets = new QTreeWidget;
    m_targets->setHeaderLabels({QStringLiteral("Account"), QStringLiteral("Changes")});
    m_targets->setRootIsDecorated(false);
    m_targets->setUniformRowHeights(true);
    m_targets->header()->setStretchLastSection(false);
    m_targets->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_targets->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    QList<ConfigTarget> list = ctx.targets();
    for (const ConfigTarget &t : list) {
        if (!onlyTargets.isEmpty()) {
            bool allowed = false;
            for (const QString &o : onlyTargets)
                allowed |= fileutil::samePath(o, t.filePath);
            if (!allowed)
                continue;
        }
        auto *item = new QTreeWidgetItem(m_targets);
        item->setText(0, ctx.accountName(t) + (t.cloudOnly ? QStringLiteral("  (in the cloud only)") : QString()));
        item->setToolTip(0, QDir::toNativeSeparators(t.filePath)
                                + (t.cloudOnly ? QStringLiteral("\nOnly on OneDrive. Open its folder once to download it.") : QString()));
        item->setData(0, Qt::UserRole, t.filePath);
        if (t.cloudOnly) {
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            item->setCheckState(0, Qt::Unchecked);
            continue;
        }
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, (onlyTargets.isEmpty() ? ctx.isSelected(t.filePath) : true) ? Qt::Checked : Qt::Unchecked);
    }
    // Files explicitly requested but not detected (e.g. opened in the editor) are still allowed.
    for (const QString &o : onlyTargets) {
        bool found = false;
        for (int i = 0; i < m_targets->topLevelItemCount(); ++i)
            found |= fileutil::samePath(m_targets->topLevelItem(i)->data(0, Qt::UserRole).toString(), o);
        if (!found) {
            auto *item = new QTreeWidgetItem(m_targets);
            item->setText(0, ctx.accountName(o));
            item->setToolTip(0, QDir::toNativeSeparators(o));
            item->setData(0, Qt::UserRole, o);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, Qt::Checked);
        }
    }
    connect(m_targets, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int col) {
        if (m_updating || col != 0)
            return;
        if (m_onlyTargets.isEmpty())
            m_ctx.setSelected(item->data(0, Qt::UserRole).toString(), item->checkState(0) == Qt::Checked);
        replan();
    });
    connect(m_targets, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *cur) {
        if (cur)
            showChangesFor(m_targets->indexOfTopLevelItem(cur));
    });
    ll->addWidget(m_targets, 1);
    m_allowRo = new QCheckBox(QStringLiteral("Also change files that are read-only"));
    m_allowRo->setToolTip(QStringLiteral("They are read-only again afterwards."));
    m_allowRo->hide(); // only when there are any
    connect(m_allowRo, &QCheckBox::toggled, this, &ApplyDialog::replan);
    ll->addWidget(m_allowRo);
    m_onlyExisting = new QCheckBox(QStringLiteral("Only change settings the file already has"));
    m_onlyExisting->setChecked(true);
    m_onlyExisting->hide(); // only when a file misses one
    connect(m_onlyExisting, &QCheckBox::toggled, this, &ApplyDialog::replan);
    ll->addWidget(m_onlyExisting);
    m_fullscreen = new QCheckBox(QStringLiteral("Also switch Siege to fullscreen"));
    m_fullscreen->setChecked(true);
    m_fullscreen->setToolTip(QStringLiteral("Siege ignores the resolution in a borderless window."));
    m_fullscreen->hide();
    connect(m_fullscreen, &QCheckBox::toggled, this, &ApplyDialog::replan);
    ll->addWidget(m_fullscreen);
    split->addWidget(left);

    // Changes.
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(8, 0, 0, 0);
    rl->setSpacing(8);
    m_changesTitle = ui::label(QStringLiteral("Changes"), QStringLiteral("h3"));
    rl->addWidget(m_changesTitle);
    m_changes = new QTableWidget(0, 5);
    m_changes->setHorizontalHeaderLabels({QString(), QStringLiteral("Setting"), QStringLiteral("Now"), QStringLiteral("New"),
                                          QString()});
    m_changes->verticalHeader()->hide();
    m_changes->setSelectionMode(QAbstractItemView::NoSelection);
    m_changes->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_changes->setShowGrid(false);
    m_changes->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_changes->setTextElideMode(Qt::ElideRight);
    m_changes->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_changes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    connect(m_changes, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_updating || item->column() != 0)
            return;
        const QString id = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Checked)
            m_opts.excludedChangeIds.remove(id);
        else
            m_opts.excludedChangeIds.insert(id);
        replan();
    });
    rl->addWidget(m_changes, 1);
    m_turn = new ui::TurnTable;
    auto *turnBox = ui::card();
    auto *tl = new QVBoxLayout(turnBox);
    tl->setContentsMargins(16, 12, 16, 12);
    tl->setSpacing(8);
    tl->addWidget(ui::label(QStringLiteral("cm for one full turn"), QStringLiteral("strong")));
    tl->addWidget(m_turn);
    turnBox->setVisible(std::any_of(values.begin(), values.end(), [](const IniValue &v) {
        return categorize(v.section, v.key) == Category::Mouse || v.key.compare(keys::Fov, Qt::CaseInsensitive) == 0;
    }));
    rl->addWidget(turnBox);
    split->addWidget(right);
    split->setSizes({330, 710});
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    body()->addWidget(split, 1);

    m_problems = ui::notice(QString(), QStringLiteral("error"));
    m_problems->hide();
    body()->addWidget(m_problems);

    // Footer.
    m_summary = ui::label(QString(), QStringLiteral("muted"));
    m_summary->setWordWrap(true);
    footer()->insertWidget(0, m_summary, 1);
    addCancel();
    m_apply = addButton(QStringLiteral("Apply"), QStringLiteral("primary"));
    m_apply->setDefault(true);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        checkSiege();
        accept();
    });

    checkSiege();
    auto *watch = new QTimer(this);
    connect(watch, &QTimer::timeout, this, &ApplyDialog::checkSiege);
    watch->start(2000);

    replan();
    if (m_targets->topLevelItemCount() > 0)
        m_targets->setCurrentItem(m_targets->topLevelItem(0));
}

QStringList ApplyDialog::checkedTargets() const
{
    QStringList out;
    for (int i = 0; i < m_targets->topLevelItemCount(); ++i)
        if (m_targets->topLevelItem(i)->checkState(0) == Qt::Checked)
            out << m_targets->topLevelItem(i)->data(0, Qt::UserRole).toString();
    return out;
}

void ApplyDialog::checkSiege()
{
    m_wait = !GameDetector::runningGameProcesses().isEmpty();
    ui::setNotice(m_siege, m_wait ? QStringLiteral("Siege is open. This is applied as soon as you close it.") : QString(),
                  QStringLiteral("warning"));
    m_apply->setText(m_wait ? QStringLiteral("Apply when Siege closes") : QStringLiteral("Apply"));
}

/// Whether an account would get a new resolution while Siege stays in a borderless window, where it does nothing.
bool ApplyDialog::resolutionIgnored() const
{
    const QSize native = win::desktopResolution();
    for (const ApplyTargetPlan &t : m_plan.targets) {
        const bool changes = std::any_of(t.changes.begin(), t.changes.end(), [](const ChangeEntry &c) {
            return c.kind == ChangeEntry::Kind::Modified && c.key.startsWith(QStringLiteral("Resolution"), Qt::CaseInsensitive);
        });
        if (!t.ok || !changes)
            continue;
        const ScreenSettings after = ScreenSettings::fromIni(IniDocument::fromBytes(t.updated));
        if (after.windowMode == ScreenSettings::Borderless && !after.resolution.isEmpty() && after.resolution != native)
            return true;
    }
    return false;
}

void ApplyDialog::replan()
{
    m_values = m_given;
    m_opts.allowReadOnly = m_allowRo->isChecked();
    m_opts.onlyExistingKeys = m_onlyExisting->isChecked();
    m_opts.categories.clear();
    bool allChips = true;
    for (auto it = m_chips.cbegin(); it != m_chips.cend(); ++it) {
        if (it.value()->isChecked())
            m_opts.categories.insert(it.key());
        else
            allChips = false;
    }
    if (allChips)
        m_opts.categories.clear(); // empty set = every category

    const QStringList targets = checkedTargets();
    if (!allChips && m_opts.categories.isEmpty()) {
        m_plan = ApplyPlan();
        m_plan.errors << QStringLiteral("Pick at least one group.");
    } else {
        m_plan = ApplyEngine::plan(m_values, targets, m_opts);
        const bool ignored = resolutionIgnored();
        m_fullscreen->setVisible(ignored);
        if (ignored && m_fullscreen->isChecked()) {
            erase_if(m_values, [](const IniValue &v) { return v.key.compare(keys::WindowMode, Qt::CaseInsensitive) == 0; });
            m_values.append({keys::DisplaySettings, keys::WindowMode, QString::number(ScreenSettings::Fullscreen)});
            m_plan = ApplyEngine::plan(m_values, targets, m_opts);
        }
    }

    const auto any = [this](auto test) { return std::any_of(m_plan.targets.begin(), m_plan.targets.end(), test); };
    m_allowRo->setVisible(m_allowRo->isChecked() || any([](const ApplyTargetPlan &t) { return t.readOnly; }));
    m_onlyExisting->setVisible(!m_onlyExisting->isChecked() || any([](const ApplyTargetPlan &t) {
        return std::any_of(t.changes.begin(), t.changes.end(), [](const ChangeEntry &c) { return c.skipped; });
    }));

    // Update target rows.
    m_updating = true;
    int planIndex = 0;
    for (int i = 0; i < m_targets->topLevelItemCount(); ++i) {
        auto *item = m_targets->topLevelItem(i);
        if (item->checkState(0) != Qt::Checked) {
            item->setText(1, QStringLiteral("skipped"));
            item->setIcon(0, icons::icon(QStringLiteral("chevron-right"), ThemeManager::instance()->color(ColorRole::TextSecondary), 14));
            item->setData(1, Qt::UserRole, -1);
            continue;
        }
        const ApplyTargetPlan *tp = planIndex < m_plan.targets.size() ? &m_plan.targets[planIndex] : nullptr;
        item->setData(1, Qt::UserRole, planIndex);
        ++planIndex;
        if (!tp)
            continue;
        if (!tp->ok) {
            item->setText(1, QStringLiteral("error"));
            item->setIcon(0, icons::icon(QStringLiteral("error"), ThemeManager::instance()->color(ColorRole::Error), 14));
            item->setToolTip(1, tp->error);
        } else {
            item->setText(1, tp->effectiveChanges == 0 ? QStringLiteral("up to date") : QString::number(tp->effectiveChanges));
            item->setIcon(0, icons::icon(tp->effectiveChanges == 0 ? QStringLiteral("check") : QStringLiteral("check-circle"),
                                         ThemeManager::instance()->color(tp->effectiveChanges == 0 ? ColorRole::TextSecondary : ColorRole::Success), 14));
            item->setToolTip(1, tp->warnings.join(QLatin1Char('\n')));
        }
    }
    m_updating = false;

    // Problems + summary.
    QStringList problems = m_plan.errors;
    for (const auto &t : m_plan.targets)
        if (!t.ok)
            problems << QStringLiteral("%1: %2").arg(m_ctx.accountName(t.path), t.error);
    ui::setNotice(m_problems, problems.join(QLatin1Char('\n')), QStringLiteral("error"));

    const int files = m_plan.filesToModify();
    if (targets.isEmpty())
        m_summary->setText(QStringLiteral("Tick an account."));
    else if (!problems.isEmpty())
        m_summary->setText(QStringLiteral("Untick the accounts with errors."));
    else if (files == 0)
        m_summary->setText(QStringLiteral("Already set."));
    else
        m_summary->setText(QStringLiteral("%1 in %2. Backed up first.")
                               .arg(ui::count(m_plan.totalChanges(), QStringLiteral("change")), ui::count(files, QStringLiteral("account"))));
    m_apply->setEnabled(m_plan.allOk() && files > 0);
    showChangesFor(m_targets->currentItem() ? m_targets->indexOfTopLevelItem(m_targets->currentItem()) : 0);
}

void ApplyDialog::showChangesFor(int targetIndex)
{
    m_shownTarget = targetIndex;
    auto *item = m_targets->topLevelItem(targetIndex);
    m_updating = true;
    m_changes->setRowCount(0);
    // Show the values requested even for skipped targets (as "not selected").
    const int planIndex = item ? item->data(1, Qt::UserRole).toInt() : -1;
    const ApplyTargetPlan *tp = (planIndex >= 0 && planIndex < m_plan.targets.size()) ? &m_plan.targets[planIndex] : nullptr;
    m_changesTitle->setText(item ? QStringLiteral("Changes to %1").arg(item->text(0)) : QStringLiteral("Changes"));

    updateTurn(planIndex);

    auto *tm = ThemeManager::instance();
    // Current values straight from the target (also for excluded rows, which are not part of the plan).
    std::optional<IniDocument> targetDoc;
    if (tp && !tp->original.isEmpty())
        targetDoc = IniDocument::fromBytes(tp->original);
    // What really changes comes first, so it is never hidden below a long list of settings that stay the same.
    QList<IniValue> rows = m_values;
    if (targetDoc)
        std::stable_partition(rows.begin(), rows.end(), [&](const IniValue &v) { return targetDoc->value(v.section, v.key) != v.value; });
    for (const IniValue &v : rows) {
        const QString id = v.section.toLower() + QLatin1Char('/') + v.key.toLower();
        if (isOldScopeKey(v.key)) // Siege has no such scope any more
            continue;
        const Category cat = categorize(v.section, v.key);
        const bool catOn = m_opts.categories.isEmpty() || m_opts.categories.contains(cat);
        const bool included = catOn && !m_opts.excludedChangeIds.contains(id);
        const ChangeEntry *ce = nullptr;
        if (tp)
            for (const ChangeEntry &c : tp->changes)
                if (c.id() == id)
                    ce = &c;
        const int r = m_changes->rowCount();
        m_changes->insertRow(r);
        auto *check = new QTableWidgetItem;
        check->setFlags(Qt::ItemIsUserCheckable | (catOn ? Qt::ItemIsEnabled : Qt::NoItemFlags));
        check->setCheckState(included ? Qt::Checked : Qt::Unchecked);
        check->setData(Qt::UserRole, id);
        m_changes->setItem(r, 0, check);
        auto *nameItem = new QTableWidgetItem(readableKey(v.key));
        nameItem->setToolTip(QStringLiteral("%1 in the file, under [%2]\n%3").arg(v.key, v.section, categoryName(cat)));
        m_changes->setItem(r, 1, nameItem);
        QString current = QStringLiteral("-");
        if (targetDoc) {
            if (const auto have = targetDoc->value(v.section, v.key))
                current = readableValue(v.key, *have);
            else
                current = QStringLiteral("not in the file");
        }
        m_changes->setItem(r, 2, new QTableWidgetItem(current));
        auto *newItem = new QTableWidgetItem(readableValue(v.key, v.value));
        newItem->setToolTip(v.value);
        m_changes->setItem(r, 3, newItem);
        QString status;
        QColor statusColor = tm->color(ColorRole::TextSecondary);
        if (!included) {
            status = QStringLiteral("Left as it is");
        } else if (!ce) {
            status = tp ? QStringLiteral("-") : QStringLiteral("Not ticked");
        } else if (ce->skipped) {
            status = QStringLiteral("Not in this file");
            statusColor = tm->color(ColorRole::Warning);
        } else if (ce->kind == ChangeEntry::Kind::Modified) {
            status = QStringLiteral("Changes");
            statusColor = tm->color(ColorRole::PrimaryAccent);
        } else if (ce->kind == ChangeEntry::Kind::Added) {
            status = QStringLiteral("Added");
            statusColor = tm->color(ColorRole::Success);
        } else {
            status = QStringLiteral("Same");
        }
        auto *st = new QTableWidgetItem(status);
        st->setForeground(statusColor);
        m_changes->setItem(r, 4, st);
        if (!included)
            for (int c = 1; c < 5; ++c)
                m_changes->item(r, c)->setForeground(tm->color(ColorRole::TextSecondary));
        else if (ce && ce->kind != ChangeEntry::Kind::Unchanged)
            newItem->setForeground(statusColor);
    }
    m_updating = false;
}

void ApplyDialog::updateTurn(int planIndex)
{
    if (planIndex < 0 || planIndex >= m_plan.targets.size() || m_plan.targets[planIndex].original.isEmpty()) {
        m_turn->setLines({});
        return;
    }
    const ApplyTargetPlan &t = m_plan.targets[planIndex];
    auto profileOf = [this](const QByteArray &bytes) {
        SensitivityProfile p = SensitivityProfile::fromIni(IniDocument::fromBytes(bytes));
        p.dpi = m_ctx.mouseDpi();
        return p;
    };
    m_turn->setLines({{QStringLiteral("Now"), profileOf(t.original)}, {QStringLiteral("New"), profileOf(t.updated.isEmpty() ? t.original : t.updated)}});
}

namespace applyflow {

namespace {

/// Makes the change in the background, then reports per file.
void start(AppContext &ctx, QWidget *parent, const ApplyPlan &plan, const ApplyOptions &opts)
{
    QWidget *host = parent ? parent->window() : nullptr;
    QPointer<ui::LoadingOverlay> overlay = host ? new ui::LoadingOverlay(host) : nullptr;
    if (overlay)
        overlay->showMessage(QStringLiteral("Applying..."));
    // When "Your sensitivity" is what one of these files holds, it stays that way after the change.
    QStringList written;
    for (const ApplyTargetPlan &t : plan.targets)
        if (t.effectiveChanges > 0)
            written << t.path;
    const QString inUse = ctx.fileInUse(written);
    ApplyEngine *engine = &ctx.engine();
    auto *watcher = new QFutureWatcher<ApplyResult>(&ctx);
    QPointer<QWidget> guard(parent);
    QObject::connect(watcher, &QFutureWatcher<ApplyResult>::finished, &ctx, [watcher, overlay, guard, inUse, &ctx] {
        const ApplyResult result = watcher->result();
        watcher->deleteLater();
        if (overlay) {
            overlay->finish();
            overlay->deleteLater();
        }
        if (ctx.settings().maxBackupsPerFile > 0)
            ctx.backups().prune(ctx.settings().maxBackupsPerFile);
        if (!inUse.isEmpty() && ctx.fileInUse({inUse}).isEmpty())
            ctx.useSensitivityFrom(inUse);
        ctx.backupsEdited();
        if (result.success)
            ctx.notify(ToastType::Success, QStringLiteral("Applied"), QStringLiteral("You can undo this on Home."));
        else
            applyflow::showResult(ctx, guard ? guard.data() : nullptr, result);
        ctx.rescan();
    });
    watcher->setFuture(QtConcurrent::run([engine, plan, opts] { return engine->execute(plan, opts); }));
}

/// Holds confirmed changes while Siege is open. It writes its settings when it closes, so the
/// changes are worked out again from the files as they are after that.
class WaitingChanges : public QObject
{
public:
    static WaitingChanges *of(AppContext &ctx)
    {
        auto *w = ctx.findChild<QObject *>(QStringLiteral("waitingChanges"), Qt::FindDirectChildrenOnly);
        return w ? static_cast<WaitingChanges *>(w) : new WaitingChanges(ctx);
    }
    void add(QWidget *parent, const ApplyPlan &plan, const ApplyOptions &opts, const QString &label)
    {
        QStringList targets;
        for (const ApplyTargetPlan &t : plan.targets)
            targets << t.path;
        m_items.append({parent, plan.values, targets, opts, label});
        m_quiet = 0;
        m_timer.start(1500);
        showWaiting();
    }

private:
    void showWaiting()
    {
        QStringList labels;
        for (const Item &i : std::as_const(m_items))
            if (!labels.contains(i.label))
                labels << i.label;
        m_ctx.setWaitingChange(labels.join(QStringLiteral(", ")));
    }
    struct Item
    {
        QPointer<QWidget> parent;
        QList<IniValue> values;
        QStringList targets;
        ApplyOptions opts;
        QString label;
    };
    explicit WaitingChanges(AppContext &ctx) : QObject(&ctx), m_ctx(ctx)
    {
        setObjectName(QStringLiteral("waitingChanges"));
        connect(&m_timer, &QTimer::timeout, this, &WaitingChanges::look);
        connect(&ctx, &AppContext::waitingCancelled, this, [this] {
            m_timer.stop();
            m_items.clear();
        });
    }
    void look()
    {
        // Seen closed twice in a row, so its last write is done.
        m_quiet = GameDetector::runningGameProcesses().isEmpty() ? m_quiet + 1 : 0;
        if (m_quiet < 2)
            return;
        m_quiet = 0;
        const Item next = m_items.takeFirst(); // one at a time, so two changes never write the same file together
        if (m_items.isEmpty())
            m_timer.stop();
        showWaiting();
        run(next);
    }
    void run(const Item &i)
    {
        const ApplyPlan plan = ApplyEngine::plan(i.values, i.targets, i.opts);
        QStringList problems = plan.errors;
        for (const ApplyTargetPlan &t : plan.targets)
            if (!t.ok)
                problems << QStringLiteral("%1: %2").arg(m_ctx.accountName(t.path), t.error);
        if (!problems.isEmpty())
            m_ctx.notify(ToastType::Error, QStringLiteral("The change could not be made"), problems.join(QLatin1Char('\n')));
        else if (plan.filesToModify() == 0)
            m_ctx.notify(ToastType::Success, QStringLiteral("Already set"));
        else
            start(m_ctx, i.parent, plan, i.opts);
    }

    AppContext &m_ctx;
    QTimer m_timer;
    QList<Item> m_items;
    int m_quiet = 0;
};

void startOrWait(AppContext &ctx, QWidget *parent, const ApplyPlan &plan, const ApplyOptions &opts, const QString &label, bool siegeOpen)
{
    if (!siegeOpen) {
        start(ctx, parent, plan, opts);
        return;
    }
    WaitingChanges::of(ctx)->add(parent, plan, opts, label);
    ctx.notify(ToastType::Info, QStringLiteral("Close Siege to apply this"), QStringLiteral("Leave R6 Studio open until then."));
}

} // namespace

void showResult(AppContext &ctx, QWidget *parent, const ApplyResult &result)
{
    R6Dialog d(parent, result.success ? QStringLiteral("Applied") : QStringLiteral("Nothing was changed"),
               QString(), result.success ? QStringLiteral("check-circle") : QStringLiteral("error"));
    d.resize(820, 460);
    d.body()->addWidget(ui::notice(result.message, result.success ? QStringLiteral("success") : QStringLiteral("error")));
    auto *tree = new QTreeWidget;
    tree->setHeaderLabels({QStringLiteral("Account"), QStringLiteral("Result"), QStringLiteral("Details")});
    tree->setRootIsDecorated(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    auto *tm = ThemeManager::instance();
    for (const ApplyFileResult &f : result.files) {
        auto *item = new QTreeWidgetItem(tree);
        item->setText(0, ctx.accountName(f.path));
        item->setToolTip(0, QDir::toNativeSeparators(f.path));
        item->setText(1, ApplyFileResult::statusName(f.status));
        item->setText(2, f.message);
        item->setToolTip(2, f.message);
        QString icon = QStringLiteral("info");
        ColorRole role = ColorRole::TextSecondary;
        switch (f.status) {
        case ApplyFileResult::Status::Applied: icon = QStringLiteral("check-circle"); role = ColorRole::Success; break;
        case ApplyFileResult::Status::Unchanged: icon = QStringLiteral("check"); break;
        case ApplyFileResult::Status::Failed: icon = QStringLiteral("error"); role = ColorRole::Error; break;
        case ApplyFileResult::Status::RolledBack: icon = QStringLiteral("reset"); role = ColorRole::Warning; break;
        case ApplyFileResult::Status::NotAttempted: icon = QStringLiteral("info"); break;
        }
        item->setIcon(1, icons::icon(icon, tm->color(role), 16));
        item->setForeground(1, tm->color(role));
    }
    d.body()->addWidget(tree, 1);
    auto *ok = d.addButton(QStringLiteral("Done"), QStringLiteral("primary"));
    QObject::connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
    d.exec();
}

void run(AppContext &ctx, QWidget *parent, const QList<IniValue> &values, const QString &sourceLabel, const QString &title,
         const QStringList &onlyTargets, bool handPicked)
{
    if (ctx.targets().isEmpty() && onlyTargets.isEmpty()) {
        dialogs::message(parent, QStringLiteral("No accounts found"),
                         QStringLiteral("Start Siege once, or add your folder in Settings."),
                         QStringLiteral("warning"));
        return;
    }
    ApplyDialog dlg(ctx, values, sourceLabel, title, onlyTargets, handPicked, parent);
    if (dlg.exec() != QDialog::Accepted)
        return;
    startOrWait(ctx, parent, dlg.plan(), dlg.options(), sourceLabel, dlg.waitForSiege());
}

void runNow(AppContext &ctx, QWidget *parent, const QList<IniValue> &values, const QString &sourceLabel, const QString &onlyFile)
{
    QStringList files;
    if (!onlyFile.isEmpty())
        files << onlyFile;
    else
        for (const ConfigTarget &t : ctx.selectedTargets())
            files << t.filePath;
    ApplyOptions opts;
    opts.protectedDirs = ctx.protectedDirs();
    opts.onlyExistingKeys = onlyFile.isEmpty();
    const ApplyPlan plan = ApplyEngine::plan(values, files, opts);
    if (files.isEmpty() || !plan.allOk())
        run(ctx, parent, values, sourceLabel, QStringLiteral("Put these settings in your game"), onlyFile.isEmpty() ? QStringList() : files, true);
    else if (plan.filesToModify() == 0)
        ctx.notify(ToastType::Success, QStringLiteral("Already set"));
    else
        startOrWait(ctx, parent, plan, opts, sourceLabel, !GameDetector::runningGameProcesses().isEmpty());
}

QString nowText(const AppContext &ctx)
{
    const qsizetype n = ctx.selectedTargets().size();
    return n == 0 ? QStringLiteral("Apply") : QStringLiteral("Apply to %1").arg(ui::count(n, QStringLiteral("account")));
}

} // namespace applyflow

} // namespace r6
