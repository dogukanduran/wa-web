// late_compat.cpp - overrides for shims the kit registers after start-up.
//
// The kit registers its DirectX COM methods in dx_register_shims(), which the
// host runs after loader_load() and therefore after install.cpp; registering
// them there would be overwritten. Every guest import call comes later still,
// so these are registered from the guest's first GetVersion() call (the MSVC
// runtime makes it first thing at start-up), after which the kit's own
// GetVersion is put back.
#include "compat.h"

namespace wa_compat {
namespace {

// IDirectSound::GetCaps(this, LPDSCAPS). The kit reports DSCAPS_PRIMARYSTEREO
// as 0x4 and DSCAPS_SECONDARYSTEREO as 0x400, which are the 8-bit flags, so
// WA sees an 8-bit mono device. Same answer with the documented values.
constexpr uint32_t DSCAPS_SIZE_ = 96;
constexpr uint32_t DSCAPS_PRIMARYSTEREO_ = 0x00000002u, DSCAPS_PRIMARY16BIT_ = 0x00000008u,
                   DSCAPS_CONTINUOUSRATE_ = 0x00000010u, DSCAPS_CERTIFIED_ = 0x00000040u,
                   DSCAPS_SECONDARYSTEREO_ = 0x00000200u, DSCAPS_SECONDARY16BIT_ = 0x00000800u;
constexpr uint32_t DSERR_INVALIDPARAM_ = 0x80070057u;
void ds_GetCaps(X86 *c) {
    uint32_t out = arg(c, 1);
    uint32_t size = (out && gm_valid(out, 4)) ? rd32(out) : 0;
    if (size < 8 || size > DSCAPS_SIZE_ || !gm_valid(out, size)) {
        set_eax(c, DSERR_INVALIDPARAM_);
        return;
    }
    std::memset(g_mem + out + 4, 0, size - 4);
    wr32(out + 4, DSCAPS_PRIMARY16BIT_ | DSCAPS_PRIMARYSTEREO_ | DSCAPS_SECONDARY16BIT_ |
                      DSCAPS_SECONDARYSTEREO_ | DSCAPS_CONTINUOUSRATE_ | DSCAPS_CERTIFIED_);
    set_eax(c, 0); // DS_OK
}

const ImportShim g_late[] = {
    {"DSOUND.dll", "IDirectSound::GetCaps", 2, ds_GetCaps},
    {"DSOUND.dll", "IDirectSound8::GetCaps", 2, ds_GetCaps},
};

void (*g_kit_GetVersion)(X86 *) = nullptr;
void late_GetVersion(X86 *c) {
    static bool done = false;
    if (!done) {
        done = true;
        imports_register(g_late, sizeof g_late / sizeof g_late[0]);
        const ImportShim kit{"KERNEL32.dll", "GetVersion", 0, g_kit_GetVersion};
        imports_register(&kit, 1);
        LOGV("wa_compat: late overrides installed");
    }
    g_kit_GetVersion(c);
}

} // namespace

void register_late() {
    g_kit_GetVersion = kit_shim(g_kernel32_shims, g_kernel32_shim_count, "GetVersion");
    if (!g_kit_GetVersion) {
        LOGW("wa_compat: no kit GetVersion; DirectX overrides are not installed");
        return;
    }
    const ImportShim hook{"KERNEL32.dll", "GetVersion", 0, late_GetVersion};
    imports_register(&hook, 1);
}

} // namespace wa_compat
