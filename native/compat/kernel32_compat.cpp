// kernel32_compat.cpp - KERNEL32 imports WA.exe uses that the stock kit lacks,
// plus the CreateSemaphoreA last-error fix. Ported from the former kit fork
// (runtime/kernel32.cpp, kernel32_wide.cpp); kit state is reached only through
// call_import/kit_shim (compat.h).
#include "compat.h"

#include "../platform/os.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace wa_compat {
namespace {

void k_GlobalHandle(X86 *c) { set_eax(c, arg(c, 0)); }
void k_GlobalFlags(X86 *c) { set_eax(c, 0); }
void k_LocalReAlloc(X86 *c) {
    set_eax(c, heap_realloc(arg(c, 0), arg(c, 1), (arg(c, 2) & 0x40) != 0 /* LMEM_ZEROINIT */));
}

void k_lstrcmpA(X86 *c) {
    std::string a = gm_str(arg(c, 0)), b = gm_str(arg(c, 1));
    int r = a.compare(b);
    set_eax(c, r < 0 ? 0xffffffffu : (r > 0 ? 1u : 0u));
}
void k_lstrcmpW(X86 *c) {
    std::string a = gm_wstr(arg(c, 0)), b = gm_wstr(arg(c, 1));
    int r = std::strcmp(a.c_str(), b.c_str());
    set_eax(c, r < 0 ? 0xffffffffu : (r > 0 ? 1u : 0u));
}
void k_lstrcpynA(X86 *c) {
    uint32_t dst = arg(c, 0), src = arg(c, 1);
    int maxc = int(arg(c, 2));
    if (dst && maxc > 0) {
        std::string s = gm_str(src);
        int n = std::min(int(s.size()), maxc - 1);
        for (int i = 0; i < n; i++)
            wr8(dst + uint32_t(i), uint8_t(s[size_t(i)]));
        wr8(dst + uint32_t(n), 0);
    }
    set_eax(c, dst);
}

// The stock kit has no GetDiskFreeSpaceExA (unimplemented import, returns 0),
// so WA warns about low disk space; report what the former kit fork did.
void k_GetDiskFreeSpaceExA(X86 *c) { // (dir, avail, total, free)
    const uint64_t avail = 10ull << 30, total = 100ull << 30;
    for (int i = 1; i <= 3; ++i) {
        const uint32_t p = arg(c, i);
        const uint64_t v = i == 2 ? total : avail;
        if (p && gm_valid(p, 8)) {
            wr32(p, uint32_t(v));
            wr32(p + 4, uint32_t(v >> 32));
        }
    }
    set_eax(c, 1);
}

void k_GetFileTime(X86 *c) {
    for (int i = 1; i <= 3; i++) {
        uint32_t p = arg(c, i);
        if (p && gm_valid(p, 8)) {
            wr32(p, 0x01d6a000u);
            wr32(p + 4, 0x01d6a000u);
        }
    }
    set_eax(c, 1);
}

// WIN.INI sections. WA keeps its network settings (nickname, ports, server)
// in WIN.INI-style sections such as [NetSettings]; its installer maps those
// onto HKCU\Software\Team17SoftwareLTD\WormsArmageddon\<section>
// (IniFileMapping), which is where game.toml seeds them too. Reads and writes
// go to that key through the kit's registry shims, so a nickname typed in the
// game is kept and two browsers can be given different names.
constexpr uint32_t HKCU_ = 0x80000001u;
constexpr uint32_t REG_SZ_ = 1, REG_DWORD_ = 4;
constexpr const char *kProfileRoot = "Software\\Team17SoftwareLTD\\WormsArmageddon\\";

// The section's key handle, or 0. Close it with RegCloseKey.
uint32_t profile_key(X86 *c, uint32_t section, bool create) {
    if (!section)
        return 0;
    const std::string path = std::string(kProfileRoot) + gm_str(section, 256);
    GuestTemp sub(uint32_t(path.size()) + 1), phk(4);
    if (!sub || !phk)
        return 0;
    gm_put_str(sub.addr, path.c_str(), uint32_t(path.size()) + 1);
    const uint32_t rc = call_import(c, "ADVAPI32.dll", create ? "RegCreateKeyA" : "RegOpenKeyA",
                                    {HKCU_, sub.addr, phk.addr});
    return rc == 0 ? rd32(phk.addr) : 0;
}

// The value as text (REG_DWORD in decimal); false when absent.
bool profile_read(X86 *c, uint32_t section, uint32_t key, std::string &out, uint32_t *dword) {
    if (!key)
        return false;
    const uint32_t hk = profile_key(c, section, false);
    if (!hk)
        return false;
    GuestTemp type(4), data(1024), size(4);
    bool ok = false;
    if (type && data && size) {
        wr32(size.addr, 1024);
        if (call_import(c, "ADVAPI32.dll", "RegQueryValueExA",
                        {hk, key, 0, type.addr, data.addr, size.addr}) == 0) {
            const uint32_t t = rd32(type.addr);
            if (t == REG_DWORD_) {
                const uint32_t v = rd32(data.addr);
                if (dword)
                    *dword = v;
                out = std::to_string(v);
                ok = true;
            } else if (t == REG_SZ_ || t == 2 /* REG_EXPAND_SZ */) {
                out = gm_str(data.addr, 1023);
                ok = true;
            }
        }
    }
    call_import(c, "ADVAPI32.dll", "RegCloseKey", {hk});
    return ok;
}

void k_GetProfileStringA(X86 *c) { // (app, key, default, out, size)
    uint32_t out = arg(c, 3), sz = arg(c, 4);
    std::string value;
    if (!profile_read(c, arg(c, 0), arg(c, 1), value, nullptr))
        value = arg(c, 2) ? gm_str(arg(c, 2)) : "";
    set_eax(c, (out && sz) ? gm_put_str(out, value.c_str(), sz) : 0);
}
void k_GetProfileIntA(X86 *c) { // (app, key, default)
    std::string value;
    uint32_t dword = 0;
    if (!profile_read(c, arg(c, 0), arg(c, 1), value, &dword)) {
        set_eax(c, arg(c, 2));
        return;
    }
    set_eax(c, value == std::to_string(dword) ? dword : uint32_t(std::strtol(value.c_str(), nullptr, 10)));
}
void k_WriteProfileStringA(X86 *c) { // (app, key, string)
    const uint32_t key = arg(c, 1), text = arg(c, 2);
    if (!key) { // deleting a whole section: nothing WA relies on
        set_eax(c, 1);
        return;
    }
    const uint32_t hk = profile_key(c, arg(c, 0), true);
    if (!hk) {
        set_eax(c, 0);
        return;
    }
    uint32_t rc;
    if (!text) {
        rc = call_import(c, "ADVAPI32.dll", "RegDeleteValueA", {hk, key});
        rc = 0; // absent already is fine
    } else {
        const std::string s = gm_str(text, 4096);
        rc = call_import(c, "ADVAPI32.dll", "RegSetValueExA",
                         {hk, key, 0, REG_SZ_, text, uint32_t(s.size() + 1)});
    }
    call_import(c, "ADVAPI32.dll", "RegCloseKey", {hk});
    set_eax(c, rc == 0 ? 1 : 0);
}
void k_GetPrivateProfileIntA(X86 *c) { set_eax(c, arg(c, 2)); }
void k_GetPrivateProfileStringA(X86 *c) {
    std::string def = arg(c, 2) ? gm_str(arg(c, 2)) : "";
    uint32_t dst = arg(c, 3), sz = arg(c, 4);
    if (!dst || !sz) {
        set_eax(c, 0);
        return;
    }
    gm_put_str(dst, def.c_str(), sz);
    set_eax(c, uint32_t(std::min<size_t>(def.size(), sz - 1)));
}

// Global atoms: process-local table; integer atoms pass through.
std::map<uint16_t, std::string> &global_atoms() {
    static auto *m = new std::map<uint16_t, std::string>();
    return *m;
}
uint16_t g_next_atom = 0xc000;
uint16_t find_atom(const std::string &s) {
    for (const auto &kv : global_atoms())
        if (os_strcasecmp(kv.second.c_str(), s.c_str()) == 0)
            return kv.first;
    return 0;
}
void k_GlobalAddAtomA(X86 *c) {
    uint32_t p = arg(c, 0);
    if (!p || p < 0x10000u) {
        set_eax(c, p);
        return;
    }
    std::string s = gm_str(p, 256);
    uint16_t a = find_atom(s);
    if (!a) {
        a = g_next_atom++;
        global_atoms()[a] = s;
    }
    set_eax(c, a);
}
void k_GlobalFindAtomA(X86 *c) {
    uint32_t p = arg(c, 0);
    set_eax(c, (!p || p < 0x10000u) ? p : find_atom(gm_str(p, 256)));
}
void k_GlobalGetAtomNameA(X86 *c) {
    uint16_t a = uint16_t(arg(c, 0));
    uint32_t buf = arg(c, 1), cap = arg(c, 2);
    auto it = global_atoms().find(a);
    if (it == global_atoms().end() || !buf || !cap) {
        set_eax(c, 0);
        return;
    }
    set_eax(c, gm_put_str(buf, it->second.c_str(), cap));
}

// The former fork answered Module32* with the Process32* walk; kept as is.
void k_Module32First(X86 *c) {
    set_eax(c, call_import(c, "KERNEL32.dll", "Process32First", {arg(c, 0), arg(c, 1)}));
}
void k_Module32Next(X86 *c) {
    set_eax(c, call_import(c, "KERNEL32.dll", "Process32Next", {arg(c, 0), arg(c, 1)}));
}
void k_MoveFileExA(X86 *c) {
    set_eax(c, call_import(c, "KERNEL32.dll", "MoveFileA", {arg(c, 0), arg(c, 1)}));
}

void k_GetWindowsDirectoryA(X86 *c) {
    uint32_t buf = arg(c, 0), cap = arg(c, 1);
    const char *dir = "C:\\WINDOWS";
    const uint32_t len = 10;
    if (!buf || cap <= len) {
        set_eax(c, len + 1);
        return;
    }
    gm_put_str(buf, dir, cap);
    set_eax(c, len);
}

void k_ConvertDefaultLocale(X86 *c) {
    uint32_t lcid = arg(c, 0);
    set_eax(c, (lcid == 0x0400u || lcid == 0x0800u || lcid == 0) ? 0x0409u : lcid);
}

void k_FormatMessageA(X86 *c) {
    uint32_t flags = arg(c, 0), buf = arg(c, 4), size = arg(c, 5);
    if (!(flags & 0x00000100u /* FORMAT_MESSAGE_ALLOCATE_BUFFER */) && buf && size > 0 &&
        gm_valid(buf, 1))
        wr8(buf, 0);
    set_eax(c, 0);
}

// ANSI resource lookups through the kit's FindResourceW.
void k_FindResourceA(X86 *c) { // (hModule, lpName, lpType)
    WideCopy name(arg(c, 1)), type(arg(c, 2));
    set_eax(c, call_import(c, "KERNEL32.dll", "FindResourceW", {arg(c, 0), name.value, type.value}));
}
void k_FindResourceExA(X86 *c) { // (hModule, lpType, lpName, wLanguage): first language
    WideCopy type(arg(c, 1)), name(arg(c, 2));
    set_eax(c, call_import(c, "KERNEL32.dll", "FindResourceW", {arg(c, 0), name.value, type.value}));
}

// Kit CreateSemaphoreA leaves a stale last error on success; WA checks
// GetLastError() == ERROR_ALREADY_EXISTS after it.
void (*g_kit_CreateSemaphoreA)(X86 *) = nullptr;
void k_CreateSemaphoreA(X86 *c) {
    set_last_error(0);
    g_kit_CreateSemaphoreA(c);
}

// Thread handles: on Windows a thread holds its own reference, so the usual
// CreateThread(); CloseHandle(h); leaves the thread to run. The kit erases the
// thread object on that CloseHandle, and a thread the scheduler had not started
// yet then reads start address 0 and faults ("call to 00000000 (return=
// 0fdfff00)"), which is the hang after hosting a WormNET game. A close of a live
// thread is held back here until the thread has finished.
void (*g_kit_CreateThread)(X86 *) = nullptr;
void (*g_kit_CloseHandle)(X86 *) = nullptr;
std::vector<uint32_t> &thread_handles() { // created, not yet closed by the guest
    static auto *v = new std::vector<uint32_t>();
    return *v;
}
std::vector<uint32_t> &held_closes() { // closed by the guest, thread still alive
    static auto *v = new std::vector<uint32_t>();
    return *v;
}
void release_finished_threads(X86 *c) {
    auto &held = held_closes();
    for (size_t i = 0; i < held.size();) {
        if (guest_runtime_thread_alive(held[i])) {
            ++i;
            continue;
        }
        const uint32_t h = held[i];
        held.erase(held.begin() + long(i));
        call_import(c, "KERNEL32.dll", "CloseHandle", {h}); // the wrapper; h is no longer tracked
    }
}
void k_CreateThread(X86 *c) {
    g_kit_CreateThread(c);
    if (const uint32_t h = c->r[R_EAX])
        thread_handles().push_back(h);
}
void k_CloseHandle(X86 *c) {
    const uint32_t h = arg(c, 0);
    auto &live = thread_handles();
    auto it = std::find(live.begin(), live.end(), h);
    if (it != live.end()) {
        live.erase(it);
        if (guest_runtime_thread_alive(h)) {
            held_closes().push_back(h);
            set_eax(c, 1);
            return;
        }
    }
    g_kit_CloseHandle(c);
    if (!held_closes().empty()) {
        const uint32_t result = c->r[R_EAX];
        release_finished_threads(c);
        c->r[R_EAX] = result;
    }
}

const ImportShim g_shims[] = {
    {"KERNEL32.dll", "GlobalHandle", 1, k_GlobalHandle},
    {"KERNEL32.dll", "GlobalFlags", 1, k_GlobalFlags},
    {"KERNEL32.dll", "LocalReAlloc", 3, k_LocalReAlloc},
    {"KERNEL32.dll", "lstrcmpA", 2, k_lstrcmpA},
    {"KERNEL32.dll", "lstrcmpW", 2, k_lstrcmpW},
    {"KERNEL32.dll", "lstrcpynA", 3, k_lstrcpynA},
    {"KERNEL32.dll", "GetFileTime", 4, k_GetFileTime},
    {"KERNEL32.dll", "GetDiskFreeSpaceExA", 4, k_GetDiskFreeSpaceExA},
    {"KERNEL32.dll", "GetProfileStringA", 5, k_GetProfileStringA},
    {"KERNEL32.dll", "GetProfileIntA", 3, k_GetProfileIntA},
    {"KERNEL32.dll", "WriteProfileStringA", 3, k_WriteProfileStringA},
    {"KERNEL32.dll", "WriteProfileSectionA", 2, ret1},
    {"KERNEL32.dll", "GetPrivateProfileIntA", 4, k_GetPrivateProfileIntA},
    {"KERNEL32.dll", "GetPrivateProfileStringA", 6, k_GetPrivateProfileStringA},
    {"KERNEL32.dll", "WritePrivateProfileStringA", 4, ret1},
    {"KERNEL32.dll", "GlobalAddAtomA", 1, k_GlobalAddAtomA},
    {"KERNEL32.dll", "GlobalFindAtomA", 1, k_GlobalFindAtomA},
    {"KERNEL32.dll", "GlobalGetAtomNameA", 3, k_GlobalGetAtomNameA},
    {"KERNEL32.dll", "Module32First", 2, k_Module32First},
    {"KERNEL32.dll", "Module32Next", 2, k_Module32Next},
    {"KERNEL32.dll", "MoveFileExA", 3, k_MoveFileExA},
    {"KERNEL32.dll", "GetWindowsDirectoryA", 2, k_GetWindowsDirectoryA},
    {"KERNEL32.dll", "LockFile", 5, ret1},
    {"KERNEL32.dll", "UnlockFile", 5, ret1},
    {"KERNEL32.dll", "ConvertDefaultLocale", 1, k_ConvertDefaultLocale},
    {"KERNEL32.dll", "FormatMessageA", 7, k_FormatMessageA},
    {"KERNEL32.dll", "FindResourceA", 3, k_FindResourceA},
    {"KERNEL32.dll", "FindResourceExA", 4, k_FindResourceExA},
    // Known argument counts only (logged, return 0): keeps the stack balanced.
    {"KERNEL32.dll", "EnumResourceLanguagesA", 5, nullptr},
    {"KERNEL32.dll", "AllocConsole", 0, nullptr},
    {"KERNEL32.dll", "FreeConsole", 0, nullptr},
    {"KERNEL32.dll", "GetConsoleMode", 2, nullptr},
    {"KERNEL32.dll", "SetConsoleCP", 1, nullptr},
    {"KERNEL32.dll", "SetConsoleOutputCP", 1, nullptr},
    {"KERNEL32.dll", "WriteConsoleA", 5, nullptr},
    {"KERNEL32.dll", "WriteConsoleW", 5, nullptr},
};

} // namespace

void register_kernel32() {
    imports_register(g_shims, sizeof g_shims / sizeof g_shims[0]);
    g_kit_CreateSemaphoreA = kit_shim(g_kernel32_shims, g_kernel32_shim_count, "CreateSemaphoreA");
    if (g_kit_CreateSemaphoreA) {
        const ImportShim wrap{"KERNEL32.dll", "CreateSemaphoreA", 4, k_CreateSemaphoreA};
        imports_register(&wrap, 1);
    }
    g_kit_CreateThread = kit_shim(g_kernel32_shims, g_kernel32_shim_count, "CreateThread");
    g_kit_CloseHandle = kit_shim(g_kernel32_shims, g_kernel32_shim_count, "CloseHandle");
    if (g_kit_CreateThread && g_kit_CloseHandle) {
        const ImportShim wraps[] = {
            {"KERNEL32.dll", "CreateThread", 6, k_CreateThread},
            {"KERNEL32.dll", "CloseHandle", 1, k_CloseHandle},
        };
        imports_register(wraps, 2);
    } else
        LOGW("wa_compat: kit CreateThread/CloseHandle not found; thread handles close early");
}

} // namespace wa_compat
