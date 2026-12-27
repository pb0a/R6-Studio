#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace r6::online {

/// Stores the desktop sign-in (refresh token + cached profile) in Windows Credential Manager,
/// encrypted by Windows for the current Windows user and never roamed to other PCs.
/// Nothing is written to R6 STUDIO's own files. Access tokens are kept in memory only.
class CredentialStore
{
public:
    /// One entry per server, e.g. "R6 STUDIO/online/api.example.com".
    explicit CredentialStore(QString target);

    std::optional<QByteArray> read() const;
    bool write(const QByteArray &secret, QString *error = nullptr) const;
    bool remove() const;
    QString target() const { return m_target; }

    static QString targetFor(const QString &serverOrigin, const QString &ns = QStringLiteral("R6 STUDIO/online"));

private:
    QString m_target;
};

} // namespace r6::online
