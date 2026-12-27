#include "ui/presets/PresetsPage.h"

#include "app/AppContext.h"
#include "core/appearance/StyleSheet.h"
#include "core/presets/PresetImporter.h"
#include "core/sensitivity/SensitivityMath.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/dialogs/PresetEditorDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Figures.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

enum Column { ColStar, ColName, ColCategory, ColDpi, ColSlider, ColTravel, ColCount };
constexpr int IdRole = Qt::UserRole;
const QString kFavourites = QStringLiteral("@favourites");

QString sliderText(const SensitivityProfile &s)
{
    if (!s.horizontal)
        return QStringLiteral("?");
    const QString h = ui::num(*s.horizontal, 1), v = ui::num(s.verticalOrHorizontal(), 1);
    return h == v ? h : QStringLiteral("%1 / %2").arg(h, v);
}

std::optional<double> travelOf(const SensitivityProfile &s)
{
    if (!s.dpi || !s.horizontal || *s.horizontal <= 0)
        return std::nullopt;
    return sens::cmPer360(*s.dpi, *s.horizontal, s.multiplierOrDefault());
}

} // namespace

PresetsPage::PresetsPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 24);
    root->setSpacing(18);
    m_header = new ui::PageHeader(QStringLiteral("Presets"), QStringLiteral(" "));
    auto *exportAll = ui::button(QStringLiteral("Export all"));
    auto *imp = ui::button(QStringLiteral("Import"), QString(), QString(), QStringLiteral("A preset or a GameSettings.ini"));
    auto *add = ui::button(QStringLiteral("New preset"));
    m_exportAll = exportAll;
    m_header->actions()->addWidget(exportAll);
    m_header->actions()->addWidget(imp);
    m_header->actions()->addWidget(add);
    root->addWidget(m_header);

    // ---- Nothing saved yet
    m_welcome = new QWidget;
    auto *wl = new QVBoxLayout(m_welcome);
    wl->setContentsMargins(0, 14, 0, 0);
    wl->setSpacing(8);
    wl->addWidget(ui::label(QStringLiteral("No presets yet"), QStringLiteral("h3")));
    auto *explain = ui::label(QStringLiteral("Save your own settings, or copy someone's from Best settings and change them here."));
    explain->setWordWrap(true);
    explain->setMaximumWidth(640);
    wl->addWidget(explain);
    wl->addSpacing(8);
    auto *starts = new QHBoxLayout;
    starts->setSpacing(18);
    auto *first = ui::button(QStringLiteral("Save my current values"), QStringLiteral("primary"));
    auto *pros = ui::button(QStringLiteral("Best settings"), QStringLiteral("link"));
    starts->addWidget(first);
    starts->addWidget(pros);
    starts->addStretch();
    wl->addLayout(starts);
    wl->addStretch();
    root->addWidget(m_welcome, 1);

    // ---- Search, table and the selected preset
    m_list = new QWidget;
    auto *ll = new QVBoxLayout(m_list);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->setSpacing(18);
    auto *filters = new QHBoxLayout;
    filters->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search presets"));
    m_search->setAccessibleName(m_search->placeholderText());
    m_search->setClearButtonEnabled(true);
    m_category = new QComboBox;
    m_category->setAccessibleName(QStringLiteral("Show"));
    m_category->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_sort = new QComboBox;
    m_sort->setAccessibleName(QStringLiteral("Sort by"));
    m_sort->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_sort->addItems({QStringLiteral("Last changed"), QStringLiteral("Name"), QStringLiteral("Newest"), QStringLiteral("Last used"), QStringLiteral("Lowest DPI"),
                      QStringLiteral("Fewest cm")});
    filters->addWidget(m_search, 1);
    filters->addWidget(m_category);
    filters->addWidget(m_sort);
    ll->addLayout(filters);

    auto *split = new QHBoxLayout;
    split->setSpacing(32);
    auto *left = new QVBoxLayout;
    left->setSpacing(0);
    m_table = new QTableWidget(0, ColCount);
    ui::styleTable(m_table);
    m_table->setHorizontalHeaderLabels({QString(), QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("DPI"), QStringLiteral("Slider"),
                                        QStringLiteral("cm for one full turn")});
    m_table->verticalHeader()->setDefaultSectionSize(42);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setItemDelegateForColumn(ColTravel, new ui::TravelDelegate(m_table));
    m_table->setAccessibleName(QStringLiteral("Presets"));
    auto *h = m_table->horizontalHeader();
    h->setSectionsClickable(false);
    h->setMinimumSectionSize(28);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setSectionResizeMode(ColStar, QHeaderView::Fixed);
    h->setSectionResizeMode(ColName, QHeaderView::Stretch);
    h->setSectionResizeMode(ColTravel, QHeaderView::Stretch);
    m_table->setColumnWidth(ColStar, 34);
    left->addWidget(m_table, 1);
    m_empty = ui::label(QString(), QStringLiteral("muted"));
    m_empty->setWordWrap(true);
    m_empty->setContentsMargins(0, 16, 0, 0);
    left->addWidget(m_empty);
    split->addLayout(left, 1);
    m_detail = new QFrame;
    m_detail->setProperty("raised", true);
    m_detail->setFixedWidth(312);
    m_detailBody = new QVBoxLayout(m_detail);
    m_detailBody->setContentsMargins(24, 20, 24, 20);
    m_detailBody->setSpacing(10);
    split->addWidget(m_detail, 0, Qt::AlignTop);
    ll->addLayout(split, 1);
    root->addWidget(m_list, 1);

    auto *debounce = new QTimer(this);
    debounce->setSingleShot(true);
    debounce->setInterval(120);
    connect(debounce, &QTimer::timeout, this, &PresetsPage::rebuild);
    connect(m_search, &QLineEdit::textChanged, debounce, qOverload<>(&QTimer::start));
    connect(m_category, &QComboBox::currentIndexChanged, this, &PresetsPage::rebuild);
    connect(m_sort, &QComboBox::currentIndexChanged, this, &PresetsPage::rebuild);
    connect(add, &QPushButton::clicked, this, &PresetsPage::createPreset);
    connect(first, &QPushButton::clicked, this, &PresetsPage::createPreset);
    connect(pros, &QPushButton::clicked, this, [this] { m_ctx.navigate(TabPro); });
    connect(imp, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Import a preset"), QString(),
                                                       QStringLiteral("Presets and settings files (*.r6preset *.json *.ini *.txt *.cfg);;All files (*.*)"));
        if (!f.isEmpty())
            importFile(f);
    });
    connect(exportAll, &QPushButton::clicked, this, [this] {
        const auto &presets = m_ctx.presets().presets();
        const QString f = QFileDialog::getSaveFileName(this, QStringLiteral("Export every preset"), m_ctx.exportDir() + QStringLiteral("/r6studio_presets.r6preset"),
                                                       QStringLiteral("R6 Studio preset (*.r6preset);;JSON (*.json)"));
        if (f.isEmpty())
            return;
        QString err;
        if (PresetStore::exportPresets(presets, f, &err)) {
            m_ctx.rememberExportDir(f);
            m_ctx.notify(ToastType::Success, QStringLiteral("%1 exported").arg(ui::count(presets.size(), QStringLiteral("preset"))), QDir::toNativeSeparators(f));
        } else {
            m_ctx.notify(ToastType::Error, QStringLiteral("Could not export"), err);
        }
    });
    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int row, int, int before, int) {
        if (row != before && !m_filling)
            select(idAt(row));
    });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int column) {
        if (column == ColStar)
            toggleFavorite(idAt(row));
    });
    connect(m_table, &QTableWidget::cellActivated, this, [this](int row, int column) {
        if (column != ColStar)
            openPreset(idAt(row));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QString id = idAt(m_table->rowAt(pos.y()));
        if (!id.isEmpty())
            showMenu(id, m_table->viewport()->mapToGlobal(pos));
    });
    connect(&m_ctx, &AppContext::presetsChanged, this, [this] {
        rebuildFilters();
        rebuild();
    });
    connect(&m_ctx, &AppContext::profileChanged, this, &PresetsPage::rebuild);
    connect(&m_ctx.theme(), &ThemeManager::changed, this, &PresetsPage::rebuild);
    rebuildFilters();
    rebuild();
}

void PresetsPage::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const bool narrow = width() < 960;
    m_table->setColumnHidden(ColCategory, narrow);
    m_detail->setFixedWidth(narrow ? 286 : 312);
}

void PresetsPage::rebuildFilters()
{
    const QString cur = m_category->currentData().toString();
    const QSignalBlocker b(m_category);
    m_category->clear();
    m_category->addItem(QStringLiteral("All presets"), QString());
    m_category->addItem(QStringLiteral("Favourites"), kFavourites);
    for (const QString &c : m_ctx.presets().categories())
        m_category->addItem(c, c);
    m_category->setCurrentIndex(std::max(0, m_category->findData(cur)));
}

QList<Preset> PresetsPage::filtered() const
{
    const QString q = m_search->text().trimmed();
    const QString cat = m_category->currentData().toString();
    QList<Preset> out;
    for (const Preset &p : m_ctx.presets().presets()) {
        if (!q.isEmpty() && !p.name.contains(q, Qt::CaseInsensitive) && !p.description.contains(q, Qt::CaseInsensitive)
            && !p.tags.join(QLatin1Char(' ')).contains(q, Qt::CaseInsensitive) && !p.category.contains(q, Qt::CaseInsensitive))
            continue;
        if (cat == kFavourites ? !p.favorite : !cat.isEmpty() && p.category != cat)
            continue;
        out.append(p);
    }
    auto cm = [](const Preset &p) {
        return (p.settings.dpi && p.settings.horizontal) ? sens::cmPer360(*p.settings.dpi, *p.settings.horizontal, p.settings.multiplierOrDefault()) : 1e9;
    };
    switch (m_sort->currentIndex()) {
    case 1: std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.name.toLower() < b.name.toLower(); }); break;
    case 2: std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.created > b.created; }); break;
    case 3: std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.lastUsed > b.lastUsed; }); break;
    case 4: std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.settings.dpi.value_or(1 << 30) < b.settings.dpi.value_or(1 << 30); }); break;
    case 5: std::stable_sort(out.begin(), out.end(), [&](const Preset &a, const Preset &b) { return cm(a) < cm(b); }); break;
    default: std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.modified > b.modified; }); break;
    }
    // Favourites first.
    std::stable_sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.favorite && !b.favorite; });
    return out;
}

QString PresetsPage::idAt(int row) const
{
    const QTableWidgetItem *item = row >= 0 ? m_table->item(row, ColName) : nullptr;
    return item ? item->data(IdRole).toString() : QString();
}

void PresetsPage::rebuild()
{
    const auto list = filtered();
    const auto total = m_ctx.presets().presets().size();
    m_exportAll->setEnabled(total > 0);
    m_welcome->setVisible(total == 0);
    m_list->setVisible(total > 0);
    m_header->setSubtitle(total == 0                 ? QStringLiteral("Your own settings")
                          : list.size() == total     ? QStringLiteral("%1").arg(ui::count(total, QStringLiteral("preset")))
                                                     : QStringLiteral("%1 of %2").arg(list.size()).arg(ui::count(total, QStringLiteral("preset"))));

    double longest = 1;
    for (const Preset &p : list)
        longest = std::max(longest, travelOf(p.settings).value_or(0));
    auto &tm = m_ctx.theme();
    const QColor soft = tm.color(ColorRole::TextSecondary);
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    m_filling = true;
    m_table->setRowCount(0);
    m_table->setRowCount(int(list.size()));
    int current = -1;
    for (int row = 0; row < list.size(); ++row) {
        const Preset &p = list[row];
        const auto cm = travelOf(p.settings);
        const QString texts[ColCount] = {QString(), p.name, p.category, p.settings.dpi ? QString::number(*p.settings.dpi) : QStringLiteral("?"),
                                         sliderText(p.settings), QString()};
        for (int c = 0; c < ColCount; ++c) {
            auto *item = new QTableWidgetItem(texts[c]);
            if (c == ColCategory || texts[c] == QStringLiteral("?"))
                item->setForeground(soft);
            m_table->setItem(row, c, item);
        }
        QTableWidgetItem *name = m_table->item(row, ColName);
        name->setData(IdRole, p.id);
        name->setFont(bold);
        name->setToolTip(p.description);
        QTableWidgetItem *travel = m_table->item(row, ColTravel);
        travel->setData(ui::TravelDelegate::TravelRole, cm.value_or(0));
        travel->setData(ui::TravelDelegate::LongestRole, longest);
        travel->setData(Qt::AccessibleTextRole, cm ? QStringLiteral("%1 cm").arg(*cm, 0, 'f', 1) : QStringLiteral("Unknown"));
        QTableWidgetItem *star = m_table->item(row, ColStar);
        star->setIcon(icons::icon(p.favorite ? QStringLiteral("star-filled") : QStringLiteral("star"),
                                  p.favorite ? tm.color(ColorRole::Warning) : color::mix(tm.color(ColorRole::Button), soft, 0.45), 16));
        star->setToolTip(p.favorite ? QStringLiteral("Remove from favourites") : QStringLiteral("Add to favourites"));
        if (p.id == m_selected)
            current = row;
    }
    if (current < 0 && !list.isEmpty())
        current = 0;
    if (current >= 0) {
        m_table->selectRow(current);
        m_table->setCurrentCell(current, ColName);
    }
    m_filling = false;
    m_empty->setText(m_category->currentData().toString() == kFavourites && m_search->text().trimmed().isEmpty()
                         ? QStringLiteral("No favourites yet. Click a star.")
                         : QStringLiteral("Nothing found."));
    m_empty->setVisible(list.isEmpty());
    select(current >= 0 ? idAt(current) : QString());
}

void PresetsPage::select(const QString &id)
{
    m_selected = id;
    ui::clearLayout(m_detailBody);
    const Preset *found = id.isEmpty() ? nullptr : m_ctx.presets().find(id);
    m_detail->setVisible(found);
    if (!found)
        return;
    const Preset p = *found;
    const SensitivityProfile &s = p.settings;
    const SensitivityProfile mine = m_ctx.activeProfile();
    auto text = [&](const QString &t, const QString &role = QString()) {
        auto *l = ui::label(t, role);
        l->setTextFormat(Qt::PlainText); // names and notes can come from other people's files
        l->setWordWrap(true);
        m_detailBody->addWidget(l);
        return l;
    };
    auto *title = new QVBoxLayout;
    title->setSpacing(0);
    auto *name = ui::label(p.name, QStringLiteral("h2"));
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    title->addWidget(name);
    QStringList about;
    if (!p.category.isEmpty())
        about << p.category;
    about << p.tags;
    if (!about.isEmpty()) {
        auto *sub = ui::label(about.join(QStringLiteral(", ")), QStringLiteral("muted"));
        sub->setTextFormat(Qt::PlainText);
        sub->setWordWrap(true);
        title->addWidget(sub);
    }
    m_detailBody->addLayout(title);

    const auto theirs = travelOf(s), ours = travelOf(mine);
    if (theirs && ours) {
        const double diff = (*theirs / *ours - 1) * 100;
        text(std::abs(diff) < 0.5 ? QStringLiteral("One full turn: %1 cm, same as now").arg(*theirs, 0, 'f', 1)
                                  : QStringLiteral("One full turn: %1 cm, %2% %3 than now")
                                        .arg(*theirs, 0, 'f', 1).arg(std::abs(diff), 0, 'f', std::abs(diff) < 10 ? 1 : 0)
                                        .arg(diff > 0 ? QStringLiteral("more") : QStringLiteral("less")));
    } else if (theirs) {
        text(QStringLiteral("One full turn: %1 cm").arg(*theirs, 0, 'f', 1));
    }
    if (!p.description.isEmpty())
        text(p.description, QStringLiteral("muted"));

    // ---- Side by side with what is used now
    auto *gridHost = new QWidget;
    auto *grid = new QGridLayout(gridHost);
    grid->setContentsMargins(0, 0, 8, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(0);
    grid->setColumnStretch(0, 1);
    int line = 0;
    auto cells = [&](const QString &a, const QString &b, const QString &c, bool head = false) {
        QLabel *labels[] = {ui::label(a, head ? QStringLiteral("caption") : QString()), ui::label(b, head ? QStringLiteral("caption") : QStringLiteral("strong")),
                            ui::label(c, head ? QStringLiteral("caption") : QStringLiteral("muted"))};
        for (int i = 0; i < 3; ++i) {
            labels[i]->setContentsMargins(0, head ? 2 : 7, 0, head ? 5 : 7);
            grid->addWidget(labels[i], line, i);
        }
        ++line;
        grid->addWidget(ui::divider(), line++, 0, 1, 3);
    };
    const QString none = QStringLiteral("?");
    auto number = [&](const std::optional<double> &v) { return v ? ui::num(*v, 1) : none; };
    // The slider, and below it how far one full turn is with that scope.
    auto scopeText = [&](const SensitivityProfile &p, int scope) {
        const auto cm = p.scopeCm(scope);
        return number(p.scopeSlider(scope)) + (cm ? QStringLiteral("\n%1 cm").arg(*cm, 0, 'f', 1) : QString());
    };
    cells(QStringLiteral("Setting"), QStringLiteral("Preset"), QStringLiteral("Now"), true);
    cells(QStringLiteral("DPI"), s.dpi ? QString::number(*s.dpi) : none, mine.dpi ? QString::number(*mine.dpi) : none);
    cells(QStringLiteral("Slider"), sliderText(s), sliderText(mine));
    cells(QStringLiteral("Multiplier"), s.multiplier ? ui::num(*s.multiplier, 6) : none, ui::num(mine.multiplierOrDefault(), 6));
    if (s.fov)
        cells(QStringLiteral("Field of view"), number(s.fov), number(mine.fov));
    if (!s.aspectRatio.isEmpty())
        cells(QStringLiteral("Aspect ratio"), s.aspectRatio, mine.aspectRatio.isEmpty() ? none : mine.aspectRatio);
    const bool perScope = s.adsUseSpecific.value_or(true) && std::any_of(s.adsScopes.begin(), s.adsScopes.end(), [](const auto &v) { return v.has_value(); });
    if (!perScope && s.adsGlobal)
        cells(QStringLiteral("Every scope"), number(s.adsGlobal), number(mine.adsGlobal));
    if (perScope)
        for (int i = 0; i < kScopeCount; ++i)
            if (s.adsScopes[i])
                cells(QStringLiteral("%1 scope").arg(QString::fromLatin1(scopes()[i].label)), scopeText(s, i), scopeText(mine, i));
    auto *scroll = ui::scroll(gridHost);
    const int wanted = gridHost->sizeHint().height() + 2;
    scroll->setMinimumHeight(std::min(wanted, 120));
    scroll->setMaximumHeight(wanted);
    m_detailBody->addWidget(scroll, 1);

    if (!p.game.isEmpty())
        text(QStringLiteral("and %1 more settings").arg(p.game.size()), QStringLiteral("muted"));

    // ---- What you can do with it
    auto *apply = ui::button(QStringLiteral("Use in my game"), QStringLiteral("primary"));
    connect(apply, &QPushButton::clicked, this, [this, id] { applyPreset(id); });
    m_detailBody->addWidget(apply);
    auto *edit = ui::button(QStringLiteral("Edit"));
    connect(edit, &QPushButton::clicked, this, [this, id] { editPreset(id); });
    m_detailBody->addWidget(edit);
    auto *links = new QHBoxLayout;
    links->setSpacing(16);
    auto *exp = ui::button(QStringLiteral("Export"), QStringLiteral("link"));
    connect(exp, &QPushButton::clicked, this, [this, id] {
        if (const Preset *cur = m_ctx.presets().find(id))
            profileactions::exportPreset(m_ctx, this, *cur);
    });
    links->addWidget(exp);
    auto *more = ui::button(QStringLiteral("More"), QStringLiteral("link"));
    connect(more, &QPushButton::clicked, this, [this, id, more] { showMenu(id, more->mapToGlobal(QPoint(0, more->height() + 4))); });
    links->addWidget(more);
    links->addStretch();
    m_detailBody->addLayout(links);
}

void PresetsPage::showMenu(const QString &id, const QPoint &pos)
{
    const Preset *p = m_ctx.presets().find(id);
    if (!p)
        return;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Open in Sensitivity"), this, [this, id] { openPreset(id); });
    menu.addAction(QStringLiteral("Rename..."), this, [this, id] { renamePreset(id); });
    menu.addAction(p->favorite ? QStringLiteral("Remove from favourites") : QStringLiteral("Add to favourites"), this, [this, id] { toggleFavorite(id); });
    menu.addAction(QStringLiteral("Duplicate"), this, [this, id] {
        if (const auto d = m_ctx.presets().duplicate(id)) {
            m_selected = d->id;
            m_ctx.presetsEdited();
            m_ctx.notify(ToastType::Success, QStringLiteral("Preset duplicated"), d->name);
        }
    });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Copy the values"), this, [this, id] {
        if (const Preset *cur = m_ctx.presets().find(id))
            profileactions::copy(m_ctx, cur->settings, QStringLiteral("R6 Studio preset: %1").arg(cur->name));
    });
    menu.addAction(QStringLiteral("Export..."), this, [this, id] {
        if (const Preset *cur = m_ctx.presets().find(id))
            profileactions::exportPreset(m_ctx, this, *cur);
    });
    menu.addAction(QStringLiteral("Compare with my values..."), this, [this, id] {
        if (const Preset *cur = m_ctx.presets().find(id)) {
            CompareProfilesDialog d(m_ctx.activeProfile(), m_ctx.activeProfileName(), cur->settings, cur->name, this);
            d.exec();
        }
    });
    menu.addAction(QStringLiteral("Use as my values in the app"), this, [this, id] {
        if (const Preset *cur = m_ctx.presets().find(id)) {
            const Preset copy = *cur;
            m_ctx.setActiveProfile(copy.settings, copy.name);
            m_ctx.notify(ToastType::Success, QStringLiteral("Your values are now \"%1\"").arg(copy.name), QStringLiteral("Your game files did not change."));
        }
    });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Delete..."), this, [this, id] { deletePreset(id); });
    menu.exec(pos);
}

void PresetsPage::toggleFavorite(const QString &id)
{
    if (const Preset *cur = m_ctx.presets().find(id)) {
        m_ctx.presets().setFavorite(id, !cur->favorite);
        m_ctx.presetsEdited();
    }
}

void PresetsPage::openPreset(const QString &id)
{
    const Preset *cur = m_ctx.presets().find(id);
    if (!cur)
        return;
    const Preset copy = *cur;
    m_ctx.presets().markUsed(id);
    m_ctx.presetsEdited();
    m_ctx.loadIntoCalculator(copy.settings, copy.name);
}

void PresetsPage::applyPreset(const QString &id)
{
    const Preset *cur = m_ctx.presets().find(id);
    if (!cur)
        return;
    const Preset copy = *cur;
    // The buttons of this panel are rebuilt when presets change, so leave their click handler first.
    QTimer::singleShot(0, this, [this, copy] {
        m_ctx.presets().markUsed(copy.id);
        m_ctx.presetsEdited();
        applyflow::run(m_ctx, this, copy.iniValues(), QStringLiteral("Preset \"%1\"").arg(copy.name), QStringLiteral("Use %1").arg(copy.name));
    });
}

void PresetsPage::createPreset()
{
    Preset p;
    p.name = m_ctx.presets().uniqueName(QStringLiteral("New preset"));
    p.settings = m_ctx.activeProfile();
    p.origin = QStringLiteral("manual");
    PresetEditorDialog d(m_ctx, p, PresetEditorDialog::Mode::Create, this);
    if (d.exec() != QDialog::Accepted)
        return;
    const Preset saved = m_ctx.presets().add(d.preset());
    m_selected = saved.id;
    m_ctx.presetsEdited();
    m_ctx.notify(ToastType::Success, QStringLiteral("Preset saved"), saved.name);
}

void PresetsPage::editPreset(const QString &id)
{
    const Preset *cur = m_ctx.presets().find(id);
    if (!cur)
        return;
    PresetEditorDialog d(m_ctx, *cur, PresetEditorDialog::Mode::Edit, this);
    if (d.exec() != QDialog::Accepted)
        return;
    if (m_ctx.presets().update(d.preset())) {
        m_ctx.presetsEdited();
        m_ctx.notify(ToastType::Success, QStringLiteral("Preset saved"), d.preset().name);
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not save preset"), m_ctx.presets().lastError());
    }
}

void PresetsPage::renamePreset(const QString &id)
{
    const Preset *cur = m_ctx.presets().find(id);
    if (!cur)
        return;
    bool ok = false;
    const QString name = dialogs::askText(this, QStringLiteral("Rename preset"), QStringLiteral("Name"), cur->name, &ok);
    if (!ok || name == cur->name)
        return;
    Preset p = *cur;
    p.name = name;
    m_ctx.presets().update(p);
    m_ctx.presetsEdited();
}

void PresetsPage::deletePreset(const QString &id)
{
    const Preset *cur = m_ctx.presets().find(id);
    if (!cur)
        return;
    const QString name = cur->name;
    if (m_ctx.settings().confirmPresetDelete
        && !dialogs::confirm(this, QStringLiteral("Delete \"%1\"?").arg(name), QStringLiteral("It can't be brought back."),
                             QStringLiteral("Delete"), true))
        return;
    m_ctx.presets().remove(id);
    m_ctx.presetsEdited();
    m_ctx.notify(ToastType::Success, QStringLiteral("Preset deleted"), name);
}

void PresetsPage::importFile(const QString &path)
{
    const PresetImportResult r = PresetImporter::importFile(path);
    if (!r.ok()) {
        dialogs::message(this, QStringLiteral("No settings found in that file"), r.error.isEmpty() ? QString() : r.error,
                         QStringLiteral("warning"), r.ignored.mid(0, 30).join(QLatin1Char('\n')));
        return;
    }
    m_ctx.recordImport(path, QStringLiteral("Preset"));
    if (r.presets.size() == 1) {
        Preset p = r.presets.first();
        if (!p.settings.dpi && m_ctx.activeProfile().dpi)
            p.settings.dpi = m_ctx.activeProfile().dpi;
        p.name = m_ctx.presets().uniqueName(p.name.isEmpty() ? QFileInfo(path).completeBaseName() : p.name);
        PresetEditorDialog d(m_ctx, p, PresetEditorDialog::Mode::Review, this, r.ignored);
        if (d.exec() != QDialog::Accepted)
            return;
        const Preset saved = m_ctx.presets().add(d.preset());
        m_selected = saved.id;
        m_ctx.presetsEdited();
        m_ctx.notify(ToastType::Success, QStringLiteral("Preset imported"), saved.name);
        return;
    }
    QStringList names;
    for (const Preset &p : r.presets)
        names << p.name;
    if (!dialogs::confirm(this, QStringLiteral("Import %1 presets?").arg(r.presets.size()), QStringLiteral("Yours are kept."),
                          QStringLiteral("Import"), false, names.join(QLatin1Char('\n'))))
        return;
    for (Preset p : r.presets) {
        p.name = m_ctx.presets().uniqueName(p.name);
        m_ctx.presets().add(p);
    }
    m_ctx.presetsEdited();
    m_ctx.notify(ToastType::Success, QStringLiteral("%1 presets imported").arg(r.presets.size()));
}

} // namespace r6
