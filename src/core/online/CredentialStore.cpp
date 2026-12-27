#include "core/online/CredentialStore.h"

#include <QUrl>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

namespace r6::online {

CredentialStore::CredentialStore(QString target) : m_target(std::move(target)) {}

QString CredentialStore::targetFor(const QString &serverOrigin, const QString &ns)
{
    const QUrl u(serverOrigin);
    const QString host = u.port() > 0 ? QStringLiteral("%1:%2").arg(u.host()).arg(u.port()) : u.host();
    return QStringLiteral("%1/%2").arg(ns, host);
}

#ifdef Q_OS_WIN
std::optional<QByteArray> CredentialStore::read() const
{
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(reinterpret_cast<LPCWSTR>(m_target.utf16()), CRED_TYPE_GENERIC, 0, &cred))
        return std::nullopt;
    QByteArray out(reinterpret_cast<const char *>(cred->CredentialBlob), static_cast<int>(cred->CredentialBlobSize));
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return out;
}

bool CredentialStore::write(const QByteArray &secret, QString *error) const
{
    if (secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        if (error) *error = QStringLiteral("Sign-in data is too large to store.");
        return false;
    }
    const std::wstring target = m_target.toStdWString();
    static const wchar_t user[] = L"R6 STUDIO";
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(secret.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(secret.constData()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE; // this PC only, never roamed
    cred.UserName = const_cast<LPWSTR>(user);
    if (!CredWriteW(&cred, 0)) {
        if (error) *error = QStringLiteral("Windows Credential Manager refused to save the sign-in (error %1).").arg(GetLastError());
        return false;
    }
    return true;
}

bool CredentialStore::remove() const
{
    return CredDeleteW(reinterpret_cast<LPCWSTR>(m_target.utf16()), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
#else
// Other platforms: no secure store wired up, so the app simply does not remember sign-ins.
std::optional<QByteArray> CredentialStore::read() const { return std::nullopt; }
bool CredentialStore::write(const QByteArray &, QString *error) const
{
    if (error) *error = QStringLiteral("Remembering sign-ins is only supported on Windows.");
    return false;
}
bool CredentialStore::remove() const { return true; }
#endif

} // namespace r6::online
