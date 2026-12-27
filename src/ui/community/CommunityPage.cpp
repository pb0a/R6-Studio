#include "ui/community/CommunityPage.h"

#include "app/AppContext.h"
#include "core/ini/IniDiff.h"
#include "core/ini/IniDocument.h"
#include "core/ini/IniValidator.h"
#include "core/utilities/FileUtil.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/widgets/Widgets.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace r6 {

using online::ApiResult;
namespace rules = online::rules;

CommunityPage::CommunityPage(AppContext &ctx, QWidget *parent)
    : FeedPage(ctx, Client::Kind::Settings,
               {QStringLiteral("Community"), QStringLiteral("Settings other players shared."), QStringLiteral("Share yours"), QStringLiteral("Search by username"),
                QStringLiteral("Nothing here yet. Be the first to share.")},
               parent)
{
}

QWidget *CommunityPage::makeCard(const QJsonObject &post)
{
    const QString id = post.value(QStringLiteral("id")).toString();
    const QString username = post.value(QStringLiteral("username")).toString().left(rules::kNameMax);
    auto *card = ui::card();
    auto *l = new QVBoxLayout(card);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(8);
    auto *top = new QHBoxLayout;
    top->addWidget(text(username, QStringLiteral("h3")), 1);
    top->addWidget(moreButton(id, {{QStringLiteral("Save the file"), [this, id, username] { saveFile(id, username); }}}));
    l->addLayout(top);
    const int uses = post.value(QStringLiteral("uses")).toInt();
    QString line = timeAgo(post.value(QStringLiteral("createdAt")).toString());
    if (uses > 0)
        line += QStringLiteral(", used %1").arg(ui::count(uses, QStringLiteral("time")));
    l->addWidget(text(line, QStringLiteral("muted")));
    if (const QString note = post.value(QStringLiteral("text")).toString().left(rules::kNoteMax); !note.isEmpty()) {
        auto *t = text(note);
        t->setWordWrap(true);
        l->addWidget(t);
    }

    const QJsonObject s = post.value(QStringLiteral("settings")).toObject();
    auto number = [&s](const char *key, int decimals) {
        const QJsonValue v = s.value(QLatin1String(key));
        return v.isDouble() ? ui::num(v.toDouble(), decimals) : QString();
    };
    auto row = [l](const QString &name, const QString &value) {
        if (value.isEmpty())
            return;
        auto *r = new QHBoxLayout;
        r->addWidget(ui::label(name, QStringLiteral("muted")), 1);
        r->addWidget(text(value.left(24), QStringLiteral("strong")));
        l->addLayout(r);
    };
    const QString h = number("horizontal", 1), v = number("vertical", 1);
    row(QStringLiteral("Sensitivity"), h == v || v.isEmpty() ? h : QStringLiteral("%1 / %2").arg(h, v));
    row(QStringLiteral("Multiplier"), number("multiplier", 6));
    row(QStringLiteral("DPI"), number("dpi", 0));
    row(QStringLiteral("FOV"), number("fov", 0));
    row(QStringLiteral("Resolution"), s.value(QStringLiteral("resolution")).toString().replace(QLatin1Char('x'), QStringLiteral(" x ")));
    l->addStretch();

    auto *actions = new QHBoxLayout;
    actions->setSpacing(14);
    auto *use = ui::button(QStringLiteral("Use in my game"));
    auto *copy = ui::button(QStringLiteral("Copy to my presets"), QStringLiteral("link"));
    actions->addWidget(use);
    actions->addWidget(copy);
    actions->addStretch();
    l->addLayout(actions);
    connect(use, &QPushButton::clicked, this, [this, id, username] {
        withFile(id, [this, username](const IniDocument &doc) { applyflow::run(m_ctx, this, IniDiff::valuesOf(doc), username, QStringLiteral("Use %1's settings").arg(username)); });
    });
    connect(copy, &QPushButton::clicked, this, [this, id, username, dpi = s.value(QStringLiteral("dpi")).toInt()] {
        withFile(id, [this, id, username, dpi](const IniDocument &doc) {
            profileactions::copyFileToPresets(m_ctx, doc, username, QStringLiteral("community:") + id, QStringLiteral("Community"), dpi);
        });
    });
    return card;
}

void CommunityPage::withFile(const QString &id, std::function<void(const IniDocument &)> use)
{
    m_client.ini(id, [this, use = std::move(use)](const ApiResult &r) {
        // Cleaned and checked here again: nothing is trusted because of where it came from.
        const IniDocument doc = IniDocument::fromBytes(rules::shareableIni(IniDocument::fromText(r.json.value(QStringLiteral("ini")).toString())));
        if (r.ok() && IniValidator::validateImport(doc).looksLikeSiege)
            use(doc);
        else
            m_ctx.notify(ToastType::Error, QStringLiteral("Can't open these settings"), r.ok() ? QStringLiteral("The file is not a Siege settings file.") : r.message);
    });
}

void CommunityPage::saveFile(const QString &id, const QString &username)
{
    withFile(id, [this, username](const IniDocument &doc) {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save the file"),
                                                          QDir(m_ctx.exportDir()).filePath(fileutil::sanitizeFileName(username) + QStringLiteral(".ini")), QStringLiteral("Settings file (*.ini)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!fileutil::writeAtomic(path, doc.serialize(), &err)) {
            m_ctx.notify(ToastType::Error, QStringLiteral("Not saved"), err);
            return;
        }
        m_ctx.rememberExportDir(path);
        m_ctx.notify(ToastType::Success, QStringLiteral("Saved"), QFileInfo(path).fileName());
    });
}

void CommunityPage::openForm()
{
    R6Dialog d(this, QStringLiteral("Share your settings"), QStringLiteral("Everyone can see and use them. Nobody can change them."));
    d.setObjectName(QStringLiteral("shareSettings"));
    d.resize(520, 0);
    auto *name = new QLineEdit(m_client.username());
    name->setObjectName(QStringLiteral("username"));
    name->setMaxLength(rules::kNameMax);
    auto *file = new ui::DropZone(QStringLiteral("Drop your GameSettings.ini here"), QStringLiteral("or click to find it"), {QStringLiteral("ini")});
    const auto own = m_ctx.primaryTarget();
    auto *useMine = ui::button(QStringLiteral("Use mine"));
    useMine->setVisible(own.has_value());
    file->makeStrip({useMine});
    auto *dpi = new QLineEdit(m_ctx.mouseDpi() ? QString::number(*m_ctx.mouseDpi()) : QString());
    dpi->setPlaceholderText(QStringLiteral("Optional"));
    dpi->setValidator(new QIntValidator(0, 64000, dpi));
    auto *note = new QLineEdit;
    note->setPlaceholderText(QStringLiteral("Optional"));
    note->setMaxLength(rules::kNoteMax);
    auto *status = ui::notice(QString(), QStringLiteral("error"));
    status->setTextFormat(Qt::PlainText);
    status->hide();
    d.body()->addWidget(ui::field(QStringLiteral("Username"), name));
    d.body()->addWidget(ui::field(QStringLiteral("Settings file"), file));
    d.body()->addWidget(ui::field(QStringLiteral("Mouse DPI"), dpi));
    d.body()->addWidget(ui::field(QStringLiteral("Say something about it"), note));
    d.body()->addWidget(status);
    d.body()->addStretch();
    d.addCancel();
    auto *go = d.addButton(QStringLiteral("Share"), QStringLiteral("primary"));
    auto fail = [status](const QString &msg) {
        ui::setNotice(status, msg, QStringLiteral("error"));
        status->show();
    };

    QByteArray ini;
    auto pick = [&](const QString &path) {
        QString err;
        const auto doc = IniDocument::load(path, &err);
        const QByteArray clean = doc && IniValidator::validateImport(*doc).looksLikeSiege ? rules::shareableIni(*doc) : QByteArray();
        if (clean.isEmpty())
            return fail(err.isEmpty() ? QStringLiteral("That is not a Siege settings file.") : err);
        ini = clean;
        status->hide();
        file->setTexts(QFileInfo(path).fileName(), QStringLiteral("Ready to share"));
    };
    connect(file, &ui::DropZone::fileDropped, &d, pick);
    connect(file, &ui::DropZone::rejected, &d, fail);
    connect(useMine, &QPushButton::clicked, &d, [&] { pick(own->filePath); });
    connect(go, &QPushButton::clicked, &d, [&] {
        if (const QString p = rules::nameProblem(name->text()); !p.isEmpty())
            return fail(p);
        if (ini.isEmpty())
            return fail(QStringLiteral("Add your settings file first."));
        const int dots = dpi->text().toInt();
        if (!dpi->text().isEmpty() && dots < 50)
            return fail(QStringLiteral("That DPI is not possible."));
        go->setEnabled(false);
        d.setBusy(true); // once sent it cannot be recalled; requests time out by themselves
        m_client.post(Client::Kind::Settings,
                      {{QStringLiteral("username"), name->text().simplified()},
                       {QStringLiteral("text"), note->text().trimmed()},
                       {QStringLiteral("dpi"), dots ? QJsonValue(dots) : QJsonValue()},
                       {QStringLiteral("ini"), QString::fromLatin1(ini)}},
                      [&](const ApiResult &r) {
                          d.setBusy(false);
                          go->setEnabled(true);
                          if (r.ok())
                              d.accept();
                          else
                              fail(r.message);
                      });
    });
    if (d.exec() == QDialog::Accepted) {
        m_ctx.notify(ToastType::Success, QStringLiteral("Shared"));
        showNewest();
    }
}

} // namespace r6
