#include "ui/pro_settings/ProSettingsPage.h"

#include "app/AppContext.h"
#include "core/appearance/StyleSheet.h"
#include "core/sensitivity/SensitivityMath.h"
#include "core/utilities/Paths.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Figures.h"
#include "ui/widgets/Widgets.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

const QString kProfileFilter = QStringLiteral("Configurations (*.ini *.json *.txt *.cfg *.r6preset);;INI (*.ini);;JSON (*.json *.r6preset);;Text (*.txt *.cfg);;All files (*.*)");
const QString kYou = QStringLiteral("@you"); ///< id of the row with the user's own values

enum Column { ColStar, ColPlayer, ColTeam, ColDpi, ColSlider, ColMultiplier, ColTravel, ColCount };
enum Sort { ShortestFirst, LongestFirst, ByName, ByTeam, LowestDpi, HighestDpi };
constexpr int IdRole = Qt::UserRole, TravelRole = ui::TravelDelegate::TravelRole;

const QString kFavourites = QStringLiteral("favourites");

QString sliderText(const SensitivityProfile &s)
{
    if (!s.horizontal)
        return QStringLiteral("?");
    const QString h = ui::num(*s.horizontal, 1), v = ui::num(s.verticalOrHorizontal(), 1);
    return h == v ? h : QStringLiteral("%1 / %2").arg(h, v);
}

std::optional<double> travelOf(const SensitivityProfile &s)
{
    if (!s.dpi || !s.horizontal || !s.multiplier || *s.horizontal <= 0 || *s.multiplier <= 0)
        return std::nullopt;
    return sens::cmPer360(*s.dpi, *s.horizontal, *s.multiplier);
}

/// "40 / 20" for people who play with a controller.
QString controllerText(const ProPlayer &p)
{
    QString h, v;
    for (const IniValue &i : p.game) {
        if (i.key == QLatin1String("YawSensitivity"))
            h = i.value;
        else if (i.key == QLatin1String("PitchSensitivity"))
            v = i.value;
    }
    return h.isEmpty() ? QStringLiteral("?") : QStringLiteral("%1 / %2").arg(h, v);
}

/// What the Team column says for people who are not professional players.
QString groupText(const ProPlayer &p)
{
    if (!p.team.isEmpty())
        return p.team;
    if (p.category == profilecat::Pro)
        return QStringLiteral("Team unknown");
    return profilecat::label(p.category);
}

} // namespace

ProSettingsPage::ProSettingsPage(AppContext &ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(ui::kPageMargin, 32, ui::kPageMargin, 24);
    root->setSpacing(18);

    m_header = new ui::PageHeader(QStringLiteral("Best settings"), QStringLiteral(" "));
    auto *add = ui::button(QStringLiteral("Add a player"));
    m_header->actions()->addWidget(add);
    root->addWidget(m_header);
    connect(add, &QPushButton::clicked, this, [this, add] {
        QMenu menu(this);
        menu.addAction(QStringLiteral("From a settings file..."), this, &ProSettingsPage::addProfileFromFile);
        menu.addAction(QStringLiteral("Type in the values..."), this, &ProSettingsPage::addCustomProfile);
        menu.addSeparator();
        menu.addAction(QStringLiteral("Add a saved list..."), this, &ProSettingsPage::importList);
        menu.addAction(QStringLiteral("Save this list..."), this, &ProSettingsPage::saveList);
        menu.exec(add->mapToGlobal(QPoint(add->width() - menu.sizeHint().width(), add->height() + 4)));
    });

    // ---- Groups, search and order
    auto *filters = new QHBoxLayout;
    filters->setSpacing(12);
    m_groups = {QString(), profilecat::Pro, profilecat::Creator, kFavourites, profilecat::Custom};
    m_show = ui::SegmentedControl::tabs({QStringLiteral("Everyone"), QStringLiteral("Pros"), QStringLiteral("Content creators"), QStringLiteral("Favourites"), QStringLiteral("Added by you")});
    filters->addWidget(m_show);
    filters->addStretch(1);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search"));
    m_search->setAccessibleName(m_search->placeholderText());
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(160);
    m_search->setMaximumWidth(260);
    filters->addWidget(m_search, 2);
    m_sort = new QComboBox;
    m_sort->setAccessibleName(QStringLiteral("Sort by"));
    m_sort->setToolTip(m_sort->accessibleName());
    m_sort->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_sort->addItems({QStringLiteral("Fewest cm"), QStringLiteral("Most cm"), QStringLiteral("Name"), QStringLiteral("Team"), QStringLiteral("Lowest DPI"), QStringLiteral("Highest DPI")});
    filters->addWidget(m_sort);
    root->addLayout(filters);

    // ---- Table and the selected player
    auto *split = new QHBoxLayout;
    split->setSpacing(32);
    auto *left = new QVBoxLayout;
    left->setSpacing(0);
    m_table = new QTableWidget(0, ColCount);
    m_table->setHorizontalHeaderLabels({QString(), QStringLiteral("Player"), QStringLiteral("Team"), QStringLiteral("DPI"), QStringLiteral("Slider"),
                                        QStringLiteral("Multiplier"), QStringLiteral("cm for one full turn")});
    m_table->setShowGrid(false);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(42);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setItemDelegateForColumn(ColTravel, new ui::TravelDelegate(m_table));
    m_table->setAccessibleName(QStringLiteral("Players"));
    auto *h = m_table->horizontalHeader();
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    h->setHighlightSections(false);
    h->setSectionsClickable(false);
    h->setMinimumSectionSize(28);
    h->setSectionResizeMode(QHeaderView::ResizeToContents);
    h->setSectionResizeMode(ColStar, QHeaderView::Fixed);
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
    root->addLayout(split, 1);

    auto *debounce = new QTimer(this);
    debounce->setSingleShot(true);
    debounce->setInterval(120);
    connect(debounce, &QTimer::timeout, this, &ProSettingsPage::rebuild);
    connect(m_search, &QLineEdit::textChanged, debounce, qOverload<>(&QTimer::start));
    connect(m_sort, &QComboBox::currentIndexChanged, this, &ProSettingsPage::rebuild);
    connect(m_show, &ui::SegmentedControl::currentChanged, this, &ProSettingsPage::rebuild);
    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int row, int, int before, int) {
        if (row != before && !m_filling)
            select(idAt(row));
    });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int column) {
        const QString id = idAt(row);
        if (column == ColStar && id != kYou)
            m_ctx.setFavoritePro(id, !m_ctx.isFavoritePro(id));
    });
    connect(m_table, &QTableWidget::cellActivated, this, [this](int row, int column) {
        if (column != ColStar && idAt(row) != kYou)
            openPlayer(idAt(row));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QString id = idAt(m_table->rowAt(pos.y()));
        if (!id.isEmpty() && id != kYou)
            showContextMenu(id, m_table->viewport()->mapToGlobal(pos));
    });
    connect(&m_ctx, &AppContext::prosChanged, this, &ProSettingsPage::rebuild);
    connect(&m_ctx, &AppContext::favoritesChanged, this, &ProSettingsPage::rebuild);
    connect(&m_ctx, &AppContext::profileChanged, this, &ProSettingsPage::rebuild);
    connect(&m_ctx.theme(), &ThemeManager::changed, this, &ProSettingsPage::rebuild);
    rebuild();
}

void ProSettingsPage::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    // The multiplier is also in the panel on the right, so it is the first column to go.
    const bool narrow = width() < 960;
    m_table->setColumnHidden(ColMultiplier, narrow);
    m_detail->setFixedWidth(narrow ? 286 : 312);
}

QString ProSettingsPage::group() const { return m_groups.value(m_show->current()); }

QList<ProPlayer> ProSettingsPage::filtered() const
{
    const QString q = m_search->text().trimmed(), show = group();
    QList<ProPlayer> out;
    for (const ProPlayer &p : m_ctx.pros().recommended() + m_ctx.pros().players()) {
        const QString text = QStringList{p.name, p.team, p.country, p.region, p.description}.join(QLatin1Char('\n'));
        if (!q.isEmpty() && !text.contains(q, Qt::CaseInsensitive))
            continue;
        const bool wanted = show.isEmpty()               ? p.alsoPro.isEmpty() || !m_ctx.pros().find(p.alsoPro) // nobody twice
                            : show == kFavourites        ? m_ctx.isFavoritePro(p.id)
                            : show == profilecat::Custom ? p.canEdit()
                                                         : p.category == show;
        if (wanted)
            out.append(p);
    }
    const int sort = m_sort->currentIndex();
    auto key = [sort](const ProPlayer &p) -> QVariant {
        switch (sort) {
        case ByName: return p.name.toLower();
        case ByTeam: return p.team.isEmpty() ? QVariant() : QVariant(p.team.toLower());
        case LowestDpi:
        case HighestDpi: return p.settings.dpi ? QVariant(*p.settings.dpi) : QVariant();
        default: return p.cmPer360() && p.plausible() ? QVariant(*p.cmPer360()) : QVariant();
        }
    };
    const bool descending = sort == LongestFirst || sort == HighestDpi;
    std::stable_sort(out.begin(), out.end(), [&](const ProPlayer &a, const ProPlayer &b) {
        const QVariant ka = key(a), kb = key(b);
        if (!ka.isValid() || !kb.isValid())
            return ka.isValid() && !kb.isValid(); // unknown values always last
        const auto cmp = QVariant::compare(ka, kb);
        if (cmp == QPartialOrdering::Equivalent)
            return a.name.toLower() < b.name.toLower();
        return descending ? cmp == QPartialOrdering::Greater : cmp == QPartialOrdering::Less;
    });
    return out;
}

QString ProSettingsPage::idAt(int row) const
{
    const QTableWidgetItem *item = row >= 0 ? m_table->item(row, ColPlayer) : nullptr;
    return item ? item->data(IdRole).toString() : QString();
}

void ProSettingsPage::rebuild()
{
    const QList<ProPlayer> list = filtered();
    const SensitivityProfile &mine = m_ctx.activeProfile();
    const auto myTravel = travelOf(mine);
    const int sort = m_sort->currentIndex();

    double longest = myTravel.value_or(1);
    for (const ProPlayer &p : list)
        if (p.plausible())
            longest = std::max(longest, p.cmPer360().value_or(0));

    // Your own row sits where the sorting puts it; for the other orders it stays on top.
    qsizetype you = 0;
    if (myTravel && (sort == ShortestFirst || sort == LongestFirst))
        for (you = 0; you < list.size(); ++you) {
            const auto cm = list[you].plausible() ? list[you].cmPer360() : std::nullopt;
            if (!cm || (sort == ShortestFirst ? *cm > *myTravel : *cm < *myTravel))
                break;
        }

    auto &tm = m_ctx.theme();
    const QColor soft = tm.color(ColorRole::TextSecondary);
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    m_filling = true;
    m_table->setRowCount(0);
    m_table->setRowCount(int(list.size()) + 1);
    auto fill = [&](int row, const QString &id, const QString &name, const QString &team, const SensitivityProfile &s, std::optional<double> cm, const QString &tip,
                    const QString &controller = QString()) {
        const bool pad = !controller.isEmpty();
        const QString unknown = pad ? QStringLiteral("-") : QStringLiteral("?");
        const QString texts[ColCount] = {QString(), name, team, pad ? QStringLiteral("Controller") : s.dpi ? QString::number(*s.dpi) : unknown, pad ? controller : sliderText(s),
                                         s.multiplier ? ui::num(*s.multiplier, 6) : unknown, QString()};
        for (int c = 0; c < ColCount; ++c) {
            auto *item = new QTableWidgetItem(texts[c]);
            item->setToolTip(tip);
            if (c == ColTeam || texts[c] == unknown)
                item->setForeground(soft);
            m_table->setItem(row, c, item);
        }
        QTableWidgetItem *player = m_table->item(row, ColPlayer);
        player->setData(IdRole, id);
        player->setFont(bold);
        QTableWidgetItem *travel = m_table->item(row, ColTravel);
        travel->setData(TravelRole, cm.value_or(0));
        travel->setData(ui::TravelDelegate::LongestRole, longest);
        travel->setData(ui::TravelDelegate::MineRole, id == kYou);
        travel->setData(Qt::AccessibleTextRole, cm ? QStringLiteral("%1 cm").arg(*cm, 0, 'f', 1) : QStringLiteral("Unknown"));
        if (id == kYou) {
            player->setForeground(tm.color(ColorRole::PrimaryAccent));
        } else {
            const bool fav = m_ctx.isFavoritePro(id);
            QTableWidgetItem *star = m_table->item(row, ColStar);
            star->setIcon(icons::icon(fav ? QStringLiteral("star-filled") : QStringLiteral("star"), fav ? tm.color(ColorRole::Warning) : color::mix(tm.color(ColorRole::Button), soft, 0.45), 16));
            star->setToolTip(fav ? QStringLiteral("Remove from favourites") : QStringLiteral("Add to favourites"));
        }
    };
    int row = 0;
    for (qsizetype i = 0; i <= list.size(); ++i) {
        if (i == you)
            fill(row++, kYou, QStringLiteral("You"), QString(), mine, myTravel, QString());
        if (i == list.size())
            break;
        const ProPlayer &p = list[i];
        QString tip = p.description;
        if (!p.plausible())
            tip = QStringLiteral("One of these numbers is probably published wrong.");
        fill(row++, p.id, p.name, groupText(p), p.settings, p.plausible() ? p.cmPer360() : std::nullopt, tip, p.usesController() ? controllerText(p) : QString());
    }

    // Keep the selected player; the first time, pick the pro who turns most like you.
    int current = -1;
    for (int r = 0; r < m_table->rowCount() && !m_selected.isEmpty(); ++r)
        if (idAt(r) == m_selected)
            current = r;
    if (current < 0 && !list.isEmpty()) {
        double best = 1e9;
        for (int r = 0; r < m_table->rowCount(); ++r) {
            const double cm = m_table->item(r, ColTravel)->data(TravelRole).toDouble();
            const double off = cm > 0 ? std::abs(cm - myTravel.value_or(cm)) : 1e8;
            if (idAt(r) != kYou && off < best) {
                best = off;
                current = r;
            }
        }
    }
    if (current >= 0) {
        m_table->selectRow(current);
        m_table->setCurrentCell(current, ColPlayer);
    }
    m_filling = false;

    m_header->setSubtitle(QStringLiteral("%1 and %2. Copy one to your presets to change it.")
                              .arg(ui::count(m_ctx.pros().count(profilecat::Pro), QStringLiteral("pro")), ui::count(m_ctx.pros().count(profilecat::Creator), QStringLiteral("content creator"))));
    const bool searching = !m_search->text().trimmed().isEmpty();
    m_empty->setText(searching                       ? QStringLiteral("Nobody found.")
                     : group() == kFavourites        ? QStringLiteral("No favourites yet. Click a star.")
                     : group() == profilecat::Custom ? QStringLiteral("Nobody yet.")
                                                     : QStringLiteral("Nobody here."));
    m_empty->setVisible(list.isEmpty());
    select(current >= 0 ? idAt(current) : QString());
}

void ProSettingsPage::select(const QString &id)
{
    m_selected = id;
    ui::clearLayout(m_detailBody);
    const bool you = id == kYou;
    const ProPlayer *found = you || id.isEmpty() ? nullptr : m_ctx.pros().find(id);
    m_detail->setVisible(you || found);
    if (!you && !found)
        return;
    const ProPlayer p = found ? *found : ProPlayer();
    const SensitivityProfile mine = m_ctx.activeProfile();
    const SensitivityProfile &s = you ? mine : p.settings;
    auto text = [&](const QString &t, const QString &role = QString()) {
        auto *l = ui::label(t, role);
        l->setWordWrap(true);
        m_detailBody->addWidget(l);
        return l;
    };

    auto *title = new QVBoxLayout;
    title->setSpacing(0);
    auto *name = ui::label(you ? QStringLiteral("You") : p.name, QStringLiteral("h2"));
    name->setWordWrap(true);
    title->addWidget(name);
    QStringList about;
    if (you) {
        about << m_ctx.activeProfileName();
    } else {
        about << groupText(p);
        if (!p.country.isEmpty())
            about << p.country;
        else if (!p.region.isEmpty())
            about << p.region;
    }
    auto *sub = ui::label(about.join(QStringLiteral(", ")), QStringLiteral("muted"));
    sub->setWordWrap(true);
    title->addWidget(sub);
    m_detailBody->addLayout(title);

    const auto theirs = you || !p.plausible() ? std::nullopt : p.cmPer360();
    const auto ours = travelOf(mine);
    const QString accent = m_ctx.theme().color(ColorRole::PrimaryAccent).name();
    if (you) {
        text(ours ? QStringLiteral("%1 cm for one full turn").arg(*ours, 0, 'f', 1) : QStringLiteral("Set your mouse DPI on Home to compare."));
    } else if (!p.plausible()) {
        text(QStringLiteral("One of these numbers is probably published wrong."),
             QStringLiteral("warning"));
    } else if (theirs && ours) {
        const double diff = (*theirs / *ours - 1) * 100;
        const QString by = QStringLiteral("<span style=\"color:%1; font-weight:700\">%2% %3</span>").arg(accent).arg(std::abs(diff), 0, 'f', std::abs(diff) < 10 ? 1 : 0)
                               .arg(diff > 0 ? QStringLiteral("further") : QStringLiteral("less"));
        text(std::abs(diff) < 1 ? QStringLiteral("Same as you") : QStringLiteral("Moves the mouse %1 than you").arg(by));
    } else if (p.settings.horizontal && !p.settings.multiplier) {
        text(QStringLiteral("Their multiplier isn't known, so it can feel different."), QStringLiteral("muted"));
    }
    for (const QString &t : {p.description, p.category == profilecat::Creator ? p.notes : QString()})
        if (!t.isEmpty())
            text(t, QStringLiteral("muted"))->setTextFormat(Qt::PlainText);

    // ---- Side by side
    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(0);
    grid->setColumnStretch(0, 1);
    int line = 0;
    auto cells = [&](const QString &a, const QString &b, const QString &c, bool head = false) {
        QList<QLabel *> labels{ui::label(a, head ? QStringLiteral("caption") : QString()), ui::label(b, head ? QStringLiteral("caption") : QStringLiteral("strong"))};
        if (!you)
            labels << ui::label(c, head ? QStringLiteral("caption") : QStringLiteral("muted"));
        for (int i = 0; i < labels.size(); ++i) {
            labels[i]->setContentsMargins(0, head ? 2 : 7, 0, head ? 5 : 7);
            grid->addWidget(labels[i], line, i);
        }
        ++line;
        grid->addWidget(ui::divider(), line++, 0, 1, 3);
    };
    const QFontMetrics fm(font());
    cells(QStringLiteral("Setting"), you ? QStringLiteral("You") : fm.elidedText(p.name, Qt::ElideRight, 84), QStringLiteral("You"), true);
    const QString none = QStringLiteral("?");
    auto number = [&](const std::optional<double> &v) { return v ? ui::num(*v, 1) : none; };
    // The slider, and below it how far one full turn is with that scope.
    auto scopeText = [&](const SensitivityProfile &p, int scope) {
        const auto cm = p.scopeCm(scope);
        return number(p.scopeSlider(scope)) + (cm ? QStringLiteral("\n%1 cm").arg(*cm, 0, 'f', 1) : QString());
    };
    const bool pad = p.usesController();
    if (!pad)
        cells(QStringLiteral("DPI"), s.dpi ? QString::number(*s.dpi) : none, mine.dpi ? QString::number(*mine.dpi) : none);
    if (!pad)
        cells(QStringLiteral("Slider"), sliderText(s), sliderText(mine));
    if (!pad)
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
    if (pad)
        for (const IniValue &v : p.game)
            if (v.key != QLatin1String("ADSGamepadUseSpecific"))
                cells(readableKey(v.key).remove(QStringLiteral(" with a controller")), readableValue(v.key, v.value), QString());
    auto *gridHost = new QWidget;
    auto *gl = new QVBoxLayout(gridHost);
    gl->setContentsMargins(0, 0, 8, 0);
    gl->addLayout(grid);
    auto *scroll = ui::scroll(gridHost);
    const int wanted = gridHost->sizeHint().height() + 2;
    scroll->setMinimumHeight(std::min(wanted, 120));
    scroll->setMaximumHeight(wanted);
    m_detailBody->addWidget(scroll, 1);

    // ---- What you can do with it
    if (!you && !pad && p.game.size() > 0)
        text(QStringLiteral("and %1 more settings").arg(p.game.size()), QStringLiteral("muted"));
    if (you) {
        auto *change = ui::button(QStringLiteral("Make it faster or slower"), QStringLiteral("primary"));
        connect(change, &QPushButton::clicked, this, [this] { m_ctx.loadIntoCalculator(m_ctx.activeProfile(), m_ctx.activeProfileName()); });
        m_detailBody->addWidget(change);
        return;
    }
    auto *use = ui::button(QStringLiteral("Use in my game"), QStringLiteral("primary"));
    use->setEnabled(!p.iniValues().isEmpty());
    connect(use, &QPushButton::clicked, this, [this, p] { applyflow::run(m_ctx, this, p.iniValues(), p.name, QStringLiteral("Use %1's settings").arg(p.name)); });
    m_detailBody->addWidget(use);
    auto *save = ui::button(QStringLiteral("Copy to my presets"));
    connect(save, &QPushButton::clicked, this, [this, p] { copyToPresets(p); });
    m_detailBody->addWidget(save);
    auto *links = new QHBoxLayout;
    links->setSpacing(16);
    auto *source = ui::label(proinfo::source(p), QStringLiteral("caption"));
    source->setTextFormat(Qt::PlainText);
    source->setWordWrap(true);
    links->addWidget(source, 1);
    auto *more = ui::button(QStringLiteral("More"), QStringLiteral("link"));
    connect(more, &QPushButton::clicked, this, [this, p, more] { showContextMenu(p.id, more->mapToGlobal(QPoint(0, more->height() + 4))); });
    links->addWidget(more, 0, Qt::AlignTop);
    m_detailBody->addLayout(links);
}

void ProSettingsPage::copyToPresets(const ProPlayer &p)
{
    Preset preset;
    preset.name = p.name;
    preset.settings = p.settings;
    preset.game = p.game;
    preset.origin = QStringLiteral("pro:") + p.id;
    preset.category = profilecat::label(p.category);
    profileactions::copyToPresets(m_ctx, preset);
}

void ProSettingsPage::importList()
{
    const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Add a saved list"), QString(), QStringLiteral("JSON (*.json)"));
    if (f.isEmpty())
        return;
    QString err;
    const int n = m_ctx.pros().importFile(f, &err);
    if (n <= 0) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not read the list"), err);
        return;
    }
    m_ctx.recordImport(f, QStringLiteral("Players"));
    m_ctx.notify(ToastType::Success, QStringLiteral("%1 added").arg(ui::count(n, QStringLiteral("player"))));
    Q_EMIT m_ctx.prosChanged();
}

void ProSettingsPage::saveList()
{
    const QList<ProPlayer> list = filtered();
    const QString f = QFileDialog::getSaveFileName(this, QStringLiteral("Save this list"), m_ctx.exportDir() + QStringLiteral("/r6studio_players.json"), QStringLiteral("JSON (*.json)"));
    if (f.isEmpty())
        return;
    QString err;
    if (!ProDatabase::exportPlayers(list, f, &err)) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not save"), err);
        return;
    }
    m_ctx.rememberExportDir(f);
    m_ctx.notify(ToastType::Success, QStringLiteral("%1 saved").arg(ui::count(list.size(), QStringLiteral("player"))), QDir::toNativeSeparators(f));
}

void ProSettingsPage::openPlayer(const QString &id)
{
    const ProPlayer *p = m_ctx.pros().find(id);
    if (!p)
        return;
    const ProPlayer copy = *p;
    QTimer::singleShot(0, this, [this, copy] {
        PlayerDetailDialog d(m_ctx, copy, this);
        const int r = d.exec();
        if (r == PlayerDetailDialog::EditRequested)
            editProfile(copy.id);
        else if (r == PlayerDetailDialog::DeleteRequested)
            deleteProfile(copy.id);
    });
}

void ProSettingsPage::showContextMenu(const QString &id, const QPoint &pos)
{
    const ProPlayer *pp = m_ctx.pros().find(id);
    if (!pp)
        return;
    const ProPlayer p = *pp;
    QMenu menu(this);
    menu.addAction(QStringLiteral("See everything"), this, [this, id] { openPlayer(id); });
    if (p.settings.horizontal)
        menu.addAction(QStringLiteral("Try it in Sensitivity"), this, [this, p] { m_ctx.loadIntoCalculator(p.settings, p.name); });
    menu.addAction(QStringLiteral("Copy to my presets"), this, [this, p] { copyToPresets(p); });
    menu.addAction(m_ctx.isFavoritePro(id) ? QStringLiteral("Remove from favourites") : QStringLiteral("Add to favourites"), this,
                   [this, id] { m_ctx.setFavoritePro(id, !m_ctx.isFavoritePro(id)); });
    if (!p.sourceUrl.isEmpty())
        menu.addAction(QStringLiteral("Open the source"), this, [url = p.sourceUrl] { QDesktopServices::openUrl(QUrl(url)); });
    if (p.canEdit()) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Edit..."), this, [this, id] { editProfile(id); });
        menu.addAction(QStringLiteral("Delete..."), this, [this, id] { deleteProfile(id); });
    }
    menu.exec(pos);
}

void ProSettingsPage::addProfileFromFile()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Add a player"), QString(), kProfileFilter);
    if (file.isEmpty())
        return;
    QString err;
    const QList<ProPlayer> parsed = ProDatabase::parseProfileFile(file, profilecat::Custom, &err);
    if (parsed.isEmpty()) {
        dialogs::message(this, QStringLiteral("No settings found"), err, QStringLiteral("warning"));
        return;
    }
    const ProPlayer &found = parsed.first();
    R6Dialog d(this, QStringLiteral("Add a player"));
    d.resize(460, 280);
    auto *name = new QLineEdit(found.name);
    auto *dpi = new QSpinBox;
    dpi->setRange(0, 64000);
    dpi->setSingleStep(50);
    dpi->setSpecialValueText(QStringLiteral("Unknown"));
    dpi->setValue(found.settings.dpi.value_or(0));
    d.body()->addWidget(ui::field(QStringLiteral("Name"), name));
    d.body()->addWidget(ui::field(QStringLiteral("Mouse DPI"), dpi, QStringLiteral("Not in the file")));
    d.body()->addStretch();
    d.addCancel();
    auto *ok = d.addButton(QStringLiteral("Add"), QStringLiteral("primary"));
    QObject::connect(ok, &QPushButton::clicked, &d, [&] {
        if (name->text().trimmed().isEmpty())
            ui::setProp(name, "invalid", true);
        else
            d.accept();
    });
    if (d.exec() != QDialog::Accepted)
        return;
    const auto added = m_ctx.pros().addProfileFromFile(file, profilecat::Custom, name->text(), found.description,
                                                       dpi->value() > 0 ? std::optional<int>(dpi->value()) : std::nullopt,
                                                       Paths::userProfilesDir(QStringLiteral("players")), &err);
    if (!added) {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not add the player"), err);
        return;
    }
    m_ctx.recordImport(file, QStringLiteral("Profile"));
    m_ctx.notify(ToastType::Success, QStringLiteral("%1 added").arg(added->name));
    m_show->setCurrent(int(m_groups.indexOf(profilecat::Custom)));
    Q_EMIT m_ctx.prosChanged();
}

void ProSettingsPage::addCustomProfile()
{
    ProPlayer blank;
    blank.category = profilecat::Custom;
    CommunityPlayerDialog d(blank, this);
    if (d.exec() != QDialog::Accepted)
        return;
    QString err;
    if (m_ctx.pros().addOrUpdateCommunity(d.player(), &err)) {
        m_ctx.notify(ToastType::Success, QStringLiteral("%1 added").arg(d.player().name));
        Q_EMIT m_ctx.prosChanged();
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not save"), err);
    }
}

void ProSettingsPage::editProfile(const QString &id)
{
    const ProPlayer *pp = m_ctx.pros().find(id);
    if (!pp)
        return;
    const ProPlayer p = *pp;
    if (!p.canEdit()) // other people's settings are read-only
        return;
    QString err;
    if (p.userAdded) {
        CommunityPlayerDialog d(p, this);
        if (d.exec() != QDialog::Accepted)
            return;
        if (!m_ctx.pros().addOrUpdateCommunity(d.player(), &err)) {
            m_ctx.notify(ToastType::Error, QStringLiteral("Could not save"), err);
            return;
        }
    } else {
        // From a file: the edit is stored separately, the file is never changed.
        R6Dialog d(this, QStringLiteral("Edit %1").arg(p.name));
        d.resize(520, 420);
        auto *name = new QLineEdit(p.name);
        auto *desc = new QPlainTextEdit(p.description);
        desc->setMaximumHeight(90);
        auto *dpi = new QSpinBox;
        dpi->setRange(0, 64000);
        dpi->setSingleStep(50);
        dpi->setSpecialValueText(QStringLiteral("Unknown"));
        dpi->setValue(p.settings.dpi.value_or(0));
        d.body()->addWidget(ui::field(QStringLiteral("Name"), name));
        d.body()->addWidget(ui::field(QStringLiteral("Description"), desc));
        d.body()->addWidget(ui::field(QStringLiteral("Mouse DPI"), dpi));
        d.body()->addStretch();
        d.addCancel();
        auto *ok = d.addButton(QStringLiteral("Save"), QStringLiteral("primary"), QStringLiteral("save"));
        QObject::connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
        if (d.exec() != QDialog::Accepted)
            return;
        ProfileOverride o{name->text().trimmed(), desc->toPlainText().trimmed(), dpi->value() > 0 ? std::optional<int>(dpi->value()) : std::nullopt};
        if (!m_ctx.pros().setOverride(id, o, &err)) {
            m_ctx.notify(ToastType::Error, QStringLiteral("Could not save"), err);
            return;
        }
    }
    m_ctx.notify(ToastType::Success, QStringLiteral("Saved"));
    Q_EMIT m_ctx.prosChanged();
}

void ProSettingsPage::deleteProfile(const QString &id)
{
    const ProPlayer *pp = m_ctx.pros().find(id);
    if (!pp)
        return;
    const ProPlayer p = *pp;
    if (!p.canEdit())
        return;
    if (!dialogs::confirm(this, QStringLiteral("Delete %1?").arg(p.name), QStringLiteral("It can't be brought back."), QStringLiteral("Delete"), true))
        return;
    QString err;
    const bool ok = p.userAdded ? m_ctx.pros().removeCommunity(id, &err) : m_ctx.pros().removeProfileFile(id, &err);
    if (ok) {
        m_ctx.notify(ToastType::Success, QStringLiteral("Deleted"), p.name);
        Q_EMIT m_ctx.prosChanged();
    } else {
        m_ctx.notify(ToastType::Error, QStringLiteral("Could not delete"), err);
    }
}

} // namespace r6
