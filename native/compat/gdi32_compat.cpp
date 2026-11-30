// gdi32_compat.cpp - GDI32 imports WA.exe uses that the stock kit lacks.
// CreatePen and OffsetViewportOrgEx go through the kit's CreatePenIndirect and
// SetViewportOrgEx; mapping-mode and OpenGL pixel-format calls are inert, as
// in the former kit fork (runtime/gdi32.cpp).
#include "compat.h"

namespace wa_compat {
namespace {

void g_CreatePen(X86 *c) { // (style, width, color) -> LOGPEN
    GuestTemp pen(16);
    if (!pen) {
        set_eax(c, 0);
        return;
    }
    wr32(pen.addr + 0, arg(c, 0));
    wr32(pen.addr + 4, arg(c, 1)); // lopnWidth.x
    wr32(pen.addr + 8, 0);
    wr32(pen.addr + 12, arg(c, 2));
    set_eax(c, call_import(c, "GDI32.dll", "CreatePenIndirect", {pen.addr}));
}

void g_OffsetViewportOrgEx(X86 *c) { // (hdc, dx, dy, lpPoint)
    GuestTemp old(8);
    const uint32_t dc = arg(c, 0), out = arg(c, 3);
    if (!old || !call_import(c, "GDI32.dll", "SetViewportOrgEx", {dc, 0, 0, old.addr})) {
        set_eax(c, 0);
        return;
    }
    const int32_t x = int32_t(rd32(old.addr)), y = int32_t(rd32(old.addr + 4));
    if (out && gm_valid(out, 8)) {
        wr32(out, uint32_t(x));
        wr32(out + 4, uint32_t(y));
    }
    set_eax(c, call_import(c, "GDI32.dll", "SetViewportOrgEx",
                           {dc, uint32_t(x + int32_t(arg(c, 1))), uint32_t(y + int32_t(arg(c, 2))), 0}));
}

const ImportShim g_shims[] = {
    {"GDI32.dll", "CreatePen", 3, g_CreatePen},
    {"GDI32.dll", "OffsetViewportOrgEx", 4, g_OffsetViewportOrgEx},
    {"GDI32.dll", "SetMapMode", 2, ret1},
    {"GDI32.dll", "SetWindowExtEx", 4, ret1},
    {"GDI32.dll", "SetViewportExtEx", 4, ret1},
    {"GDI32.dll", "ScaleWindowExtEx", 6, ret1},
    {"GDI32.dll", "ScaleViewportExtEx", 6, ret1},
    {"GDI32.dll", "PtVisible", 3, ret1},
    {"GDI32.dll", "ChoosePixelFormat", 2, ret0},
    {"GDI32.dll", "SetPixelFormat", 3, ret0},
    {"GDI32.dll", "SwapBuffers", 1, ret0},
};

} // namespace

void register_gdi32() { imports_register(g_shims, sizeof g_shims / sizeof g_shims[0]); }

} // namespace wa_compat
