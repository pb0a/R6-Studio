#include "ui/dialogs/PlayerDetailDialog.h"

#include "app/AppContext.h"
#include "core/ini/IniDocument.h"
#include "core/presets/PresetImporter.h"
#include "core/sensitivity/SensitivityMath.h"
#include "core/utilities/FileUtil.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/PresetEditorDialog.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/Widgets.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QScrollArea>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace r6 {

QString proinfo::source(const ProPlayer &p)
{
    if (p.canEdit())
        return QStringLiteral("Added by you");
    if (p.category == profilecat::Recommended)
        return QStringLiteral("Picked by R6 Studio");
    QString when;
    if (p.asOf.size() == 7)
        when = QDate::fromString(p.asOf + QStringLiteral("-01"), Qt::ISODate).toString(QStringLiteral("MMM yyyy"));
    else if (!p.asOf.isEmpty())
        when = QDate::fromString(p.asOf, Qt::ISODate).toString(QStringLiteral("d MMM yyyy"));
    else if (p.lastVerified.isValid())
        when = p.lastVerified.toString(QStringLiteral("d MMM yyyy"));
    return QStringLiteral("%1, %2").arg(p.sourceName.isEmpty() ? QStringLiteral("Unknown source") : p.sourceName.section(QStringLiteral(" - "), 0, 0), when.isEmpty() ? QStringLiteral("date unknown") : when);
}

// ------------------------------------------------------------------ actions

namespace profileactions {

void copy(AppContext &ctx, const SensitivityProfile &p, const QString &title)
{
    const bool ini = ctx.settings().copyFormat != QLatin1String("text");
    QApplication::clipboard()->setText(ini ? p.toIniSnippet(title) : p.toReadableText(title));
    ctx.notify(ToastType::Success, QStringLiteral("Copied"),
               QString());
}

void exportPreset(AppContext &ctx, QWidget *parent, const Preset &p)
{
    const QString preferred = ctx.settings().exportFormat;
    const QString ext = preferred == QLatin1String("ini") || preferred == QLatin1String("txt") ? preferred : QStringLiteral("r6preset");
    const QString suggested = ctx.exportDir() + QLatin1Char('/') + fileutil::sanitizeFileName(p.name) + QLatin1Char('.') + ext;
    const QString file = QFileDialog::getSaveFileName(parent, QStringLiteral("Export preset"), suggested,
                                                      QStringLiteral("R6 Studio preset (*.r6preset);;JSON (*.json);;Lines for GameSettings.ini (*.ini);;Text (*.txt)"));
    if (file.isEmpty())
        return;
    const QString suffix = QFileInfo(file).suffix().toLower();
    QString err;
    const bool ok = suffix == QLatin1String("ini")   ? fileutil::writeAtomic(file, p.settings.toIniSnippet(p.name).toUtf8(), &err)
                    : suffix == QLatin1String("txt") ? fileutil::writeAtomic(file, p.settings.toReadableText(p.name).toUtf8(), &err)
                                                     : PresetStore::exportPresets({p}, file, &err);
    if (ok) {
        ctx.rememberExportDir(file);
        ctx.notify(ToastType::Success, QStringLiteral("Exported"), QDir::toNativeSeparators(file));
    } else {
        ctx.notify(ToastType::Error, QStringLiteral("Could not export"), err);
    }
}

void copyToPresets(AppContext &ctx, Preset p)
{
    p.name = ctx.presets().uniqueName(p.name);
    const Preset saved = ctx.presets().add(p);
    ctx.presetsEdited();
    ctx.notify(ToastType::Success, QStringLiteral("Copied to your presets"), QStringLiteral("Change \"%1\" on the Presets tab.").arg(saved.name));
}

void copyFileToPresets(AppContext &ctx, const IniDocument &doc, const QString &name, const QString &origin, const QString &category, int dpi)
{
    const PresetImportResult r = PresetImporter::fromIni(doc, name);
    if (!r.ok()) {
        ctx.notify(ToastType::Error, QStringLiteral("Could not copy it"), r.error);
        return;
    }
    Preset p = r.presets.first();
    p.origin = origin;
    p.category = category;
    if (dpi >= 50) // the file cannot hold it
        p.settings.dpi = dpi;
    copyToPresets(ctx, p);
}

void saveAsPreset(AppContext &ctx, QWidget *parent, const SensitivityProfile &p, const QString &name, const QString &origin,
                  const QString &category, const QString &description)
{
    Preset preset;
    preset.name = ctx.presets().uniqueName(name);
    preset.settings = p;
    preset.origin = origin;
    preset.category = category;
    preset.description = description;
    PresetEditorDialog dlg(ctx, preset, PresetEditorDialog::Mode::Create, parent);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const Preset saved = ctx.presets().add(dlg.preset());
    ctx.presetsEdited();
    ctx.notify(ToastType::Success, QStringLiteral("Preset saved"), saved.name);
}

void applyToIni(AppContext &ctx, QWidget *parent, const SensitivityProfile &p, const QString &label)
{
    const QList<IniValue> values = p.toIniValues(true);
    if (values.isEmpty()) {
        dialogs::message(parent, QStringLiteral("Nothing to use"),
                         QStringLiteral("There is no slider, multiplier or scope setting in it."), QStringLiteral("warning"));
        return;
    }
    applyflow::run(ctx, parent, values, label, QStringLiteral("Use this sensitivity"));
}

} // namespace profileactions

// ------------------------------------------------------------------ PlayerDetailDialog

namespace {

QString detailSubtitle(const ProPlayer &p)
{
    QStringList parts;
    if (!p.team.isEmpty())
        parts << p.team;
    else
        parts << (p.category == profilecat::Pro ? QStringLiteral("Team unknown") : profilecat::label(p.category));
    parts << (p.country.isEmpty() ? p.region : p.country);
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

std::optional<double> travelOf(const SensitivityProfile &p)
{
    if (!p.dpi || !p.horizontal || *p.horizontal <= 0)
        return std::nullopt;
    return sens::cmPer360(*p.dpi, *p.horizontal, p.multiplierOrDefault());
}

/// Every setting of two sets of values next to each other, with what is different.
QTableWidget *sideBySide(const SensitivityProfile &a, const QString &aName, const SensitivityProfile &b, const QString &bName)
{
    auto *table = new QTableWidget(0, 4);
    ui::styleTable(table);
    table->setHorizontalHeaderLabels({QStringLiteral("Setting"), aName, bName, QStringLiteral("Difference")});
    table->verticalHeader()->setDefaultSectionSize(36);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    auto *tm = ThemeManager::instance();
    const QColor soft = tm->color(ColorRole::TextSecondary);
    auto addTexts = [&](const QString &name, const QString &va, const QString &vb, const QString &diff, bool different) {
        const int r = table->rowCount();
        table->insertRow(r);
        const QString cells[] = {name, va, vb, diff};
        for (int c = 0; c < 4; ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (c == 3 || cells[c] == QStringLiteral("Unknown"))
                item->setForeground(c == 3 && different ? tm->color(ColorRole::PrimaryAccent) : soft);
            table->setItem(r, c, item);
        }
    };
    auto addRow = [&](const QString &name, std::optional<double> va, std::optional<double> vb, int prec, bool percent, const QString &unit = QString()) {
        auto text = [&](const std::optional<double> &v) { return v ? ui::num(*v, prec) + unit : QStringLiteral("Unknown"); };
        QString diff;
        const bool different = va && vb && std::abs(*va - *vb) > 1e-9;
        if (va && vb)
            diff = !different               ? QStringLiteral("Same")
                   : percent && *va != 0    ? ui::pct((*vb / *va - 1.0) * 100.0)
                                            : (*vb > *va ? QStringLiteral("+") : QString()) + ui::num(*vb - *va, prec);
        addTexts(name, text(va), text(vb), diff, different);
    };
    auto whole = [](const std::optional<int> &v) { return v ? std::optional<double>(*v) : std::nullopt; };
    addRow(QStringLiteral("One full turn"), travelOf(a), travelOf(b), 1, true, QStringLiteral(" cm"));
    addRow(QStringLiteral("DPI"), whole(a.dpi), whole(b.dpi), 0, true);
    addRow(QStringLiteral("Horizontal slider"), a.horizontal, b.horizontal, 1, false);
    addRow(QStringLiteral("Vertical slider"), a.vertical, b.vertical, 1, false);
    addRow(QStringLiteral("Multiplier"), a.multiplier, b.multiplier, 6, false);
    addRow(QStringLiteral("Field of view"), a.fov, b.fov, 0, false);
    if (!a.aspectRatio.isEmpty() || !b.aspectRatio.isEmpty()) {
        const bool both = !a.aspectRatio.isEmpty() && !b.aspectRatio.isEmpty(), same = a.aspectRatio == b.aspectRatio;
        auto text = [](const QString &v) { return v.isEmpty() ? QStringLiteral("Unknown") : v; };
        addTexts(QStringLiteral("Aspect ratio"), text(a.aspectRatio), text(b.aspectRatio), !both ? QString() : same ? QStringLiteral("Same") : QStringLiteral("Different"), both && !same);
    }
    if (a.adsGlobal || b.adsGlobal)
        addRow(QStringLiteral("Every scope"), a.adsGlobal, b.adsGlobal, 0, false);
    for (int i = 0; i < kScopeCount; ++i)
        if (a.adsScopes[i] || b.adsScopes[i])
            addRow(QStringLiteral("%1 scope").arg(QString::fromLatin1(scopes()[i].label)), a.adsScopes[i], b.adsScopes[i], 1, false);
    for (int i = 0; i < kScopeCount; ++i)
        if (const auto ca = a.scopeCm(i), cb = b.scopeCm(i); ca || cb)
            addRow(QStringLiteral("Full turn with %1").arg(QString::fromLatin1(scopes()[i].label)), ca, cb, 1, true, QStringLiteral(" cm"));
    return table;
}

/// "Beaulo moves the mouse 24% further than you for one full turn." Empty when either distance is unknown.
QString travelSentence(const SensitivityProfile &mine, const SensitivityProfile &theirs, const QString &theirName, const QString &myName)
{
    const auto a = travelOf(mine), b = travelOf(theirs);
    if (!a || !b)
        return QString();
    const double diff = (*b / *a - 1) * 100;
    if (std::abs(diff) < 0.5)
        return QStringLiteral("Both move the mouse equally far.");
    return QStringLiteral("%1 moves the mouse %2% %3 than %4.")
        .arg(theirName).arg(std::abs(diff), 0, 'f', std::abs(diff) < 10 ? 1 : 0).arg(diff > 0 ? QStringLiteral("further") : QStringLiteral("less"), myName);
}

} // namespace

PlayerDetailDialog::PlayerDetailDialog(AppContext &ctx, const ProPlayer &player, QWidget *parent)
    : R6Dialog(parent, player.name, detailSubtitle(player)), m_ctx(ctx), m_player(player)
{
    resize(760, 700);
    const SensitivityProfile &s = player.settings;
    auto addText = [this](const QString &text, const QString &role = QString()) {
        auto *l = ui::label(text, role);
        l->setTextFormat(Qt::PlainText); // descriptions and notes can come from other people
        l->setWordWrap(true);
        body()->addWidget(l);
        return l;
    };
    if (!player.description.isEmpty())
        addText(player.description);
    if (!player.plausible())
        body()->addWidget(ui::notice(QStringLiteral("One of these numbers is probably published wrong."), QStringLiteral("warning")));
    body()->addWidget(sideBySide(ctx.activeProfile(), QStringLiteral("You"), s, player.name), 1);

    QStringList extra;
    if (!player.resolution.isEmpty())
        extra << QStringLiteral("plays at %1").arg(player.resolution);
    if (player.pollingRate)
        extra << QStringLiteral("mouse at %1 Hz").arg(*player.pollingRate);
    if (player.windowsSensitivity)
        extra << QStringLiteral("Windows pointer speed %1").arg(*player.windowsSensitivity);
    if (s.adsUseSpecific && !*s.adsUseSpecific)
        extra << QStringLiteral("one slider for all scopes");
    if (!extra.isEmpty()) {
        QString line = extra.join(QStringLiteral(", ")) + QLatin1Char('.');
        line[0] = line[0].toUpper();
        addText(line);
    }

    auto *src = new QHBoxLayout;
    src->setSpacing(18);
    auto *srcText = ui::label(proinfo::source(player), QStringLiteral("muted"));
    srcText->setTextFormat(Qt::PlainText);
    srcText->setWordWrap(true);
    src->addWidget(srcText, 1);
    if (!player.sourceUrl.isEmpty()) {
        auto *open = ui::button(QStringLiteral("Open the source"), QStringLiteral("link"), QString(), player.sourceUrl);
        const QString url = player.sourceUrl;
        connect(open, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(QUrl(url)); });
        src->addWidget(open, 0, Qt::AlignTop);
    }
    body()->addLayout(src);
    if (!player.notes.isEmpty())
        addText(player.notes, QStringLiteral("muted"));

    if (player.usesController())
        for (const IniValue &v : player.game)
            if (v.key != QLatin1String("ADSGamepadUseSpecific"))
                addText(QStringLiteral("%1: %2").arg(readableKey(v.key), readableValue(v.key, v.value)));

    // Actions
    const QString title = QStringLiteral("%1 (%2)").arg(player.name, player.category != profilecat::Pro ? profilecat::label(player.category)
                                                                     : player.team.isEmpty()            ? QStringLiteral("pro")
                                                                                                        : player.team);
    auto *fav = ui::iconButton(ctx.isFavoritePro(player.id) ? QStringLiteral("star-filled") : QStringLiteral("star"),
                               QStringLiteral("Favourite"), QStringLiteral("warning"), 18);
    connect(fav, &QPushButton::clicked, this, [this, fav] {
        const bool now = !m_ctx.isFavoritePro(m_player.id);
        m_ctx.setFavoritePro(m_player.id, now);
        ThemeManager::setIcon(fav, now ? QStringLiteral("star-filled") : QStringLiteral("star"), QStringLiteral("warning"), 18);
    });
    auto *more = ui::button(QStringLiteral("More"), QStringLiteral("link"));
    connect(more, &QPushButton::clicked, this, [this, title, more] {
        QMenu menu(this);
        menu.addAction(QStringLiteral("Copy the values"), this, [this, title] { profileactions::copy(m_ctx, m_player.settings, title); });
        if (m_player.canEdit()) {
            menu.addSeparator();
            menu.addAction(QStringLiteral("Edit..."), this, [this] { done(EditRequested); });
            menu.addAction(QStringLiteral("Delete..."), this, [this] { done(DeleteRequested); });
        }
        menu.exec(more->mapToGlobal(QPoint(0, more->height() + 4)));
    });
    footer()->insertWidget(0, fav);
    footer()->insertWidget(1, more);
    auto *close = addCancel();
    close->setText(QStringLiteral("Close"));
    auto *presetB = addButton(QStringLiteral("Copy to my presets"));
    auto *applyB = addButton(QStringLiteral("Use in my game"), QStringLiteral("primary"));
    applyB->setEnabled(!player.iniValues().isEmpty());
    connect(presetB, &QPushButton::clicked, this, [this] {
        Preset p;
        p.name = m_player.name;
        p.settings = m_player.settings;
        p.game = m_player.game;
        p.origin = QStringLiteral("pro:") + m_player.id;
        p.category = profilecat::label(m_player.category);
        profileactions::copyToPresets(m_ctx, p);
    });
    connect(applyB, &QPushButton::clicked, this, [this] {
        applyflow::run(m_ctx, this, m_player.iniValues(), m_player.name, QStringLiteral("Use %1's settings").arg(m_player.name));
    });
}

// ------------------------------------------------------------------ CompareProfilesDialog

CompareProfilesDialog::CompareProfilesDialog(const SensitivityProfile &a, const QString &aName, const SensitivityProfile &b,
                                             const QString &bName, QWidget *parent)
    : R6Dialog(parent, QStringLiteral("%1 and %2").arg(aName, bName), travelSentence(a, b, bName, aName))
{
    resize(720, 620);
    body()->addWidget(sideBySide(a, aName, b, bName), 1);
    auto *ok = addButton(QStringLiteral("Close"), QStringLiteral("primary"));
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
}

// ------------------------------------------------------------------ CommunityPlayerDialog

CommunityPlayerDialog::CommunityPlayerDialog(const ProPlayer &player, QWidget *parent)
    : R6Dialog(parent, player.name.isEmpty() ? QStringLiteral("Add a player") : QStringLiteral("Edit %1").arg(player.name)), m_player(player)
{
    resize(780, 600);
    auto *content = new QWidget;
    auto *l = new QVBoxLayout(content);
    l->setContentsMargins(0, 0, 8, 0);
    l->setSpacing(12);
    m_name = new QLineEdit(player.name);
    m_description = new QLineEdit(player.description);
    auto *names = new QHBoxLayout;
    names->setSpacing(12);
    names->addWidget(ui::field(QStringLiteral("Name"), m_name), 1);
    names->addWidget(ui::field(QStringLiteral("Note"), m_description), 2);
    l->addLayout(names);
    m_form = new ProfileForm(true);
    m_form->setProfile(player.settings);
    l->addWidget(m_form);
    l->addStretch();
    body()->addWidget(ui::scroll(content), 1);
    addCancel();
    auto *save = addButton(QStringLiteral("Save"), QStringLiteral("primary"));
    connect(save, &QPushButton::clicked, this, [this] {
        if (m_name->text().trimmed().isEmpty()) {
            ui::setProp(m_name, "invalid", true);
            return;
        }
        accept();
    });
}

ProPlayer CommunityPlayerDialog::player() const
{
    ProPlayer p = m_player;
    p.name = m_name->text().trimmed();
    p.category = profilecat::Custom;
    p.description = m_description->text().trimmed();
    p.settings = m_form->profile();
    p.verification = QStringLiteral("community");
    p.lastVerified = QDate::currentDate();
    return p;
}

} // namespace r6
