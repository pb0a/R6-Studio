// r6sign: signs R6 STUDIO update manifests (ECDSA P-256 / SHA-256) on the release PC.
//
// The private key is created inside Windows' key storage (Microsoft Software Key Storage
// Provider) as NON-EXPORTABLE: it never exists as a file, cannot be copied out, and never goes to
// the server. The app only contains the public key.
//
//   r6sign keygen  [--name N] [--protect]       create the signing key (--protect: Windows asks
//                                               for consent / a password every time it is used)
//   r6sign pubkey  [--name N]                   print the public key and key id for the build
//   r6sign list    [--name N]                   print yes or no: does the key exist on this PC?
//   r6sign release --version 1.2.0 --file "R6 STUDIO.exe" --url https://.../R6%20STUDIO.exe
//                  --out stable.r6update [--shown 1.0] [--history earlier.json] [--notes notes.txt] [--channel stable] [--days 180] [--name N]
//   r6sign verify  --in stable.r6update --pubkey <base64>
//   r6sign delete  --name N --yes-delete        remove a key (irreversible; for test keys)
//
// Build: g++ -O2 -std=c++20 -municode -static r6sign.cpp -o r6sign.exe -lncrypt -lbcrypt -lcrypt32
#include <windows.h>
#include <bcrypt.h>
#include <ncrypt.h>
#include <wincrypt.h>

#include <cstdio>
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace {

const wchar_t kDefaultName[] = L"R6 STUDIO Release Signing";
using Bytes = std::vector<unsigned char>;

int die(const std::wstring &msg)
{
    fwprintf(stderr, L"r6sign: %ls\n", msg.c_str());
    return 1;
}

std::string narrow(const std::wstring &w)
{
    if (w.empty())
        return {};
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}

std::string b64(const Bytes &b)
{
    DWORD n = 0;
    CryptBinaryToStringA(b.data(), DWORD(b.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &n);
    std::string s(n, '\0');
    CryptBinaryToStringA(b.data(), DWORD(b.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, s.data(), &n);
    s.resize(n);
    return s;
}

Bytes unb64(const std::string &s)
{
    DWORD n = 0;
    if (!CryptStringToBinaryA(s.c_str(), DWORD(s.size()), CRYPT_STRING_BASE64, nullptr, &n, nullptr, nullptr))
        return {};
    Bytes b(n);
    CryptStringToBinaryA(s.c_str(), DWORD(s.size()), CRYPT_STRING_BASE64, b.data(), &n, nullptr, nullptr);
    b.resize(n);
    return b;
}

std::string hex(const Bytes &b)
{
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (unsigned char c : b)
        s += d[c >> 4], s += d[c & 15];
    return s;
}

Bytes sha256(const unsigned char *data, size_t len)
{
    Bytes out(32);
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data), ULONG(len), out.data(), 32);
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return out;
}

bool readFile(const std::wstring &path, Bytes &out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size;
    GetFileSizeEx(h, &size);
    out.resize(size_t(size.QuadPart));
    DWORD n = 0;
    const bool ok = size.QuadPart < (1LL << 31) && ReadFile(h, out.data(), DWORD(out.size()), &n, nullptr) && n == out.size();
    CloseHandle(h);
    return ok;
}

bool writeFile(const std::wstring &path, const std::string &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    const bool ok = WriteFile(h, data.data(), DWORD(data.size()), &n, nullptr) && n == data.size();
    CloseHandle(h);
    return ok;
}

std::string jsonString(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof buf, "\\u%04x", c);
                o += buf;
            } else {
                o += char(c);
            }
        }
    }
    return o + "\"";
}

std::string isoTime(time_t t)
{
    tm g{};
    gmtime_s(&g, &t);
    char buf[32];
    strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &g);
    return buf;
}

/// Very small extractor for the flat string fields of the envelope.
std::string field(const std::string &json, const std::string &key)
{
    const std::string k = "\"" + key + "\":\"";
    const size_t p = json.find(k);
    if (p == std::string::npos)
        return {};
    const size_t e = json.find('"', p + k.size());
    return e == std::string::npos ? std::string() : json.substr(p + k.size(), e - p - k.size());
}

struct Key
{
    NCRYPT_PROV_HANDLE prov = 0;
    NCRYPT_KEY_HANDLE key = 0;
    ~Key()
    {
        if (key) NCryptFreeObject(key);
        if (prov) NCryptFreeObject(prov);
    }
};

bool openKey(const std::wstring &name, Key &k, std::wstring &err)
{
    if (NCryptOpenStorageProvider(&k.prov, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS) {
        err = L"cannot open the Windows key storage provider";
        return false;
    }
    if (NCryptOpenKey(k.prov, &k.key, name.c_str(), 0, 0) != ERROR_SUCCESS) {
        err = L"no signing key named \"" + name + L"\" on this PC (run: r6sign keygen)";
        return false;
    }
    return true;
}

bool publicKey(NCRYPT_KEY_HANDLE key, Bytes &xy)
{
    DWORD n = 0;
    if (NCryptExportKey(key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, nullptr, 0, &n, 0) != ERROR_SUCCESS)
        return false;
    Bytes blob(n);
    if (NCryptExportKey(key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, blob.data(), n, &n, 0) != ERROR_SUCCESS)
        return false;
    auto *hdr = reinterpret_cast<BCRYPT_ECCKEY_BLOB *>(blob.data());
    if (hdr->dwMagic != BCRYPT_ECDSA_PUBLIC_P256_MAGIC || hdr->cbKey != 32)
        return false;
    xy.assign(blob.begin() + sizeof(BCRYPT_ECCKEY_BLOB), blob.begin() + sizeof(BCRYPT_ECCKEY_BLOB) + 64);
    return true;
}

std::string keyId(const Bytes &xy) { return hex(sha256(xy.data(), xy.size())).substr(0, 16); }

void printPublic(const Bytes &xy)
{
    printf("Public key (not secret; build the app with it):\n  %s\nKey id: %s\n\n", b64(xy).c_str(), keyId(xy).c_str());
    printf("Build:  cmake ... -DR6_UPDATE_PUBLIC_KEYS=%s\n", b64(xy).c_str());
}

bool verifySig(const Bytes &xy, const Bytes &digest, const Bytes &sig)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0)
        return false;
    Bytes blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
    auto *hdr = reinterpret_cast<BCRYPT_ECCKEY_BLOB *>(blob.data());
    hdr->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    hdr->cbKey = 32;
    std::copy(xy.begin(), xy.end(), blob.begin() + sizeof(BCRYPT_ECCKEY_BLOB));
    BCRYPT_KEY_HANDLE key = nullptr;
    bool ok = BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob.data(), ULONG(blob.size()), 0) == 0 &&
              BCryptVerifySignature(key, nullptr, const_cast<PUCHAR>(digest.data()), 32, const_cast<PUCHAR>(sig.data()), ULONG(sig.size()), 0) == 0;
    if (key) BCryptDestroyKey(key);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool validVersion(const std::wstring &v)
{
    int parts = 0, digits = 0;
    for (wchar_t c : v) {
        if (c == L'.') {
            if (!digits) return false;
            ++parts, digits = 0;
        } else if (c >= L'0' && c <= L'9') {
            if (++digits > 5) return false;
        } else {
            return false;
        }
    }
    return parts == 2 && digits > 0;
}

bool allowedUrl(const std::wstring &u)
{
    auto starts = [&](const wchar_t *p) { return u.rfind(p, 0) == 0; };
    if (u.find_first_of(L" \"<>\\") != std::wstring::npos)
        return false;
    return starts(L"https://") || starts(L"http://localhost:") || starts(L"http://localhost/") || starts(L"http://127.0.0.1:");
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2)
        return die(L"usage: r6sign keygen|pubkey|release|verify|delete [options] (see the comment at the top of r6sign.cpp)");
    const std::wstring cmd = argv[1];
    std::map<std::wstring, std::wstring> opt;
    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a.rfind(L"--", 0) != 0)
            return die(L"unexpected argument: " + a);
        if (a == L"--protect" || a == L"--yes-delete")
            opt[a] = L"1";
        else if (i + 1 < argc)
            opt[a] = argv[++i];
        else
            return die(L"missing value for " + a);
    }
    const std::wstring name = opt.count(L"--name") ? opt[L"--name"] : kDefaultName;
    std::wstring err;

    if (cmd == L"keygen") {
        Key k;
        if (NCryptOpenStorageProvider(&k.prov, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS)
            return die(L"cannot open the Windows key storage provider");
        NCRYPT_KEY_HANDLE existing = 0;
        if (NCryptOpenKey(k.prov, &existing, name.c_str(), 0, 0) == ERROR_SUCCESS) {
            NCryptFreeObject(existing);
            return die(L"a key named \"" + name + L"\" already exists; refusing to replace it (r6sign pubkey prints it)");
        }
        if (NCryptCreatePersistedKey(k.prov, &k.key, BCRYPT_ECDSA_P256_ALGORITHM, name.c_str(), 0, 0) != ERROR_SUCCESS)
            return die(L"could not create the key");
        // No export policy is set, so Windows never lets the private key out.
        if (opt.count(L"--protect")) {
            NCRYPT_UI_POLICY ui{};
            ui.dwVersion = 1;
            ui.dwFlags = NCRYPT_UI_PROTECT_KEY_FLAG;
            ui.pszDescription = L"R6 STUDIO release signing";
            NCryptSetProperty(k.key, NCRYPT_UI_POLICY_PROPERTY, reinterpret_cast<PBYTE>(&ui), sizeof(ui), NCRYPT_PERSIST_FLAG);
        }
        if (NCryptFinalizeKey(k.key, 0) != ERROR_SUCCESS)
            return die(L"could not finalise the key");
        // Prove the private key cannot be exported.
        DWORD probe = 0;
        if (NCryptExportKey(k.key, 0, BCRYPT_ECCPRIVATE_BLOB, nullptr, nullptr, 0, &probe, 0) == ERROR_SUCCESS) {
            NCryptDeleteKey(k.key, 0);
            k.key = 0;
            return die(L"Windows would allow exporting the private key; the key was deleted. Check the key storage policy.");
        }
        Bytes xy;
        if (!publicKey(k.key, xy))
            return die(L"could not read the public key");
        printf("Created non-exportable signing key \"%s\" in Windows key storage for this Windows user.\n\n", narrow(name).c_str());
        printPublic(xy);
        printf("\nKeep this PC and Windows account safe: anyone who can sign in as you here can sign updates.\n");
        return 0;
    }

    if (cmd == L"list") {
        Key k;
        printf(openKey(name, k, err) ? "yes\n" : "no\n");
        return 0;
    }

    if (cmd == L"pubkey") {
        Key k;
        Bytes xy;
        if (!openKey(name, k, err))
            return die(err);
        if (!publicKey(k.key, xy))
            return die(L"could not read the public key");
        printPublic(xy);
        return 0;
    }

    if (cmd == L"delete") {
        if (!opt.count(L"--yes-delete") || !opt.count(L"--name"))
            return die(L"delete needs --name and --yes-delete (a deleted key cannot be recovered)");
        Key k;
        if (!openKey(name, k, err))
            return die(err);
        if (NCryptDeleteKey(k.key, 0) != ERROR_SUCCESS)
            return die(L"could not delete the key");
        k.key = 0; // freed by NCryptDeleteKey
        printf("Deleted key \"%s\".\n", narrow(name).c_str());
        return 0;
    }

    if (cmd == L"release") {
        for (const wchar_t *req : {L"--version", L"--file", L"--url", L"--out"})
            if (!opt.count(req))
                return die(std::wstring(L"release needs ") + req);
        const std::wstring version = opt[L"--version"], url = opt[L"--url"];
        const std::wstring channel = opt.count(L"--channel") ? opt[L"--channel"] : L"stable";
        if (!validVersion(version))
            return die(L"version must look like 1.2.0");
        if (!allowedUrl(url))
            return die(L"the package URL must be https:// (http only for localhost testing)");
        for (wchar_t c : channel)
            if (c < L'a' || c > L'z')
                return die(L"channel: lowercase letters only");
        Bytes pkg;
        if (!readFile(opt[L"--file"], pkg) || pkg.size() < 2 || pkg[0] != 'M' || pkg[1] != 'Z')
            return die(L"cannot read the package, or it is not a Windows executable");
        std::string notes;
        if (opt.count(L"--notes")) {
            Bytes n;
            if (!readFile(opt[L"--notes"], n))
                return die(L"cannot read the notes file");
            notes.assign(n.begin(), n.end());
            if (notes.size() >= 3 && (unsigned char)notes[0] == 0xEF) notes.erase(0, 3); // UTF-8 BOM
            if (notes.size() > 4000) {
                notes.resize(4000);
                while (!notes.empty() && (static_cast<unsigned char>(notes.back()) & 0xC0) == 0x80) notes.pop_back(); // no half
                if (!notes.empty() && static_cast<unsigned char>(notes.back()) >= 0xC0) notes.pop_back();             // characters
            }
        }
        // What people see, and the earlier releases they can go back to (a JSON array).
        const std::string shown = narrow(opt.count(L"--shown") ? opt[L"--shown"] : version);
        std::string history = "[]";
        if (opt.count(L"--history")) {
            Bytes h;
            if (!readFile(opt[L"--history"], h) || h.size() < 2 || h.front() != '[' || h.back() != ']')
                return die(L"cannot read the history file, or it is not a JSON array");
            history.assign(h.begin(), h.end());
        }
        const int days = opt.count(L"--days") ? _wtoi(opt[L"--days"].c_str()) : 180;
        if (days < 1 || days > 730)
            return die(L"--days must be 1..730");
        std::wstring fileName = opt[L"--file"];
        fileName = fileName.substr(fileName.find_last_of(L"\\/") == std::wstring::npos ? 0 : fileName.find_last_of(L"\\/") + 1);
        const time_t now = time(nullptr);
        const std::string manifest = "{\"format\":\"r6studio-update\",\"version\":" + jsonString(narrow(version)) +
                                     ",\"shown\":" + jsonString(shown) + ",\"history\":" + history + ",\"channel\":" + jsonString(narrow(channel)) + ",\"issued\":" + jsonString(isoTime(now)) +
                                     ",\"expires\":" + jsonString(isoTime(now + time_t(days) * 86400)) + ",\"notes\":" + jsonString(notes) +
                                     ",\"package\":{\"url\":" + jsonString(narrow(url)) + ",\"fileName\":" + jsonString(narrow(fileName)) +
                                     ",\"size\":" + std::to_string(pkg.size()) + ",\"sha256\":" + jsonString(hex(sha256(pkg.data(), pkg.size()))) + "}}";
        if (manifest.size() > 32 * 1024)
            return die(L"the update information is larger than the app accepts; shorten the history or the notes");
        Key k;
        Bytes xy;
        if (!openKey(name, k, err))
            return die(err);
        if (!publicKey(k.key, xy))
            return die(L"could not read the public key");
        const Bytes digest = sha256(reinterpret_cast<const unsigned char *>(manifest.data()), manifest.size());
        Bytes sig(64);
        DWORD n = 0;
        if (NCryptSignHash(k.key, nullptr, const_cast<PBYTE>(digest.data()), 32, sig.data(), DWORD(sig.size()), &n, 0) != ERROR_SUCCESS || n != 64)
            return die(L"signing failed (cancelled?)");
        if (!verifySig(xy, digest, sig))
            return die(L"self-check of the signature failed");
        const std::string envelope = "{\"format\":\"r6studio-signed-update\",\"keyId\":\"" + keyId(xy) + "\",\"manifest\":\"" +
                                     b64(Bytes(manifest.begin(), manifest.end())) + "\",\"signature\":\"" + b64(sig) + "\"}\n";
        if (!writeFile(opt[L"--out"], envelope))
            return die(L"cannot write " + opt[L"--out"]);
        printf("Signed %s %s (%zu bytes, sha256 %s) with key %s.\nUpload %ls and the package to the server.\n", narrow(channel).c_str(),
               narrow(version).c_str(), pkg.size(), hex(sha256(pkg.data(), pkg.size())).c_str(), keyId(xy).c_str(), opt[L"--out"].c_str());
        return 0;
    }

    if (cmd == L"verify") {
        if (!opt.count(L"--in") || !opt.count(L"--pubkey"))
            return die(L"verify needs --in and --pubkey");
        Bytes env;
        if (!readFile(opt[L"--in"], env))
            return die(L"cannot read " + opt[L"--in"]);
        const std::string json(env.begin(), env.end());
        const Bytes manifest = unb64(field(json, "manifest")), sig = unb64(field(json, "signature")), xy = unb64(narrow(opt[L"--pubkey"]));
        if (xy.size() != 64 || sig.size() != 64 || manifest.empty())
            return die(L"malformed envelope or public key");
        if (!verifySig(xy, sha256(manifest.data(), manifest.size()), sig))
            return die(L"SIGNATURE INVALID");
        printf("Signature valid (key %s).\n%s\n", keyId(xy).c_str(), std::string(manifest.begin(), manifest.end()).c_str());
        return 0;
    }
    return die(L"unknown command " + cmd);
}
