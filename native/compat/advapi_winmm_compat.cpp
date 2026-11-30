// advapi_winmm_compat.cpp - ADVAPI32 (ANSI registry helpers, CryptoAPI RNG) and
// WINMM (RIFF chunk navigation) imports WA.exe uses that the stock kit lacks.
// Registry calls are built on the kit's own Reg*ExA / Reg*W shims and RIFF
// navigation on its mmioRead/mmioSeek, so the kit's stores stay the only ones.
#include "compat.h"

#include <random>
#include <string>

namespace wa_compat {
namespace {

constexpr uint32_t REG_SZ_ = 1;
constexpr uint32_t ERROR_MORE_DATA_ = 234;

// RegSetValueA(hKey, lpSubKey, dwType, lpData, cbData): default value of a subkey.
void a_RegSetValueA(X86 *c) {
    uint32_t key = arg(c, 0), sub = arg(c, 1), data = arg(c, 3);
    std::string text = gm_str(data, 4096);
    GuestTemp phk(4);
    uint32_t target = key, rc = 0;
    if (sub && !gm_str(sub, 512).empty()) {
        rc = call_import(c, "ADVAPI32.dll", "RegCreateKeyA", {key, sub, phk.addr});
        if (rc) {
            set_eax(c, rc);
            return;
        }
        target = rd32(phk.addr);
    }
    rc = call_import(c, "ADVAPI32.dll", "RegSetValueExA",
                     {target, 0, 0, arg(c, 2) ? arg(c, 2) : REG_SZ_, data, uint32_t(text.size() + 1)});
    if (target != key)
        call_import(c, "ADVAPI32.dll", "RegCloseKey", {target});
    set_eax(c, rc);
}

// RegQueryValueA(hKey, lpSubKey, lpValue, lpcbValue): default value of a subkey.
void a_RegQueryValueA(X86 *c) {
    uint32_t key = arg(c, 0), sub = arg(c, 1);
    GuestTemp phk(4);
    uint32_t target = key, rc = 0;
    if (sub && !gm_str(sub, 512).empty()) {
        rc = call_import(c, "ADVAPI32.dll", "RegOpenKeyA", {key, sub, phk.addr});
        if (rc) {
            set_eax(c, rc);
            return;
        }
        target = rd32(phk.addr);
    }
    rc = call_import(c, "ADVAPI32.dll", "RegQueryValueExA", {target, 0, 0, 0, arg(c, 2), arg(c, 3)});
    if (target != key)
        call_import(c, "ADVAPI32.dll", "RegCloseKey", {target});
    set_eax(c, rc);
}

void a_RegDeleteKeyA(X86 *c) {
    WideCopy sub(arg(c, 1));
    set_eax(c, call_import(c, "ADVAPI32.dll", "RegDeleteKeyW", {arg(c, 0), sub.value}));
}
void a_RegDeleteValueA(X86 *c) {
    WideCopy name(arg(c, 1));
    set_eax(c, call_import(c, "ADVAPI32.dll", "RegDeleteValueW", {arg(c, 0), name.value}));
}

// Enumerates through RegEnumKeyExW and narrows the name. `cap` counts chars
// including the terminator; on success *len_out is the length without it.
uint32_t enum_key_a(X86 *c, uint32_t key, uint32_t index, uint32_t out, uint32_t cap,
                    uint32_t *len_out) {
    if (!cap)
        return ERROR_MORE_DATA_;
    GuestTemp wide(cap * 2), wlen(4);
    if (!wide || !wlen)
        return 8; // ERROR_NOT_ENOUGH_MEMORY
    wr32(wlen.addr, cap);
    uint32_t rc = call_import(c, "ADVAPI32.dll", "RegEnumKeyExW",
                              {key, index, wide.addr, wlen.addr, 0, 0, 0, 0});
    if (rc)
        return rc;
    std::string name = gm_wstr(wide.addr);
    if (name.size() + 1 > cap)
        return ERROR_MORE_DATA_;
    if (out)
        gm_put_str(out, name.c_str(), cap);
    *len_out = uint32_t(name.size());
    return 0;
}
void a_RegEnumKeyA(X86 *c) { // (hKey, dwIndex, lpName, cchName)
    uint32_t len = 0;
    set_eax(c, enum_key_a(c, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), &len));
}
void a_RegEnumKeyExA(X86 *c) { // (hKey, dwIndex, lpName, lpcName, res, lpClass, lpcClass, ft)
    uint32_t plen = arg(c, 3);
    if (!plen || !gm_valid(plen, 4)) {
        set_eax(c, 87); // ERROR_INVALID_PARAMETER
        return;
    }
    uint32_t len = 0;
    uint32_t rc = enum_key_a(c, arg(c, 0), arg(c, 1), arg(c, 2), rd32(plen), &len);
    if (!rc) {
        wr32(plen, len);
        if (arg(c, 5) && arg(c, 6) && gm_valid(arg(c, 6), 4)) {
            if (rd32(arg(c, 6)) && gm_valid(arg(c, 5), 1))
                wr8(arg(c, 5), 0);
            wr32(arg(c, 6), 0);
        }
        if (arg(c, 7) && gm_valid(arg(c, 7), 8)) {
            wr32(arg(c, 7), 0);
            wr32(arg(c, 7) + 4, 0);
        }
    }
    set_eax(c, rc);
}

// CryptoAPI: one provider handle; random bytes from a per-process seeded
// generator (distinct per browser session, unlike a fixed seed).
void a_CryptAcquireContextA(X86 *c) {
    if (arg(c, 0) && gm_valid(arg(c, 0), 4))
        wr32(arg(c, 0), 0x43525950u);
    set_eax(c, 1);
}
void a_CryptGenRandom(X86 *c) { // (hProv, dwLen, pbBuffer)
    static std::mt19937 rng{std::random_device{}()};
    uint32_t len = arg(c, 1), buf = arg(c, 2);
    if (!buf || !gm_valid(buf, len)) {
        set_eax(c, 0);
        return;
    }
    for (uint32_t i = 0; i < len; i++)
        wr8(buf + i, uint8_t(rng()));
    set_eax(c, 1);
}

// --- WINMM RIFF navigation over the kit's mmioRead / mmioSeek ---------------
constexpr uint32_t MMIOERR_CHUNKNOTFOUND_ = 265;
constexpr uint32_t FOURCC_RIFF_ = 0x46464952u, FOURCC_LIST_ = 0x5453494cu;

int32_t mmio_seek(X86 *c, uint32_t h, int32_t off, uint32_t origin) {
    return int32_t(call_import(c, "WINMM.dll", "mmioSeek", {h, uint32_t(off), origin}));
}
bool mmio_read(X86 *c, uint32_t h, uint32_t buf, uint32_t n) {
    return call_import(c, "WINMM.dll", "mmioRead", {h, buf, n}) == n;
}

// mmioDescend(hmmio, lpck, lpckParent, wFlags)
void m_mmioDescend(X86 *c) {
    uint32_t h = arg(c, 0), pck = arg(c, 1), parent = arg(c, 2), flags = arg(c, 3);
    if (!pck || !gm_valid(pck, 20)) {
        set_eax(c, MMIOERR_CHUNKNOTFOUND_);
        return;
    }
    const uint32_t want_id = rd32(pck), want_form = rd32(pck + 8);
    int64_t limit = -1;
    if (parent && gm_valid(parent, 20))
        limit = int64_t(rd32(parent + 12)) + int64_t(rd32(parent + 4));
    GuestTemp hdr(12);
    if (!hdr) {
        set_eax(c, MMIOERR_CHUNKNOTFOUND_);
        return;
    }
    for (;;) {
        int32_t pos = mmio_seek(c, h, 0, 1 /* SEEK_CUR */);
        if (pos < 0 || (limit >= 0 && pos + 8 > limit) || !mmio_read(c, h, hdr.addr, 8)) {
            set_eax(c, MMIOERR_CHUNKNOTFOUND_);
            return;
        }
        const uint32_t ckid = rd32(hdr.addr), cksize = rd32(hdr.addr + 4);
        const uint32_t data_off = uint32_t(pos) + 8;
        uint32_t fcc = 0;
        if (ckid == FOURCC_RIFF_ || ckid == FOURCC_LIST_) {
            if (!mmio_read(c, h, hdr.addr + 8, 4)) {
                set_eax(c, MMIOERR_CHUNKNOTFOUND_);
                return;
            }
            fcc = rd32(hdr.addr + 8);
        }
        bool match = true;
        if (flags & 0x10) // MMIO_FINDCHUNK
            match = ckid == want_id;
        else if (flags & 0x20) // MMIO_FINDRIFF
            match = ckid == FOURCC_RIFF_ && (!want_form || fcc == want_form);
        else if (flags & 0x40) // MMIO_FINDLIST
            match = ckid == FOURCC_LIST_ && (!want_form || fcc == want_form);
        if (match) {
            wr32(pck + 0, ckid);
            wr32(pck + 4, cksize);
            wr32(pck + 8, fcc);
            wr32(pck + 12, data_off);
            wr32(pck + 16, 0);
            set_eax(c, 0);
            return;
        }
        if (mmio_seek(c, h, int32_t(data_off + cksize + (cksize & 1)), 0 /* SEEK_SET */) < 0) {
            set_eax(c, MMIOERR_CHUNKNOTFOUND_);
            return;
        }
    }
}
// mmioAscend(hmmio, lpck, wFlags): skip to the end of the chunk (padded).
void m_mmioAscend(X86 *c) {
    uint32_t pck = arg(c, 1);
    if (pck && gm_valid(pck, 20)) {
        uint32_t cksize = rd32(pck + 4), data_off = rd32(pck + 12);
        mmio_seek(c, arg(c, 0), int32_t(data_off + cksize + (cksize & 1)), 0);
    }
    set_eax(c, 0);
}

const ImportShim g_shims[] = {
    {"ADVAPI32.dll", "RegSetValueA", 5, a_RegSetValueA},
    {"ADVAPI32.dll", "RegQueryValueA", 4, a_RegQueryValueA},
    {"ADVAPI32.dll", "RegDeleteKeyA", 2, a_RegDeleteKeyA},
    {"ADVAPI32.dll", "RegDeleteValueA", 2, a_RegDeleteValueA},
    {"ADVAPI32.dll", "RegEnumKeyA", 4, a_RegEnumKeyA},
    {"ADVAPI32.dll", "RegEnumKeyExA", 8, a_RegEnumKeyExA},
    {"ADVAPI32.dll", "CryptAcquireContextA", 5, a_CryptAcquireContextA},
    {"ADVAPI32.dll", "CryptReleaseContext", 2, ret1},
    {"ADVAPI32.dll", "CryptGenRandom", 3, a_CryptGenRandom},
    {"WINMM.dll", "mmioDescend", 4, m_mmioDescend},
    {"WINMM.dll", "mmioAscend", 3, m_mmioAscend},
};

} // namespace

void register_advapi_winmm() { imports_register(g_shims, sizeof g_shims / sizeof g_shims[0]); }

} // namespace wa_compat
