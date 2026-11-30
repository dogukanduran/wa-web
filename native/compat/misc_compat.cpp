// misc_compat.cpp - SHLWAPI path helpers, COMCTL32 initialisation, inert OLE
// calls and the GOG build's steam_api.dll entry points (resolved at run time by
// WA.exe), as in the former kit fork (runtime/misc.cpp, comctl32.cpp).
#include "compat.h"

#include "../platform/os.h"

#include <cctype>
#include <string>

namespace wa_compat {
namespace {

void shlw_PathFindFileNameA(X86 *c) {
    uint32_t p = arg(c, 0);
    std::string s = gm_str(p);
    size_t pos = s.find_last_of("\\/");
    set_eax(c, pos == std::string::npos ? p : p + uint32_t(pos + 1));
}
void shlw_PathFindExtensionA(X86 *c) {
    uint32_t p = arg(c, 0);
    std::string s = gm_str(p);
    size_t slash = s.find_last_of("\\/"), dot = s.find_last_of('.');
    bool ext = dot != std::string::npos && (slash == std::string::npos || dot > slash);
    set_eax(c, p + uint32_t(ext ? dot : s.size()));
}
void shlw_PathStripToRootA(X86 *c) {
    uint32_t p = arg(c, 0);
    std::string s = gm_str(p);
    if (s.size() >= 3 && s[1] == ':' && (s[2] == '\\' || s[2] == '/')) {
        wr8(p + 3, 0);
        set_eax(c, 1);
    } else {
        set_eax(c, 0);
    }
}
void shlw_PathFileExistsA(X86 *c) {
    std::string host = win32_host_path(gm_str(arg(c, 0)));
    OsStat st{};
    set_eax(c, !host.empty() && os_stat(host.c_str(), &st) == 0);
}
void shlw_PathIsUNCA(X86 *c) {
    std::string s = gm_str(arg(c, 0));
    set_eax(c, s.size() >= 2 && s[0] == '\\' && s[1] == '\\');
}
bool wildcard(const std::string &s, const std::string &p) { // case-insensitive * and ?
    size_t si = 0, pi = 0, star = std::string::npos, ss = 0;
    while (si < s.size()) {
        if (pi < p.size() && (p[pi] == '?' || std::tolower((unsigned char)p[pi]) ==
                                                  std::tolower((unsigned char)s[si]))) {
            si++, pi++;
        } else if (pi < p.size() && p[pi] == '*') {
            star = pi++, ss = si;
        } else if (star != std::string::npos) {
            pi = star + 1, si = ++ss;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*')
        pi++;
    return pi == p.size();
}
void shlw_PathMatchSpecA(X86 *c) { set_eax(c, wildcard(gm_str(arg(c, 0)), gm_str(arg(c, 1)))); }
void shlw_ColorHLSToRGB(X86 *c) { set_eax(c, 0x00808080u); }
void shlw_ColorRGBToHLS(X86 *c) {
    if (arg(c, 1) && gm_valid(arg(c, 1), 2))
        wr16(arg(c, 1), 0);
    if (arg(c, 2) && gm_valid(arg(c, 2), 2))
        wr16(arg(c, 2), 120);
    if (arg(c, 3) && gm_valid(arg(c, 3), 2))
        wr16(arg(c, 3), 0);
    set_eax(c, 0);
}

const ImportShim g_shims[] = {
    {"SHLWAPI.dll", "PathFindFileNameA", 1, shlw_PathFindFileNameA},
    {"SHLWAPI.dll", "PathFindExtensionA", 1, shlw_PathFindExtensionA},
    {"SHLWAPI.dll", "PathStripToRootA", 1, shlw_PathStripToRootA},
    {"SHLWAPI.dll", "PathFileExistsA", 1, shlw_PathFileExistsA},
    {"SHLWAPI.dll", "PathIsUNCA", 1, shlw_PathIsUNCA},
    {"SHLWAPI.dll", "PathMatchSpecA", 2, shlw_PathMatchSpecA},
    {"SHLWAPI.dll", "ColorHLSToRGB", 3, shlw_ColorHLSToRGB},
    {"SHLWAPI.dll", "ColorRGBToHLS", 4, shlw_ColorRGBToHLS},
    {"COMCTL32.dll", "InitCommonControls", 0, ret1},
    {"COMCTL32.dll", "InitCommonControlsEx", 1, ret1},
    {"ole32.dll", "CoRegisterMessageFilter", 2, ret0},
    {"ole32.dll", "CoFreeUnusedLibraries", 0, ret0},
    {"ole32.dll", "OleFlushClipboard", 0, ret0},
    {"ole32.dll", "OleIsCurrentClipboard", 1, ret0},
    {"ole32.dll", "CoRevokeClassObject", 1, ret0},
    // GOG steam_api.dll: initialised, no restart, no interfaces (cdecl).
    {"steam_api.dll", "SteamAPI_Init", 0, ret1},
    {"steam_api.dll", "SteamAPI_RestartAppIfNecessary", 0, ret0},
    {"steam_api.dll", "SteamFriends", 0, ret0},
    {"steam_api.dll", "SteamApps", 0, ret0},
    {"steam_api.dll", "SteamUtils", 0, ret0},
    {"DDRAW.dll", "SetAppCompatData", 2, ret0},
};

} // namespace

void register_misc() { imports_register(g_shims, sizeof g_shims / sizeof g_shims[0]); }

} // namespace wa_compat
