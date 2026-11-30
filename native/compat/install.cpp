// install.cpp - registers the game-side Win32 shims after the kit's own.
//
// imports_init() is idempotent: running it first means the loader's later call
// is a no-op and cannot overwrite these registrations (later ones win).
#include "compat.h"

namespace wa_compat {
namespace {

struct Installer {
    Installer() {
        imports_init();
        register_kernel32();
        register_advapi_winmm();
        register_user32();
        register_gdi32();
        register_misc();
        register_late();
        register_packed_assets();
    }
} g_installer;

} // namespace
} // namespace wa_compat
