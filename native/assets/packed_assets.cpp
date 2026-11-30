// packed_assets.cpp - decode-on-first-open for the web app's packed files, and
// the file-API wrappers that trigger it. Decoders ported from the former kit
// fork (runtime/packed_asset.cpp); the kit's file shims are wrapped through
// its exported tables (compat.h) and otherwise unchanged.
#include "packed_assets.h"

#include "../compat/compat.h"
#include "../platform/os.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

// miniz (kit third_party), linked into every host that loads WA; see
// mods/CMakeLists.txt. Declared here to keep its header off the runtime's path.
extern "C" int mz_uncompress(unsigned char *dest, unsigned long *dest_len, const unsigned char *src,
                             unsigned long src_len);

namespace wa_assets {
namespace {

uint32_t le32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }
void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; ++i)
        p[i] = uint8_t(v >> (8 * i));
}
void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v), p[1] = uint8_t(v >> 8); }

enum class Kind { Plain, Rcdf, Rcwv };

Kind kind_of(const uint8_t *h, size_t n) {
    if (n >= 8 && std::memcmp(h, "RCDF", 4) == 0)
        return Kind::Rcdf;
    if (n >= 16 && std::memcmp(h, "RCWV", 4) == 0)
        return Kind::Rcwv;
    return Kind::Plain;
}

bool read_all(const std::string &path, std::vector<uint8_t> *out) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::rewind(f);
    bool ok = n >= 0;
    if (ok) {
        out->resize(size_t(n));
        ok = std::fread(out->data(), 1, out->size(), f) == out->size();
    }
    std::fclose(f);
    return ok;
}

bool decode_rcdf(const std::vector<uint8_t> &in, std::vector<uint8_t> *out) {
    const uint32_t size = le32(&in[4]);
    out->resize(size);
    unsigned long len = size;
    return mz_uncompress(out->data(), &len, in.data() + 8, (unsigned long)(in.size() - 8)) == 0 &&
           len == size;
}

const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int kStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

int16_t ima(int nibble, int &pred, int &index) {
    const int step = kStep[index];
    int diff = step >> 3;
    if (nibble & 1)
        diff += step >> 2;
    if (nibble & 2)
        diff += step >> 1;
    if (nibble & 4)
        diff += step;
    pred = std::clamp(nibble & 8 ? pred - diff : pred + diff, -32768, 32767);
    index = std::clamp(index + kIndex[nibble & 15], 0, 88);
    return int16_t(pred);
}

uint64_t rcwv_wav_size(const uint8_t *h) { return 44 + uint64_t(le32(h + 4)) * le16(h + 12) * 2; }

bool decode_rcwv(const std::vector<uint8_t> &in, std::vector<uint8_t> *out) {
    const uint32_t samples = le32(&in[4]), rate = le32(&in[8]);
    const uint16_t channels = le16(&in[12]);
    const size_t data_start = 16 + size_t(channels) * 4;
    if ((channels != 1 && channels != 2) || !rate || !samples || in.size() < data_start ||
        rcwv_wav_size(in.data()) > 0x40000000u)
        return false;
    int pred[2] = {0, 0}, index[2] = {0, 0};
    for (int ch = 0; ch < channels; ++ch) {
        pred[ch] = int16_t(le16(&in[16 + 4 * size_t(ch)]));
        index[ch] = std::clamp(int(in[16 + 4 * size_t(ch) + 2]), 0, 88);
    }
    const uint32_t pcm = samples * channels * 2u;
    out->assign(44 + size_t(pcm), 0);
    uint8_t *w = out->data();
    std::memcpy(w, "RIFF", 4), put32(w + 4, 36 + pcm), std::memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16), put16(w + 20, 1), put16(w + 22, channels), put32(w + 24, rate);
    put32(w + 28, rate * channels * 2u), put16(w + 32, uint16_t(channels * 2)), put16(w + 34, 16);
    std::memcpy(w + 36, "data", 4), put32(w + 40, pcm);
    auto sample = [&](size_t i, int16_t v) { put16(w + 44 + 2 * i, uint16_t(v)); };
    const uint8_t *nib = in.data() + data_start;
    const size_t nbytes = in.size() - data_start;
    if (channels == 1) {
        sample(0, int16_t(pred[0]));
        uint32_t s = 1;
        for (size_t i = 0; i < nbytes && s < samples; ++i) {
            sample(s++, ima(nib[i] & 15, pred[0], index[0]));
            if (s < samples)
                sample(s++, ima(nib[i] >> 4, pred[0], index[0]));
        }
    } else {
        sample(0, int16_t(pred[0])), sample(1, int16_t(pred[1]));
        uint32_t s = 1;
        for (size_t i = 0; i < nbytes && s < samples; ++i, ++s) {
            sample(2 * size_t(s), ima(nib[i] & 15, pred[0], index[0]));
            sample(2 * size_t(s) + 1, ima(nib[i] >> 4, pred[1], index[1]));
        }
    }
    return true;
}

bool write_replace(const std::string &path, const std::vector<uint8_t> &data) {
    const std::string tmp = path + ".wa-decoding";
    int fd = os_fd_open(tmp.c_str(), OS_O_WRONLY | OS_O_CREAT | OS_O_TRUNC);
    if (fd < 0)
        return false;
    size_t off = 0;
    while (off < data.size()) {
        int64_t n = os_fd_write(fd, data.data() + off, data.size() - off);
        if (n <= 0)
            break;
        off += size_t(n);
    }
    os_fd_close(fd);
    if (off != data.size() || os_rename(tmp.c_str(), path.c_str()) != 0) {
        os_unlink(tmp.c_str());
        return false;
    }
    return true;
}

std::mutex g_mu; // decoding runs on whichever guest thread opens the file
std::atomic<bool> g_dir_cache_stale{false}; // set off the guest thread, cleared on it

bool decode_file(const std::string &host_path, bool on_guest_thread);

} // namespace

bool ensure_decoded(const std::string &host_path) { return decode_file(host_path, true); }

namespace {
bool decode_file(const std::string &host_path, bool on_guest_thread) {
    if (host_path.empty())
        return true;
    uint8_t h[16];
    size_t n = 0;
    if (FILE *f = std::fopen(host_path.c_str(), "rb")) {
        n = std::fread(h, 1, sizeof h, f);
        std::fclose(f);
    }
    const Kind kind = kind_of(h, n);
    if (kind == Kind::Plain)
        return true;
    std::lock_guard<std::mutex> lock(g_mu);
    std::vector<uint8_t> in, out;
    if (!read_all(host_path, &in) || kind_of(in.data(), in.size()) == Kind::Plain)
        return true; // decoded by another thread meanwhile, or gone
    const bool ok = kind == Kind::Rcdf ? decode_rcdf(in, &out) : decode_rcwv(in, &out);
    if (!ok || !write_replace(host_path, out)) {
        LOGW("packed assets: could not decode %s", host_path.c_str());
        return false;
    }
    if (on_guest_thread) {
        win32_invalidate_dir_cache();
        log_once("wa-packed-first", "packed assets: decoding packed files in place on first open (first: %s)",
                 host_path.c_str());
    } else {
        g_dir_cache_stale = true; // the kit's directory cache belongs to the guest thread
    }
    LOGV("packed assets: decoded %s (%zu -> %zu bytes)", host_path.c_str(), in.size(), out.size());
    return true;
}
} // namespace

void sync_dir_cache() {
    if (g_dir_cache_stale.exchange(false))
        win32_invalidate_dir_cache();
}

// Decoding on first open put the work on the critical path: starting a match
// opens a level's worth of new sound banks and images at once, and the machine
// that had not opened them before stalled for seconds while the other one was
// already playing (in a WormNET game, long enough to look like a hang). One
// background thread now decodes every still-packed file soon after start-up,
// one file at a time under the same lock as the on-demand path, which remains
// for anything opened before the walk reaches it.
namespace {
void walk(const std::string &dir, std::vector<std::string> *files) {
    struct Ctx {
        const std::string *dir;
        std::vector<std::string> *files;
        std::vector<std::string> subdirs;
    } ctx{&dir, files, {}};
    os_listdir(
        dir.c_str(),
        [](const char *name, void *user) -> int {
            Ctx *c = static_cast<Ctx *>(user);
            if (name[0] == '.')
                return 0; // .stamp, .count, .bytes and in-progress temporaries
            const std::string path = *c->dir + "/" + name;
            OsStat st{};
            if (os_stat(path.c_str(), &st) != 0)
                return 0;
            if (st.is_dir)
                c->subdirs.push_back(path);
            else if (st.is_regular && st.size >= 8)
                c->files->push_back(path);
            return 0;
        },
        &ctx);
    for (const std::string &sub : ctx.subdirs)
        walk(sub, files);
}
} // namespace

void start_background_decode(const std::string &game_dir) {
    static std::atomic<bool> started{false};
    if (game_dir.empty() || started.exchange(true))
        return;
    std::thread([game_dir] {
        const uint64_t t0 = os_monotonic_ns();
        std::vector<std::string> files;
        walk(game_dir, &files);
        size_t decoded = 0;
        for (const std::string &path : files) {
            uint64_t size = 0;
            if (!packed_size(path, &size))
                continue;
            if (decode_file(path, false))
                ++decoded;
            std::this_thread::sleep_for(std::chrono::milliseconds(1)); // leave room for the game
        }
        log_msg(1, "packed assets: background decode finished: %zu files in %.1f s", decoded,
                double(os_monotonic_ns() - t0) / 1e9);
    }).detach();
}

bool packed_size(const std::string &host_path, uint64_t *size) {
    uint8_t h[16];
    size_t n = 0;
    if (FILE *f = host_path.empty() ? nullptr : std::fopen(host_path.c_str(), "rb")) {
        n = std::fread(h, 1, sizeof h, f);
        std::fclose(f);
    }
    switch (kind_of(h, n)) {
    case Kind::Rcdf:
        *size = le32(h + 4);
        return true;
    case Kind::Rcwv:
        *size = rcwv_wav_size(h);
        return true;
    default:
        return false;
    }
}

} // namespace wa_assets

// --- file-API wrappers -------------------------------------------------------
namespace wa_compat {
namespace {

using wa_assets::ensure_decoded;

void (*g_kit_CreateFileA)(X86 *) = nullptr;
void (*g_kit_mmioOpenA)(X86 *) = nullptr;
void (*g_kit_FindFirstFileA)(X86 *) = nullptr;
void (*g_kit_FindNextFileA)(X86 *) = nullptr;
void (*g_kit_FindClose)(X86 *) = nullptr;

// Opening an existing file to read or modify it: decode it first. Creating or
// truncating it discards the contents, so there is nothing to decode.
void k_CreateFileA(X86 *c) { // (name, access, share, sa, disposition, flags, template)
    wa_assets::start_background_decode(win32_game_dir());
    wa_assets::sync_dir_cache();
    const uint32_t disposition = arg(c, 4);
    if (disposition == 3 /* OPEN_EXISTING */ || disposition == 4 /* OPEN_ALWAYS */)
        ensure_decoded(win32_host_path(gm_str(arg(c, 0))));
    g_kit_CreateFileA(c);
}

// The kit's CreateFileW and CreateFileA open the same UTF-8 path, so the W form
// goes through the A one (and its decoding) with a UTF-8 copy of the name.
void k_CreateFileW(X86 *c) {
    const std::string name = gm_wstr(arg(c, 0));
    GuestTemp utf8{uint32_t(name.size() + 1)};
    if (!utf8) {
        set_last_error(8);
        set_eax(c, 0xffffffffu);
        return;
    }
    gm_put_str(utf8.addr, name.c_str(), uint32_t(name.size() + 1));
    set_eax(c, call_import(c, "KERNEL32.dll", "CreateFileA",
                           {utf8.addr, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)}));
}

void m_mmioOpenA(X86 *c) { // (name, info, flags)
    wa_assets::sync_dir_cache();
    const uint32_t flags = arg(c, 2);
    if (arg(c, 0) && !(flags & (0x0001 /* WRITE */ | 0x0002 /* READWRITE */ | 0x1000 /* CREATE */)))
        ensure_decoded(win32_host_path(gm_str(arg(c, 0), 260)));
    g_kit_mmioOpenA(c);
}

// OpenFile (16-bit era API; the stock kit has no KERNEL32 OpenFile).
// (lpFileName, lpReOpenBuff OFSTRUCT*, uStyle) -> HFILE or HFILE_ERROR.
void k_OpenFile(X86 *c) {
    wa_assets::sync_dir_cache();
    const uint32_t name = arg(c, 0), of = arg(c, 1), style = arg(c, 2);
    const std::string guest = gm_str(name, 260);
    if (of && gm_valid(of, 136)) {
        std::memset(g_mem + of, 0, 136);
        wr8(of, 136); // cBytes
        gm_put_str(of + 8, guest.c_str(), 128);
    }
    const uint32_t attrs = call_import(c, "KERNEL32.dll", "GetFileAttributesA", {name});
    if (style & 0x4000 /* OF_EXIST */) {
        set_eax(c, attrs == 0xffffffffu ? 0xffffffffu : 1);
        return;
    }
    if (style & 0x0200 /* OF_DELETE */) {
        set_eax(c, call_import(c, "KERNEL32.dll", "DeleteFileA", {name}) ? 1 : 0xffffffffu);
        return;
    }
    const uint32_t mode = style & 3;
    const uint32_t access = mode == 1 ? 0x40000000u : mode == 2 ? 0xC0000000u : 0x80000000u;
    const uint32_t disposition = (style & 0x1000 /* OF_CREATE */) ? 2 /* CREATE_ALWAYS */ : 3;
    set_eax(c, call_import(c, "KERNEL32.dll", "CreateFileA", {name, access, 3, 0, disposition, 0x80, 0}));
}

// Directory listings report each packed file at its decoded size.
std::map<uint32_t, std::string> &find_dirs() { // find handle -> guest directory prefix
    static auto *m = new std::map<uint32_t, std::string>();
    return *m;
}
void fix_find_size(const std::string &dir, uint32_t data) {
    if (!data || !gm_valid(data, 44 + 260))
        return;
    uint64_t size = 0;
    if (wa_assets::packed_size(win32_host_path(dir + gm_str(data + 44, 260)), &size)) {
        wr32(data + 28, uint32_t(size >> 32));
        wr32(data + 32, uint32_t(size));
    }
}
void k_FindFirstFileA(X86 *c) { // (pattern, WIN32_FIND_DATAA*)
    wa_assets::sync_dir_cache();
    const std::string pattern = gm_str(arg(c, 0), 260);
    const uint32_t data = arg(c, 1);
    g_kit_FindFirstFileA(c);
    const uint32_t h = c->r[R_EAX];
    if (h == 0xffffffffu)
        return;
    const size_t sep = pattern.find_last_of("\\/");
    const std::string dir = sep == std::string::npos ? std::string() : pattern.substr(0, sep + 1);
    find_dirs()[h] = dir;
    fix_find_size(dir, data);
}
void k_FindNextFileA(X86 *c) { // (handle, WIN32_FIND_DATAA*)
    const uint32_t h = arg(c, 0), data = arg(c, 1);
    g_kit_FindNextFileA(c);
    auto it = find_dirs().find(h);
    if (c->r[R_EAX] && it != find_dirs().end())
        fix_find_size(it->second, data);
}
void k_FindClose(X86 *c) {
    find_dirs().erase(arg(c, 0));
    g_kit_FindClose(c);
}

} // namespace

void register_packed_assets() {
    struct Wrap {
        const ImportShim *table;
        size_t count;
        const char *dll, *name;
        uint8_t argc;
        void (**original)(X86 *);
        void (*fn)(X86 *);
    };
    const Wrap wraps[] = {
        {g_kernel32_shims, g_kernel32_shim_count, "KERNEL32.dll", "CreateFileA", 7, &g_kit_CreateFileA, k_CreateFileA},
        {g_misc_shims, g_misc_shim_count, "WINMM.dll", "mmioOpenA", 3, &g_kit_mmioOpenA, m_mmioOpenA},
        {g_kernel32_shims, g_kernel32_shim_count, "KERNEL32.dll", "FindFirstFileA", 2, &g_kit_FindFirstFileA, k_FindFirstFileA},
        {g_kernel32_shims, g_kernel32_shim_count, "KERNEL32.dll", "FindNextFileA", 2, &g_kit_FindNextFileA, k_FindNextFileA},
        {g_kernel32_shims, g_kernel32_shim_count, "KERNEL32.dll", "FindClose", 1, &g_kit_FindClose, k_FindClose},
    };
    for (const Wrap &w : wraps) {
        *w.original = kit_shim(w.table, w.count, w.name);
        if (!*w.original) {
            LOGW("packed assets: kit has no %s; packed files reached through it are not decoded", w.name);
            continue;
        }
        const ImportShim s{w.dll, w.name, w.argc, w.fn};
        imports_register(&s, 1);
    }
    const ImportShim own[] = {
        {"KERNEL32.dll", "CreateFileW", 7, k_CreateFileW},
        {"KERNEL32.dll", "OpenFile", 3, k_OpenFile},
    };
    imports_register(own, sizeof own / sizeof own[0]);
}

} // namespace wa_compat
