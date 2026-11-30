// user32_compat.cpp - USER32 imports WA.exe uses that the stock kit lacks:
// rectangles, window properties, registered messages, text helpers, window
// text/geometry through the kit's SendMessageA/SetWindowPos, and resource or
// file bitmaps through the kit's public GDI image API. Dialog managers and the
// MFC creation hook are not here (see PROJECT_STATE.md, kit decoupling).
// Ported from the former kit fork (runtime/user32.cpp).
#include "compat.h"

#include "../assets/packed_assets.h"
#include "gdi_image.h"
#include "resources.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace wa_compat {
namespace {

// --- registered messages / clipboard formats --------------------------------
uint32_t register_name(std::map<std::string, uint32_t> &names, uint32_t &next, uint32_t p) {
    std::string s = gm_str(p);
    auto it = names.find(s);
    if (it != names.end())
        return it->second;
    return names[s] = next++;
}
void u_RegisterWindowMessageA(X86 *c) {
    static std::map<std::string, uint32_t> msgs;
    static uint32_t next = 0xC000;
    set_eax(c, register_name(msgs, next, arg(c, 0)));
}
void u_RegisterClipboardFormatA(X86 *c) {
    static std::map<std::string, uint32_t> fmts;
    static uint32_t next = 0xC400;
    set_eax(c, register_name(fmts, next, arg(c, 0)));
}

// --- window properties --------------------------------------------------------
std::map<std::pair<uint32_t, std::string>, uint32_t> &props() {
    static auto *m = new std::map<std::pair<uint32_t, std::string>, uint32_t>();
    return *m;
}
std::string prop_key(uint32_t p) { return p < 0x10000u ? "#" + std::to_string(p) : gm_str(p); }
void u_SetPropA(X86 *c) {
    props()[{arg(c, 0), prop_key(arg(c, 1))}] = arg(c, 2);
    set_eax(c, 1);
}
void u_GetPropA(X86 *c) {
    auto it = props().find({arg(c, 0), prop_key(arg(c, 1))});
    set_eax(c, it != props().end() ? it->second : 0);
}
void u_RemovePropA(X86 *c) {
    auto it = props().find({arg(c, 0), prop_key(arg(c, 1))});
    uint32_t v = 0;
    if (it != props().end()) {
        v = it->second;
        props().erase(it);
    }
    set_eax(c, v);
}

// --- character case ------------------------------------------------------------
void char_case(X86 *c, int (*fn)(int)) {
    uint32_t p = arg(c, 0);
    if (p < 0x10000u) {
        set_eax(c, uint32_t(fn(int(p & 0xffu))) & 0xffu);
        return;
    }
    for (uint32_t i = 0; i < 0x8000; i++) {
        uint8_t ch = rd8(p + i);
        if (!ch)
            break;
        wr8(p + i, uint8_t(fn(ch)));
    }
    set_eax(c, p);
}
void u_CharUpperA(X86 *c) { char_case(c, std::toupper); }
void u_CharLowerA(X86 *c) { char_case(c, std::tolower); }

// wsprintfA is cdecl: (out, fmt, ...) with the varargs right after fmt.
void u_wsprintfA(X86 *c) {
    const uint32_t va = c->r[R_ESP] + 12;
    set_eax(c, call_import(c, "USER32.dll", "wvsprintfA", {arg(c, 0), arg(c, 1), va}));
}

// --- window text and geometry through the kit's own message/position code -----
void u_GetWindowTextA(X86 *c) {
    uint32_t buf = arg(c, 1), cap = arg(c, 2);
    if (!buf || !cap) {
        set_eax(c, 0);
        return;
    }
    set_eax(c, call_import(c, "USER32.dll", "SendMessageA", {arg(c, 0), 0x000d /* WM_GETTEXT */, cap, buf}));
}
void u_GetWindowTextLengthA(X86 *c) {
    set_eax(c, call_import(c, "USER32.dll", "SendMessageA", {arg(c, 0), 0x000e /* WM_GETTEXTLENGTH */, 0, 0}));
}
void u_MoveWindow(X86 *c) { // (hWnd, X, Y, nWidth, nHeight, bRepaint)
    call_import(c, "USER32.dll", "SetWindowPos",
                {arg(c, 0), 0, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), 0x0004 /* SWP_NOZORDER */});
    set_eax(c, 1);
}
void u_GetClassNameA(X86 *c) {
    uint32_t buf = arg(c, 1), cap = arg(c, 2);
    set_eax(c, (buf && cap) ? gm_put_str(buf, "WormsArmageddon", cap) : 0);
}
void u_SetWindowsHookExA(X86 *c) { // no strings: same as the kit's W form
    set_eax(c, call_import(c, "USER32.dll", "SetWindowsHookExW", {arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)}));
}

// --- rectangles ------------------------------------------------------------------
bool rect_ok(uint32_t r) { return r && gm_valid(r, 16); }
int32_t ri(uint32_t r, int i) { return int32_t(rd32(r + 4u * uint32_t(i))); }
void wi(uint32_t r, int i, int32_t v) { wr32(r + 4u * uint32_t(i), uint32_t(v)); }
void u_PtInRect(X86 *c) {
    uint32_t r = arg(c, 0);
    int32_t x = int32_t(arg(c, 1)), y = int32_t(arg(c, 2));
    set_eax(c, rect_ok(r) && x >= ri(r, 0) && x < ri(r, 2) && y >= ri(r, 1) && y < ri(r, 3));
}
void u_CopyRect(X86 *c) {
    uint32_t d = arg(c, 0), s = arg(c, 1);
    if (!rect_ok(d) || !rect_ok(s)) {
        set_eax(c, 0);
        return;
    }
    std::memmove(g_mem + d, g_mem + s, 16);
    set_eax(c, 1);
}
void u_OffsetRect(X86 *c) {
    uint32_t r = arg(c, 0);
    int32_t dx = int32_t(arg(c, 1)), dy = int32_t(arg(c, 2));
    if (!rect_ok(r)) {
        set_eax(c, 0);
        return;
    }
    wi(r, 0, ri(r, 0) + dx), wi(r, 1, ri(r, 1) + dy), wi(r, 2, ri(r, 2) + dx), wi(r, 3, ri(r, 3) + dy);
    set_eax(c, 1);
}
void u_InflateRect(X86 *c) {
    uint32_t r = arg(c, 0);
    int32_t dx = int32_t(arg(c, 1)), dy = int32_t(arg(c, 2));
    if (!rect_ok(r)) {
        set_eax(c, 0);
        return;
    }
    wi(r, 0, ri(r, 0) - dx), wi(r, 1, ri(r, 1) - dy), wi(r, 2, ri(r, 2) + dx), wi(r, 3, ri(r, 3) + dy);
    set_eax(c, 1);
}
void u_SetRectEmpty(X86 *c) {
    uint32_t r = arg(c, 0);
    if (!rect_ok(r)) {
        set_eax(c, 0);
        return;
    }
    std::memset(g_mem + r, 0, 16);
    set_eax(c, 1);
}
void u_EqualRect(X86 *c) {
    uint32_t a = arg(c, 0), b = arg(c, 1);
    set_eax(c, rect_ok(a) && rect_ok(b) && std::memcmp(g_mem + a, g_mem + b, 16) == 0);
}
void u_SubtractRect(X86 *c) { // the former fork's approximation: dst = src1
    uint32_t d = arg(c, 0), s1 = arg(c, 1);
    if (!rect_ok(d) || !rect_ok(s1)) {
        set_eax(c, 0);
        return;
    }
    std::memmove(g_mem + d, g_mem + s1, 16);
    set_eax(c, 1);
}

// --- bitmaps -------------------------------------------------------------------------
// A DIB (BITMAPINFOHEADER + colours + bits) at `dib`, with the bits at
// dib + pixel_offset (0: right after the colour table), as a bitmap handle.
// With `section`, a DIB section created by the kit's CreateDIBSection, so the
// guest can reach the bits; otherwise a device-dependent bitmap.
uint32_t make_bitmap(X86 *c, uint32_t dib, uint32_t bytes, uint32_t pixel_offset, bool section) {
    if (!section) {
        GdiImage image;
        return gdi_decode_image(dib, bytes, &image, pixel_offset) ? gdi_image_bitmap(image) : 0;
    }
    if (bytes < 40 || rd32(dib) < 40 || rd32(dib) > bytes)
        return 0;
    const int32_t width = int32_t(rd32(dib + 4)), height = int32_t(rd32(dib + 8));
    const uint32_t bpp = rd16(dib + 14), compression = rd32(dib + 16), header = rd32(dib);
    if (width <= 0 || !height || (compression != 0 && compression != 3))
        return 0;
    uint32_t colors = rd32(dib + 32);
    if (!colors && bpp <= 8)
        colors = 1u << bpp;
    const uint32_t masks = (compression == 3 && header == 40) ? 12u : 0u;
    const uint32_t bits_off = pixel_offset ? pixel_offset : header + masks + colors * 4u;
    const uint64_t stride = ((uint64_t(width) * bpp + 31u) / 32u) * 4u;
    const uint64_t size = stride * uint64_t(height < 0 ? -int64_t(height) : height);
    if (bits_off > bytes || size > 0x10000000u)
        return 0;
    GuestTemp ppv(4);
    uint32_t h = call_import(c, "GDI32.dll", "CreateDIBSection", {0, dib, 0 /* DIB_RGB_COLORS */, ppv.addr, 0, 0});
    const uint32_t bits = h ? rd32(ppv.addr) : 0;
    if (bits) {
        const uint64_t copy = std::min<uint64_t>(size, bytes - bits_off);
        if (gm_valid(bits, uint32_t(copy)))
            std::memcpy(g_mem + bits, g_mem + dib + bits_off, size_t(copy));
    }
    return h;
}

uint32_t bitmap_resource(X86 *c, uint32_t name, bool section) {
    WideCopy wname(name);
    uint32_t bytes = 0, data = resource_data(resource_find(2 /* RT_BITMAP */, wname.value), &bytes);
    return data ? make_bitmap(c, data, bytes, 0, section) : 0;
}

// A .bmp file: BITMAPFILEHEADER (14 bytes) then the DIB.
uint32_t bitmap_file(X86 *c, uint32_t guest_path, bool section) {
    const std::string path = win32_host_path(gm_str(guest_path, 260));
    wa_assets::ensure_decoded(path); // web app files are packed until first use
    FILE *f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (!f)
        return 0;
    uint32_t h = 0;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::rewind(f);
    if (n >= 54 && n < 0x10000000L) {
        GuestTemp file{uint32_t(n)};
        if (file && std::fread(g_mem + file.addr, 1, size_t(n), f) == size_t(n) &&
            rd16(file.addr) == 0x4d42 /* BM */ && rd32(file.addr + 10) >= 54 &&
            rd32(file.addr + 10) <= uint32_t(n))
            h = make_bitmap(c, file.addr + 14, uint32_t(n) - 14, rd32(file.addr + 10) - 14, section);
    }
    std::fclose(f);
    return h;
}

void u_LoadBitmapA(X86 *c) { set_eax(c, bitmap_resource(c, arg(c, 1), false)); }

// LoadImageA(hInst, name, type, cx, cy, fuLoad)
void u_LoadImageA(X86 *c) {
    const uint32_t name = arg(c, 1), type = arg(c, 2), flags = arg(c, 5);
    const bool from_file = flags & 0x0010, section = flags & 0x2000;
    switch (type) {
    case 0: // IMAGE_BITMAP
        set_eax(c, from_file ? bitmap_file(c, name, section) : bitmap_resource(c, name, section));
        return;
    case 1: // IMAGE_ICON
        set_eax(c, from_file ? 0 : call_import(c, "USER32.dll", "LoadIconA", {arg(c, 0), name}));
        return;
    case 2: // IMAGE_CURSOR
        set_eax(c, from_file ? 0 : call_import(c, "USER32.dll", "LoadCursorA", {arg(c, 0), name}));
        return;
    default:
        set_eax(c, 0);
    }
}

void u_GetMenuCheckMarkDimensions(X86 *c) { set_eax(c, (13u << 16) | 13u); }
void u_DrawTextA(X86 *c) { set_eax(c, 16); } // line height; text is not drawn
void u_VkKeyScanA(X86 *c) { set_eax(c, arg(c, 0) & 0xffu); }
void u_OpenInputDesktop(X86 *c) { set_eax(c, 0x4445534bu); }

const ImportShim g_shims[] = {
    {"USER32.dll", "RegisterWindowMessageA", 1, u_RegisterWindowMessageA},
    {"USER32.dll", "RegisterClipboardFormatA", 1, u_RegisterClipboardFormatA},
    {"USER32.dll", "SetPropA", 3, u_SetPropA},
    {"USER32.dll", "GetPropA", 2, u_GetPropA},
    {"USER32.dll", "RemovePropA", 2, u_RemovePropA},
    {"USER32.dll", "CharUpperA", 1, u_CharUpperA},
    {"USER32.dll", "CharLowerA", 1, u_CharLowerA},
    {"USER32.dll", "wsprintfA", 0, u_wsprintfA},
    {"USER32.dll", "GetWindowTextA", 3, u_GetWindowTextA},
    {"USER32.dll", "GetWindowTextLengthA", 1, u_GetWindowTextLengthA},
    {"USER32.dll", "MoveWindow", 6, u_MoveWindow},
    {"USER32.dll", "GetClassNameA", 3, u_GetClassNameA},
    {"USER32.dll", "SetWindowsHookExA", 4, u_SetWindowsHookExA},
    {"USER32.dll", "PtInRect", 3, u_PtInRect},
    {"USER32.dll", "CopyRect", 2, u_CopyRect},
    {"USER32.dll", "OffsetRect", 3, u_OffsetRect},
    {"USER32.dll", "InflateRect", 3, u_InflateRect},
    {"USER32.dll", "SetRectEmpty", 1, u_SetRectEmpty},
    {"USER32.dll", "EqualRect", 2, u_EqualRect},
    {"USER32.dll", "SubtractRect", 3, u_SubtractRect},
    {"USER32.dll", "LoadBitmapA", 2, u_LoadBitmapA},
    {"USER32.dll", "LoadImageA", 6, u_LoadImageA},
    {"USER32.dll", "GetMenuCheckMarkDimensions", 0, u_GetMenuCheckMarkDimensions},
    {"USER32.dll", "DrawTextA", 5, u_DrawTextA},
    {"USER32.dll", "DrawTextExA", 6, u_DrawTextA},
    {"USER32.dll", "VkKeyScanA", 1, u_VkKeyScanA},
    {"USER32.dll", "OpenInputDesktop", 3, u_OpenInputDesktop},
    {"USER32.dll", "CloseDesktop", 1, ret1},
    {"USER32.dll", "WinHelpA", 4, ret1},
    {"USER32.dll", "SetKeyboardState", 1, ret1},
    {"USER32.dll", "LockWindowUpdate", 1, ret1},
    {"USER32.dll", "ChangeDisplaySettingsA", 2, ret0}, // DISP_CHANGE_SUCCESSFUL
    {"USER32.dll", "ModifyMenuA", 5, ret1},
    {"USER32.dll", "SetMenuItemBitmaps", 5, ret1},
    {"USER32.dll", "GrayStringA", 9, ret1},
    {"USER32.dll", "BringWindowToTop", 1, ret1},
    {"USER32.dll", "GetClassInfoA", 3, ret0},
    {"USER32.dll", "GetClassInfoExA", 3, ret0},
    {"USER32.dll", "GetClassLongA", 2, ret0},
    {"USER32.dll", "FlashWindow", 2, ret0},
    {"USER32.dll", "GetQueueStatus", 1, ret0},
    {"USER32.dll", "FindWindowExA", 4, ret0},
    {"USER32.dll", "ChildWindowFromPointEx", 4, ret0},
    {"USER32.dll", "TabbedTextOutA", 8, ret0},
    {"USER32.dll", "mouse_event", 5, ret0},
};

} // namespace

void register_user32() {
    for (const ImportShim &s : g_shims) {
        // A kit that fires WH_CBT hooks from CreateWindowEx (MFC needs
        // them) keeps its own SetWindowsHookExA; the stock kit only stores hooks.
        if (s.fn == u_SetWindowsHookExA &&
            kit_shim(g_user32_shims, g_user32_shim_count, "SetWindowsHookExA"))
            continue;
        imports_register(&s, 1);
    }
}

} // namespace wa_compat
