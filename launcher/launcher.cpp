// R6 STUDIO single-file launcher.
//
// "R6 STUDIO.exe" carries the complete portable application (R6Studio.exe, the Qt
// libraries and plugins, the MinGW runtime and the bundled data folder) as one
// LZMS-compressed resource. On start it:
//
//   1. reads the payload header (no decompression) to get the build hash;
//   2. checks %LOCALAPPDATA%\R6 STUDIO\runtime\<hash>\ against its manifest
//      (every file present with the right size) and, only if that fails,
//      decompresses and extracts into a temporary folder, writes the manifest
//      last and renames the folder into place (an interrupted extraction is
//      never mistaken for a complete one);
//   3. starts R6Studio.exe with the same command line and working directory,
//      waits for it and returns its exit code;
//   4. removes runtime folders of older builds (best effort, never the current one).
//
// User data is not stored here: settings, presets, themes and backups live in
// %APPDATA%\R6 STUDIO and are untouched by the launcher.
//
// Pure Win32 + the Windows Compression API (cabinet.dll, part of Windows 8+).
// Built statically so the file has no dependencies besides Windows itself.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <compressapi.h>

#include "update_state.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kPayloadId = 100;
constexpr char kMagic[8] = {'R', '6', 'P', 'K', 'v', '0', '0', '1'};
constexpr const wchar_t *kTitle = L"R6 STUDIO";
constexpr const wchar_t *kAppExe = L"R6Studio.exe";
constexpr const wchar_t *kManifest = L".r6-runtime";

std::atomic<int> g_progress{0}; ///< unpacking progress 0..1000, shown by the first-start window

#pragma pack(push, 1)
struct PayloadHeader
{
    char magic[8];
    uint64_t hash;       // FNV-1a 64 of the uncompressed archive
    uint64_t rawSize;    // uncompressed archive size
    uint64_t packedSize; // compressed bytes following the header
};
#pragma pack(pop)

std::wstring errorText(DWORD code)
{
    wchar_t *buf = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                                   reinterpret_cast<wchar_t *>(&buf), 0, nullptr);
    std::wstring s = n && buf ? std::wstring(buf, n) : L"Unknown error";
    if (buf)
        LocalFree(buf);
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' '))
        s.pop_back();
    return s + L" (" + std::to_wstring(code) + L")";
}

int fail(const std::wstring &message)
{
    MessageBoxW(nullptr, message.c_str(), kTitle, MB_ICONERROR | MB_OK | MB_SETFOREGROUND);
    return 1;
}

std::wstring env(const wchar_t *name)
{
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n)
        return {};
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), n);
    v.resize(got);
    return v;
}

std::wstring widen(const std::string &s)
{
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring &w)
{
    if (w.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

bool isDir(const std::wstring &p)
{
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool makeDirs(const std::wstring &path)
{
    if (path.empty() || isDir(path))
        return true;
    const size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos && slash > 2 && !makeDirs(path.substr(0, slash)))
        return false;
    return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

/// Best-effort recursive delete. Files that are in use stay (and are retried next start).
bool removeTree(const std::wstring &dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..")
                continue;
            const std::wstring full = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                removeTree(full);
            } else {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryW(dir.c_str()) != 0;
}

std::wstring hex64(uint64_t v)
{
    wchar_t buf[17];
    swprintf(buf, 17, L"%016llx", static_cast<unsigned long long>(v));
    return buf;
}

std::wstring selfPath()
{
    std::wstring p(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, p.data(), DWORD(p.size()));
        if (n < p.size()) {
            p.resize(n);
            return p;
        }
        p.resize(p.size() * 2);
    }
}

/// Folders for extracted runtimes, in order of preference:
/// %LOCALAPPDATA%\R6 STUDIO\runtime, then %TEMP%\R6 STUDIO\runtime (locked-down profiles).
std::vector<std::wstring> runtimeRoots()
{
    auto clean = [](std::wstring b) {
        while (!b.empty() && (b.back() == L'\\' || b.back() == L'/'))
            b.pop_back();
        return b;
    };
    std::vector<std::wstring> bases;
    const std::wstring local = env(L"LOCALAPPDATA");
    if (!local.empty() && isDir(local))
        bases.push_back(clean(local));
    std::wstring temp = env(L"TEMP");
    if (temp.empty()) {
        wchar_t tmp[MAX_PATH + 1];
        const DWORD n = GetTempPathW(MAX_PATH + 1, tmp);
        temp.assign(tmp, n);
    }
    temp = clean(temp);
    if (!temp.empty() && (bases.empty() || _wcsicmp(bases.front().c_str(), temp.c_str()) != 0))
        bases.push_back(temp);
    std::vector<std::wstring> roots;
    for (const auto &b : bases)
        roots.push_back(b + L"\\R6 STUDIO\\runtime");
    return roots;
}

std::string readSmallFile(const std::wstring &path)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return {};
    LARGE_INTEGER size{};
    std::string data;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < (16 << 20)) {
        data.resize(size_t(size.QuadPart));
        DWORD got = 0;
        if (!ReadFile(f, data.data(), DWORD(data.size()), &got, nullptr) || got != data.size())
            data.clear();
    }
    CloseHandle(f);
    return data;
}

bool writeFile(const std::wstring &path, const void *data, size_t size, DWORD *err)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        *err = GetLastError();
        return false;
    }
    const auto *p = static_cast<const uint8_t *>(data);
    while (size > 0) {
        const DWORD chunk = DWORD(size > (64u << 20) ? (64u << 20) : size);
        DWORD written = 0;
        if (!WriteFile(f, p, chunk, &written, nullptr) || written != chunk) {
            *err = GetLastError();
            CloseHandle(f);
            return false;
        }
        p += chunk;
        size -= chunk;
    }
    CloseHandle(f);
    return true;
}

/// A runtime folder is valid when its manifest names this build and every listed file exists with its size.
bool runtimeValid(const std::wstring &dir, uint64_t hash)
{
    const std::string manifest = readSmallFile(dir + L"\\" + kManifest);
    const std::string expectedHead = "R6PK " + narrow(hex64(hash));
    if (manifest.compare(0, expectedHead.size(), expectedHead) != 0)
        return false;
    size_t pos = manifest.find('\n');
    int files = 0;
    while (pos != std::string::npos && pos + 1 < manifest.size()) {
        const size_t end = manifest.find('\n', pos + 1);
        const std::string line = manifest.substr(pos + 1, (end == std::string::npos ? manifest.size() : end) - pos - 1);
        pos = end;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        const unsigned long long size = std::strtoull(line.substr(0, tab).c_str(), nullptr, 10);
        std::wstring rel = widen(line.substr(tab + 1));
        for (auto &c : rel)
            if (c == L'/')
                c = L'\\';
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (!GetFileAttributesExW((dir + L"\\" + rel).c_str(), GetFileExInfoStandard, &fa))
            return false;
        const unsigned long long actual = (static_cast<unsigned long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
        if (actual != size)
            return false;
        ++files;
    }
    return files > 0 && GetFileAttributesW((dir + L"\\" + kAppExe).c_str()) != INVALID_FILE_ATTRIBUTES;
}

struct Payload
{
    PayloadHeader header{};
    const uint8_t *packed = nullptr;
};

bool loadPayload(Payload &out)
{
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadId), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!res)
        return false;
    HGLOBAL g = LoadResource(nullptr, res);
    const DWORD size = SizeofResource(nullptr, res);
    const auto *data = static_cast<const uint8_t *>(LockResource(g));
    if (!data || size < sizeof(PayloadHeader))
        return false;
    std::memcpy(&out.header, data, sizeof(PayloadHeader));
    if (std::memcmp(out.header.magic, kMagic, sizeof(kMagic)) != 0 || sizeof(PayloadHeader) + out.header.packedSize > size)
        return false;
    out.packed = data + sizeof(PayloadHeader);
    return true;
}

uint64_t fnv1a(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/// Decompresses the payload and writes every file into `dir` (created fresh); the manifest is written last.
bool extract(const Payload &pl, const std::wstring &dir, std::wstring &error)
{
    removeTree(dir);
    if (!makeDirs(dir)) {
        error = L"Cannot create " + dir + L":\n" + errorText(GetLastError());
        return false;
    }
    DECOMPRESSOR_HANDLE dh = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &dh)) {
        error = L"The Windows decompressor is unavailable:\n" + errorText(GetLastError());
        return false;
    }
    std::vector<uint8_t> raw;
    try {
        raw.resize(size_t(pl.header.rawSize));
    } catch (...) {
        CloseDecompressor(dh);
        error = L"Not enough memory to unpack R6 STUDIO.";
        return false;
    }
    SIZE_T got = 0;
    // MinGW declares the input as non-const PVOID; the buffer is only read.
    const BOOL ok = Decompress(dh, const_cast<uint8_t *>(pl.packed), SIZE_T(pl.header.packedSize), raw.data(), raw.size(), &got);
    const DWORD derr = GetLastError();
    CloseDecompressor(dh);
    if (!ok || got != raw.size() || fnv1a(raw.data(), raw.size()) != pl.header.hash) {
        error = L"The application data inside this file is damaged (" + (ok ? std::wstring(L"checksum mismatch") : errorText(derr)) +
                L"). Please download R6 STUDIO again.";
        return false;
    }
    g_progress = 350;

    // Archive: u32 count, then per file: u32 pathBytes, UTF-8 path ('/' separated), u64 size, bytes.
    size_t pos = 0;
    auto need = [&](size_t n) { return pos + n <= raw.size(); };
    uint32_t count = 0;
    if (!need(4)) {
        error = L"Empty application archive.";
        return false;
    }
    std::memcpy(&count, raw.data(), 4);
    pos = 4;
    std::string manifest = "R6PK " + narrow(hex64(pl.header.hash)) + "\n";
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t len = 0;
        uint64_t size = 0;
        if (!need(4)) break;
        std::memcpy(&len, raw.data() + pos, 4);
        pos += 4;
        if (!need(len + 8)) break;
        const std::string rel(reinterpret_cast<const char *>(raw.data() + pos), len);
        pos += len;
        std::memcpy(&size, raw.data() + pos, 8);
        pos += 8;
        if (!need(size_t(size))) break;
        // Reject anything that could escape the runtime folder.
        if (rel.empty() || rel.find("..") != std::string::npos || rel.find(':') != std::string::npos || rel[0] == '/' || rel[0] == '\\') {
            error = L"Invalid path in application archive.";
            return false;
        }
        std::wstring wrel = widen(rel);
        for (auto &c : wrel)
            if (c == L'/')
                c = L'\\';
        const std::wstring full = dir + L"\\" + wrel;
        const size_t slash = full.find_last_of(L'\\');
        if (!makeDirs(full.substr(0, slash))) {
            error = L"Cannot create folder for " + wrel + L":\n" + errorText(GetLastError());
            return false;
        }
        DWORD werr = 0;
        if (!writeFile(full, raw.data() + pos, size_t(size), &werr)) {
            error = L"Cannot write " + full + L":\n" + errorText(werr);
            return false;
        }
        pos += size_t(size);
        manifest += std::to_string(size) + "\t" + rel + "\n";
        g_progress = 350 + int(650.0 * double(pos) / double(raw.size()));
    }
    if (pos != raw.size()) {
        error = L"The application archive is incomplete. Please download R6 STUDIO again.";
        return false;
    }
    DWORD merr = 0;
    if (!writeFile(dir + L"\\" + kManifest, manifest.data(), manifest.size(), &merr)) {
        error = L"Cannot finish unpacking:\n" + errorText(merr);
        return false;
    }
    return true;
}

/// An existing, complete runtime folder for this build in any of the runtime roots ("" if none).
std::wstring findRuntime(const Payload &pl)
{
    for (const auto &root : runtimeRoots()) {
        const std::wstring target = root + L"\\" + hex64(pl.header.hash);
        if (runtimeValid(target, pl.header.hash))
            return target;
    }
    return {};
}

/// Unpacks this build into `root` and returns the folder to run from ("" on failure, with `error` set).
std::wstring prepareIn(const std::wstring &root, const Payload &pl, std::wstring &error)
{
    const std::wstring target = root + L"\\" + hex64(pl.header.hash);
    if (runtimeValid(target, pl.header.hash))
        return target;
    if (!makeDirs(root)) {
        error = L"Cannot create " + root + L":\n" + errorText(GetLastError());
        return {};
    }
    const std::wstring tmp = target + L".tmp-" + std::to_wstring(GetCurrentProcessId());
    if (!extract(pl, tmp, error)) {
        removeTree(tmp);
        return {};
    }
    // Swap into place. A damaged older copy is moved aside first; another instance may have won the race.
    if (isDir(target)) {
        if (runtimeValid(target, pl.header.hash)) {
            removeTree(tmp);
            return target;
        }
        const std::wstring aside = target + L".old-" + std::to_wstring(GetTickCount64());
        if (!MoveFileExW(target.c_str(), aside.c_str(), 0))
            return tmp; // folder in use: run from the fresh copy, tidy up next time
        removeTree(aside);
    }
    if (MoveFileExW(tmp.c_str(), target.c_str(), 0))
        return target;
    if (runtimeValid(target, pl.header.hash)) {
        removeTree(tmp);
        return target;
    }
    return tmp;
}

/// Unpacks into the first runtime root that works (%LOCALAPPDATA%, then %TEMP%).
std::wstring prepareRuntime(const Payload &pl, std::wstring &error)
{
    std::wstring firstError;
    for (const auto &root : runtimeRoots()) {
        std::wstring e;
        const std::wstring dir = prepareIn(root, pl, e);
        if (!dir.empty())
            return dir;
        if (firstError.empty())
            firstError = e;
    }
    error = firstError.empty() ? std::wstring(L"No folder for the application files could be found.") : firstError;
    return {};
}

/// Deletes runtime folders that do not belong to this build (in-use files simply stay until next time).
void cleanOldRuntimes(const std::wstring &keep)
{
    const size_t slash = keep.find_last_of(L'\\');
    const std::wstring root = keep.substr(0, slash);
    const std::wstring keepName = keep.substr(slash + 1);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    FILETIME nowFt;
    GetSystemTimeAsFileTime(&nowFt);
    const ULONGLONG now = (ULONGLONG(nowFt.dwHighDateTime) << 32) | nowFt.dwLowDateTime;
    std::vector<std::wstring> victims;
    do {
        const std::wstring name = fd.cFileName;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name == L"." || name == L".." || name == keepName)
            continue;
        // Only folders this launcher creates: 16 hex digits, optionally followed by .tmp-<pid> / .old-<tick>.
        if (name.size() < 16 || name.find_first_not_of(L"0123456789abcdef") < 16)
            continue;
        if (name.size() > 16 && name.compare(16, 5, L".tmp-") != 0 && name.compare(16, 5, L".old-") != 0)
            continue;
        if (name.size() > 16 && name.compare(16, 5, L".tmp-") == 0) {
            // Possibly an extraction in progress in another instance: leave it for 10 minutes.
            const ULONGLONG created = (ULONGLONG(fd.ftCreationTime.dwHighDateTime) << 32) | fd.ftCreationTime.dwLowDateTime;
            if (now - created < 10ull * 60 * 10000000)
                continue;
        }
        victims.push_back(root + L"\\" + name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const auto &v : victims)
        removeTree(v);
}

/// The arguments part of this process's command line (everything after argv[0], verbatim).
std::wstring passThroughArguments()
{
    const wchar_t *c = GetCommandLineW();
    if (*c == L'"') {
        ++c;
        while (*c && *c != L'"')
            ++c;
        if (*c == L'"')
            ++c;
    } else {
        while (*c && *c != L' ' && *c != L'\t')
            ++c;
    }
    return c; // keeps the leading separator
}

// ---------------------------------------------------------------- first-start window
//
// Unpacking takes a few seconds once per build; without feedback a first-time user would
// see nothing and click again. A small window with the logo and a progress bar is shown
// until the app's own splash screen is up.

HICON g_icon = nullptr;
HFONT g_titleFont = nullptr;
HFONT g_textFont = nullptr;
int g_dpi = 96;

int px(int v) { return MulDiv(v, g_dpi, 96); }

LRESULT CALLBACK splashProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_TIMER:
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_NCHITTEST:
        return HTCAPTION; // draggable
    case WM_CLOSE:
        return 0; // unpacking cannot be cancelled half-way
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        HBRUSH bg = CreateSolidBrush(RGB(0, 0, 0));
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        HBRUSH border = CreateSolidBrush(RGB(48, 48, 48));
        FrameRect(mem, &rc, border);
        DeleteObject(border);
        const int icon = px(48);
        if (g_icon)
            DrawIconEx(mem, px(24), (rc.bottom - icon) / 2 - px(6), g_icon, icon, icon, 0, nullptr, DI_NORMAL);
        SetBkMode(mem, TRANSPARENT);
        const int textX = px(24) + icon + px(18);
        SelectObject(mem, g_titleFont);
        SetTextColor(mem, RGB(255, 255, 255));
        RECT t1{textX, px(26), rc.right - px(20), px(56)};
        DrawTextW(mem, L"R6 STUDIO", -1, &t1, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(mem, g_textFont);
        SetTextColor(mem, RGB(166, 166, 166));
        RECT t2{textX, px(58), rc.right - px(20), px(80)};
        DrawTextW(mem, L"Preparing for first start - this happens only once...", -1, &t2, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        // progress bar
        RECT track{textX, px(94), rc.right - px(28), px(100)};
        HBRUSH tb = CreateSolidBrush(RGB(43, 43, 43));
        FillRect(mem, &track, tb);
        DeleteObject(tb);
        const int p = g_progress.load();
        RECT fill = track;
        if (p > 0) {
            fill.right = track.left + MulDiv(track.right - track.left, p, 1000);
        } else {
            // still decompressing: a short segment sweeping across the track
            const int width = (track.right - track.left) / 4;
            const int travel = track.right - track.left + width;
            const int x = int((GetTickCount64() / 3) % ULONGLONG(travel)) - width;
            fill.left = track.left + (x < 0 ? 0 : x);
            fill.right = track.left + x + width;
            if (fill.right > track.right)
                fill.right = track.right;
        }
        HBRUSH fb = CreateSolidBrush(RGB(255, 255, 255));
        if (fill.right > fill.left)
            FillRect(mem, &fill, fb);
        DeleteObject(fb);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND showSplash(HINSTANCE inst)
{
    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    g_icon = static_cast<HICON>(LoadImageW(inst, L"IDI_ICON1", IMAGE_ICON, px(48), px(48), 0));
    g_titleFont = CreateFontW(-px(20), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_textFont = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = splashProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_APPSTARTING);
    wc.hIcon = g_icon;
    wc.lpszClassName = L"R6StudioLauncherSplash";
    RegisterClassExW(&wc);
    const int w = px(460), h = px(130);
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"R6 STUDIO", WS_POPUP, work.left + (work.right - work.left - w) / 2,
                                work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (hwnd) {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        UpdateWindow(hwnd);
        SetTimer(hwnd, 1, 30, nullptr);
    }
    return hwnd;
}

void pumpMessages()
{
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

struct UnpackJob
{
    const Payload *payload;
    std::wstring dir;
    std::wstring error;
};

DWORD WINAPI unpackThread(LPVOID arg)
{
    auto *job = static_cast<UnpackJob *>(arg);
    job->dir = prepareRuntime(*job->payload, job->error);
    return 0;
}

/// Restores the previous version after a failed update and starts it instead.
bool rollBackAndRestart(const std::wstring &self, bool tell)
{
    std::wstring err;
    if (!r6update::rollBack(self, err))
        return false;
    if (tell)
        MessageBoxW(nullptr, L"The updated version of R6 STUDIO did not start correctly, so the previous version was restored.", L"R6 STUDIO",
                    MB_OK | MB_ICONWARNING);
    std::wstring cmd = L"\"" + self + L"\"" + passThroughArguments();
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(self.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int nShowCmd)
{
    // A freshly installed update that keeps failing to start is replaced by the previous version.
    const std::wstring self = selfPath();
    if (r6update::countStart(self) && rollBackAndRestart(self, false))
        return 0;

    Payload pl;
    if (!loadPayload(pl))
        return fail(L"This copy of R6 STUDIO is incomplete (the application data is missing). Please download it again.");

    // Fast path: already unpacked and intact.
    std::wstring dir = findRuntime(pl);
    HWND splash = nullptr;
    if (dir.empty()) {
        UnpackJob job{&pl, {}, {}};
        HANDLE th = CreateThread(nullptr, 0, unpackThread, &job, 0, nullptr);
        if (!th) {
            unpackThread(&job);
        } else {
            splash = showSplash(inst);
            while (MsgWaitForMultipleObjects(1, &th, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
                pumpMessages();
            CloseHandle(th);
        }
        if (job.dir.empty()) {
            if (splash)
                DestroyWindow(splash);
            return fail(L"R6 STUDIO could not be unpacked.\n\n" + job.error);
        }
        dir = job.dir;
    }

    const std::wstring exe = dir + L"\\" + kAppExe;
    std::wstring cmd = L"\"" + exe + L"\"" + passThroughArguments();
    SetEnvironmentVariableW(L"R6STUDIO_LAUNCHER", self.c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = WORD(nShowCmd);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        const DWORD err = GetLastError();
        if (splash)
            DestroyWindow(splash);
        return fail(L"R6 STUDIO could not be started:\n" + errorText(err) + L"\n\n" + exe);
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);

    if (splash) {
        // Keep the window until the app is up (its own splash appears), at most 6 seconds.
        g_progress = 1000;
        const ULONGLONG until = GetTickCount64() + 6000;
        while (GetTickCount64() < until && WaitForInputIdle(pi.hProcess, 0) != 0
               && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 40, QS_ALLINPUT);
            pumpMessages();
        }
        DestroyWindow(splash);
        pumpMessages();
    }

    cleanOldRuntimes(dir);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (r6update::shouldRollBackAfterExit(self, code) && rollBackAndRestart(self, true))
        return 0;
    return int(code);
}
