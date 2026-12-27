#pragma once

#include "core/online/OnlineSession.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>

namespace r6::online {

/// The names of Siege accounts. Siege names each settings folder after the account's Ubisoft id; the
/// maker's own site knows the name that goes with it.
///
/// Names are looked up once and kept in account-names.json. Only an account that was never looked up
/// starts a new search, and then all of them are asked again, which also picks up changed names.
/// The site may answer with an old name first and only then find the new one, so a search is followed
/// by one more, half a minute later or at the next start.
/// Accounts the site had no name for are tried again after a week. Without a connection nothing changes.
class AccountNames : public QObject
{
    Q_OBJECT
public:
    /// `folder`: where the names are kept.
    AccountNames(OnlineSession &session, const QUrl &server, const QString &folder, QObject *parent = nullptr);

    /// Empty if not known.
    QString name(const QString &accountId) const { return m_names.value(accountId.toLower()); }
    /// Asks for names if needed. Anything that isn't an account id is skipped.
    void lookUp(const QStringList &accountIds);

    /// Asks for nothing more until the next lookUp().
    void stop();
    void setCheckAgainDelay(int ms) { m_again->setInterval(ms); } ///< tests

    /// The name as it can be shown; empty if it doesn't look like one.
    static QString cleanName(const QString &name);

Q_SIGNALS:
    /// `before`: what the accounts with a new name were called until now (empty = no name), by id.
    void found(const QHash<QString, QString> &before);

private:
    void askNext();
    void save() const;

    OnlineSession &m_session;
    QUrl m_server;
    QString m_file;
    QHash<QString, QString> m_names; ///< by id; an empty name means: asked, and the site had none
    QDateTime m_lastSearch;
    QStringList m_toAsk;
    QStringList m_later; ///< asked for while a search was running
    QStringList m_all;   ///< what the running or last search was about
    bool m_checkAgain = false; ///< the last full search still needs its second look
    bool m_busy = false;
    int m_run = 0; ///< answers to a stopped search are dropped
    QTimer *m_again;
};

} // namespace r6::online
