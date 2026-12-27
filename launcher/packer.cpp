// Build tool: packs a portable R6 STUDIO folder into the payload embedded in the
// single-file launcher.  Usage:  r6packer <portable folder> <payload.bin>
//
// Output: PayloadHeader (magic, FNV-1a hash, raw size, packed size) followed by the
// archive compressed with the Windows Compression API (LZMS, buffer mode).
// Archive: u32 count, then per file: u32 pathBytes, UTF-8 relative path ('/'), u64 size, bytes.
// Files are sorted so the same input always gives the same hash.

#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <compressapi.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

#pragma pack(push, 1)
struct PayloadHeader
{
    char magic[8];
    uint64_t hash;
    uint64_t rawSize;
    uint64_t packedSize;
};
#pragma pack(pop)

static uint64_t fnv1a(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

template <typename T> static void put(std::vector<uint8_t> &v, T x)
{
    const auto *p = reinterpret_cast<const uint8_t *>(&x);
    v.insert(v.end(), p, p + sizeof(T));
}

int wmain(int argc, wchar_t **argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: r6packer <portable folder> <payload.bin>\n");
        return 2;
    }
    const fs::path src = fs::absolute(argv[1]);
    const fs::path out = argv[2];
    std::vector<fs::path> files;
    for (const auto &e : fs::recursive_directory_iterator(src))
        if (e.is_regular_file())
            files.push_back(e.path());
    std::sort(files.begin(), files.end());

    std::vector<uint8_t> raw;
    put<uint32_t>(raw, uint32_t(files.size()));
    for (const fs::path &f : files) {
        const std::u8string rel8 = fs::relative(f, src).generic_u8string();
        const std::string rel(rel8.begin(), rel8.end());
        std::ifstream in(f, std::ios::binary);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!in.good() && !in.eof()) {
            std::fprintf(stderr, "cannot read %s\n", rel.c_str());
            return 1;
        }
        put<uint32_t>(raw, uint32_t(rel.size()));
        raw.insert(raw.end(), rel.begin(), rel.end());
        put<uint64_t>(raw, uint64_t(data.size()));
        raw.insert(raw.end(), data.begin(), data.end());
    }

    const auto t0 = std::chrono::steady_clock::now();
    COMPRESSOR_HANDLE ch = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &ch)) {
        std::fprintf(stderr, "CreateCompressor failed (%lu)\n", GetLastError());
        return 1;
    }
    SIZE_T needed = 0;
    Compress(ch, raw.data(), raw.size(), nullptr, 0, &needed);
    std::vector<uint8_t> packed(needed);
    SIZE_T packedSize = 0;
    if (!Compress(ch, raw.data(), raw.size(), packed.data(), packed.size(), &packedSize)) {
        std::fprintf(stderr, "Compress failed (%lu)\n", GetLastError());
        CloseCompressor(ch);
        return 1;
    }
    CloseCompressor(ch);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    PayloadHeader h{};
    std::memcpy(h.magic, "R6PKv001", 8);
    h.hash = fnv1a(raw.data(), raw.size());
    h.rawSize = raw.size();
    h.packedSize = packedSize;
    std::ofstream o(out, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char *>(&h), sizeof(h));
    o.write(reinterpret_cast<const char *>(packed.data()), std::streamsize(packedSize));
    if (!o.good()) {
        std::fprintf(stderr, "cannot write payload\n");
        return 1;
    }
    std::printf("%zu files, %.1f MB -> %.1f MB (LZMS, %.1f s), build %016llx\n", files.size(), raw.size() / 1048576.0, packedSize / 1048576.0, secs,
                static_cast<unsigned long long>(h.hash));
    return 0;
}
