// compat.h - helpers for WA's game-side Win32 shims (native/compat/).
//
// These shims fill gaps in the stock recomp-kit without editing it. They are
// built into the kit runtime by mods/CMakeLists.txt and registered after the
// kit's own tables, so a name registered here replaces the kit's.
//
// Two ways to reuse kit behaviour without touching its private state:
//   call_import()  calls another import's shim (the kit's, or ours) through its
//                  trampoline on a fresh stack frame. This is the kit's own idiom
//                  (see GDI32 SetDIBitsToDevice -> StretchBlt in kit/runtime).
//   kit_shim()     finds the kit's original function for a name in one of the
//                  tables the kit exports (imports.h), for wrappers that keep the
//                  kit's implementation and only add to it (as kit fixture.cpp does).
#pragma once

#include "guest.h"
#include "imports.h"
#include "memory.h"
#include "win32.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>

namespace wa_compat {

// Calls dll!name with `args` (stdcall order: args[0] is the first argument)
// and returns EAX. The caller's arguments are untouched: ESP is restored.
inline uint32_t call_import(X86 *c, const char *dll, const char *name,
                            std::initializer_list<uint32_t> args) {
    const uint32_t target = imports_resolve(dll, name);
    if (!target) {
        LOGW("wa_compat: %s!%s has no trampoline", dll, name);
        return 0;
    }
    const uint32_t before = c->r[R_ESP];
    const uint32_t saved_eax = c->r[R_EAX];
    const uint32_t *vals = args.begin();
    for (size_t i = args.size(); i-- > 0;) {
        c->r[R_ESP] -= 4;
        wr32(c->r[R_ESP], vals[i]);
    }
    c->r[R_ESP] -= 4;
    wr32(c->r[R_ESP], 0); // return address slot; the shim returns to us, not to it
    imports_dispatch(c, target);
    const uint32_t result = c->r[R_EAX];
    c->r[R_ESP] = before;
    c->r[R_EAX] = saved_eax;
    return result;
}

// The kit's own shim for name in an exported table, or nullptr.
inline void (*kit_shim(const ImportShim *table, size_t count, const char *name))(X86 *) {
    for (size_t i = 0; i < count; ++i)
        if (table[i].name && std::strcmp(table[i].name, name) == 0)
            return table[i].fn;
    return nullptr;
}

// A guest heap block freed at scope exit, for strings and out-parameters
// passed to call_import.
struct GuestTemp {
    uint32_t addr = 0;
    explicit GuestTemp(uint32_t size) : addr(size ? heap_alloc(size, true) : 0) {}
    GuestTemp(const GuestTemp &) = delete;
    GuestTemp &operator=(const GuestTemp &) = delete;
    ~GuestTemp() {
        if (addr)
            heap_free(addr);
    }
    explicit operator bool() const { return addr != 0; }
};

// Guest copy of a NUL-terminated UTF-16 string made from an ANSI guest string,
// or the value itself when it is a 16-bit atom/ordinal (or null).
struct WideCopy {
    uint32_t addr = 0;
    uint32_t value = 0;
    explicit WideCopy(uint32_t ansi) : value(ansi) {
        if (ansi < 0x10000u)
            return;
        std::string s = gm_str(ansi);
        const uint32_t cap = uint32_t(s.size()) + 1;
        addr = heap_alloc(cap * 2, true);
        if (addr) {
            gm_put_wstr(addr, s, cap);
            value = addr;
        } else {
            value = 0;
        }
    }
    WideCopy(const WideCopy &) = delete;
    WideCopy &operator=(const WideCopy &) = delete;
    ~WideCopy() {
        if (addr)
            heap_free(addr);
    }
};

inline void ret0(X86 *c) { set_eax(c, 0); }
inline void ret1(X86 *c) { set_eax(c, 1); }

// Tables in each compat file, registered by install.cpp in this order.
void register_kernel32(); // kernel32_compat.cpp
void register_advapi_winmm();
void register_user32();
void register_gdi32();
void register_misc();
void register_late(); // late_compat.cpp: DirectX, after dx_register_shims
void register_packed_assets(); // ../assets/packed_assets.cpp

} // namespace wa_compat
