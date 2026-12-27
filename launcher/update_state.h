// Update bookkeeping shared by the single-file launcher (plain Win32) and the app (tests include
// it too). After the app installs an update it writes "<launcher>.update":
//
//     version=1.2.0            the version that was installed
//     previousVersion=1.1.0    the version kept as "<launcher>.previous"
//     confirmed=0              set to 1 by the app once it started successfully
//     attempts=0               starts of the new version that have not been confirmed yet
//
// The launcher counts unconfirmed starts. If the new version keeps failing to start, it puts the
// previous launcher back ("<launcher>.previous" -> "<launcher>", the failed one is kept as
// "<launcher>.failed") and leaves "<launcher>.rolledback" for the app to explain what happened.
#pragma once

#include <windows.h>

#include <map>
#include <string>

namespace r6update {

constexpr int kMaxUnconfirmedStarts = 3; // the 3rd unconfirmed start rolls back

struct State
{
    std::wstring version;
    std::wstring previousVersion;
    bool confirmed = false;
    int attempts = 0;
};

inline std::wstring statePath(const std::wstring &launcher) { return launcher + L".update"; }
inline std::wstring previousPath(const std::wstring &launcher) { return launcher + L".previous"; }
inline std::wstring failedPath(const std::wstring &launcher) { return launcher + L".failed"; }
inline std::wstring rolledBackPath(const std::wstring &launcher) { return launcher + L".rolledback"; }

inline bool fileExists(const std::wstring &p)
{
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

inline std::string readSmallFile(const std::wstring &p)
{
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return {};
    std::string out(4096, '\0');
    DWORD n = 0;
    ReadFile(h, out.data(), DWORD(out.size()), &n, nullptr);
    CloseHandle(h);
    out.resize(n);
    return out;
}

inline bool writeSmallFile(const std::wstring &p, const std::string &data)
{
    const std::wstring tmp = p + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    const BOOL ok = WriteFile(h, data.data(), DWORD(data.size()), &n, nullptr) && n == data.size() && FlushFileBuffers(h);
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

inline std::wstring widen(const std::string &s)
{
    if (s.empty())
        return {};
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}

inline std::string narrow(const std::wstring &w)
{
    if (w.empty())
        return {};
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}

inline bool readState(const std::wstring &launcher, State &st)
{
    const std::string text = readSmallFile(statePath(launcher));
    if (text.empty())
        return false;
    std::map<std::string, std::string> kv;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t eq = line.find('=');
        if (eq != std::string::npos)
            kv[line.substr(0, eq)] = line.substr(eq + 1);
        pos = end + 1;
    }
    st.version = widen(kv["version"]);
    st.previousVersion = widen(kv["previousVersion"]);
    st.confirmed = kv["confirmed"] == "1";
    st.attempts = atoi(kv["attempts"].c_str());
    return !st.version.empty();
}

inline bool writeState(const std::wstring &launcher, const State &st)
{
    const std::string text = "version=" + narrow(st.version) + "\npreviousVersion=" + narrow(st.previousVersion) +
                             "\nconfirmed=" + (st.confirmed ? "1" : "0") + "\nattempts=" + std::to_string(st.attempts) + "\n";
    return writeSmallFile(statePath(launcher), text);
}

/// Called by the launcher before starting the app. Returns true if the previous version must be
/// restored (the new one failed to start too many times).
inline bool countStart(const std::wstring &launcher)
{
    State st;
    if (!readState(launcher, st) || st.confirmed)
        return false;
    ++st.attempts;
    writeState(launcher, st);
    return st.attempts >= kMaxUnconfirmedStarts && fileExists(previousPath(launcher));
}

/// After the app exited: an unconfirmed version that crashed on its second try is rolled back at once.
inline bool shouldRollBackAfterExit(const std::wstring &launcher, DWORD exitCode)
{
    State st;
    return exitCode != 0 && readState(launcher, st) && !st.confirmed && st.attempts >= kMaxUnconfirmedStarts - 1 &&
           fileExists(previousPath(launcher));
}

/// Puts "<launcher>.previous" back in place. The running launcher can be renamed on Windows.
inline bool rollBack(const std::wstring &launcher, std::wstring &error)
{
    State st;
    readState(launcher, st);
    const std::wstring prev = previousPath(launcher);
    if (!fileExists(prev)) {
        error = L"The previous version is no longer available.";
        return false;
    }
    if (!MoveFileExW(launcher.c_str(), failedPath(launcher).c_str(), MOVEFILE_REPLACE_EXISTING)) {
        error = L"Could not move the new version aside.";
        return false;
    }
    if (!MoveFileExW(prev.c_str(), launcher.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(failedPath(launcher).c_str(), launcher.c_str(), MOVEFILE_REPLACE_EXISTING); // undo
        error = L"Could not restore the previous version.";
        return false;
    }
    DeleteFileW(statePath(launcher).c_str());
    writeSmallFile(rolledBackPath(launcher), "failedVersion=" + narrow(st.version) + "\nrestoredVersion=" + narrow(st.previousVersion) + "\n");
    return true;
}

} // namespace r6update
