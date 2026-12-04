# Project state

Updated: 2026-11-28  
Repository: `wa-web`, branch `codex/profile-offline-stutter`  
Kit: pinned submodule `c052cc181f6a16b2436348766be433c0aec30057` from dogukanduran/recomp-kit wa-web; sources unchanged.

## Current progress

- Offline client-side Wasm/WebGPU player and original private-file OPFS streaming retained.
- Latest upstream pull includes startup VSync defaults and WormNet tooling. This milestone does not initialize multiplayer.
- Comparable offline profiling baseline and tools are committed; stutter remains unresolved. See `STATUS.md` and `benchmarks/offline-replay-2026-11-27.json`.
- Palette fast path is included and previously verified; no whole-game FPS gain claimed.
- Ghidra 12.1.4 is installed at `/home/zabumafu/Applications/ghidra_12.1.4_PUBLIC`; reusable project/cache belongs under ignored `analysis/ghidra/`.

## Known issues

- Wasm frame-time P99 36.28 ms in the recorded replay; lock-shadow tracking and translated sprite copying dominate sampled guest CPU work.
- Full-frame WebGPU uploads/proxy waits, OPFS read latency, long-duration GPU resource lifetime, and stable minimum FPS need focused follow-up measurements.
- Kit contains prior Worms-specific changes through the pinned commit. Audit/migrate them to this repo only when functionality can be preserved and tested; do not change the submodule without explicit approval.
- Native Windows equivalence and deterministic state/audio checksums are not established.

## Last-known-good

- Release web build completed 2026-11-27 via `tools/build.py --target web`; local server returned HTTP 200 with COOP/COEP/CSP. Asset pack and streaming worker hashes matched pre-build values.
- Native and Wasm builds passed; focused dialog regression 11 checks, WebGPU/asset tests 10, frame CSV tests 3.
- Offline replay evidence is under ignored `build/evidence/stutter-profile/`; do not publish private game files or recordings.

## Next tasks

1. Establish persistent Ghidra project and use targeted export/cache queries for verified hotspots.
2. Use `tools/wa_function.py <guest-address>` to connect guest addresses to exported functions and generated translation locations; add verified mappings/findings here.
3. Benchmark one hotspot change at a time against the saved replay baseline without changing simulation/audio timing.
4. Audit kit game-specific changes and migrate only self-contained behavior into project mods/config/patches.

## WormNET Host dialog compatibility

- Reproduced Host allocation abort and invisible text in isolated browser runs; private captures/logs remain in ignored `build/diagnostics/`.
- `0040c750` compares lobby-frame control bounds against popup-client clipping bounds. Captured Password bounds (144,48)-(337,68) fit popup (0,0)-(348,122), but the corresponding lobby-frame control rectangle is incorrectly culled. This leaves allocation dimensions stale.
- Emptying the allocation rectangle prevents the abort but hides edit text. Origin changes, window moves, and reparenting were tested and rejected; they introduced further rendering/input problems. Those changes are removed from the current source.
- Verified fix in `mods/core/wa-ui/`: translate the Host control's clip to the existing drawing frame using its computed parent-relative rectangle; calculate intersection and control-local allocation bounds; preserve original window identity, position, ownership, input, and guest CPU behavior.
- Rebuilt web stamp `1d3806517347`: confirmed visible `HostCheck`, seven masked password characters, intact centered dialog/buttons, and OK sending `Game.asp?Cmd=Create&Name=HostCheck&Pwd=1` (HTTP 200). No rejected allocations, aborts or browser page errors in this qualified run. Cancel, reopen, and typing again also passed without allocation refusals, aborts or page errors. Kit source remains unchanged; full multiplayer match execution is not established.

## WormNET Host creation response

- Confirmed why OK returned to the lobby: guest HTTP parser `0046d1f0` consumes `SetGameId` only before the header terminator, but `tools/wormnet_server.py` emitted it in the body. Host state machine `004767a0` checks connection ID CString `00870cc0` and skips room setup when empty. Evidence: cached assembly exports and before/after browser captures.
- Server now returns `SetGameId: 0x<hex ID>` as an HTTP header; the guest copies from line+13. Accept `Chan` alongside `Channel` so creation stays in the selected channel. Close requests decode the echoed hexadecimal ID suffix. All changes are project-owned; no kit or WASM rebuild required.
- Three HTTP regression tests pass, including channel filtering and close ID `10` (hex, game 16). First browser retest reached the hosting room with player/team/map/start controls. Full multiplayer match execution remains unverified.
- Follow-up browser run (same WASM stamp) submitted a password-protected room, remained in the hosting room for 15 additional seconds, and Exit returned to the channel browser with `Cmd=Close&GameID=1` (HTTP 200). Captures: `build/diagnostics/hosting-room-{stable,exited}.png`. Zero page errors, aborts or rejected allocations; one guest null-target callback exception warning remains, so do not infer complete multiplayer correctness.

## Join-tab allocation regression (2026-11-29)

- Reproduced a second-tab join abort: 430,894,464-byte request, allocation stack `00439b50 → 00410060 → 00410740 → 00426780`. The user observed the same path with a different invalid size. This is a guest control bitmap allocation, not VRAM exhaustion.
- Captured joining-control bounds: drawing `(169,252)-(465,275)`, parent-relative `(11,133)-(307,156)`, popup clip `(0,0)-(324,242)`. The uncorrected path culls it and leaves allocation bounds `(235,236396544,-1979513905,215)`. Correct bounds are control-local `(0,0)-(296,23)`.
- Extended the existing project UI fix to joining initializer `00439b50`; removed temporary logging. Incremental web build `2becf860d7a7` renders the joining dialog without allocation refusal, abort or page errors.
- Server adapter maps each loopback HTTP peer back to its existing relay client's virtual IP, replacing `HostIP=recomp` in advertised games. IRC departure must not remove the hosting listing: WA leaves IRC when opening its room; explicit HTTP Close and the existing TTL own listing lifetime. Six regression tests pass.
- Connection handshake still under investigation: distinct clients and correct advertised IP verified, but the guest remains in its connection countdown. Do not claim successful joining or full matches yet. Private captures and packet logs remain in `build/diagnostics/`.

## Kit decoupling (2026-11-30)

Goal: `kit/` becomes stock upstream recomp-kit; WA code lives here. The pinned fork commit `c052cc1` adds 8 commits / ~4.7k lines over upstream `4a7da07` and is **not on upstream** (`.gitmodules` names veritr1x, so a fresh recursive clone cannot fetch it).

Done, verified (web build OK, browser boots to title, relay assigns 10.0.0.2 and game-side C logs it via `waNetDeliver`; 7 WormNET tests + JS tests pass; WormNET lobby/match not re-walked):
- `native/net/wa_wsock.cpp` (from kit `runtime/wsock.cpp`): registered after `imports_init()`, overrides kit WSOCK32/WS2_32; WSAAsyncSelect pump wraps `PeekMessageA` and posts via public `host_post_message`. JS bridge renamed `_wa_net_*` / `window.waNet`; needs no `HEAPU8` export.
- `native/wa_coro.cpp` unchanged except per-coroutine logs LOGW→LOGV. `tools/net_relay.py`, `web/net-relay.mjs` game-owned; `serve_web.py` no longer stages kit `net-relay.mjs`.
- `mods/CMakeLists.txt` adds `native/` to `recomp_runtime` (stock kit hook). `tools/check_kit.py` (CI + `tools/build.py`) rejects kit edits; `--upstream` also requires the pin on upstream main (currently fails, expected).

Fork audit — not needed by this repo (drop on repin): kit `web/` player/launcher edits and `web_launcher.py` relay (repo ships its own web app/server), `HEAPU8` export, `seh.cpp`/`memory.cpp` debug logging, headless `RECOMP_CLICK_AT`/`KEY_AT`, `present_pixels` speedup, CHANGELOG/tests. Quoted `--js-library` paths only matter because this folder name has spaces.

Fork audit — framework-level, cannot move without duplicating kit internals (upstream PR candidates): user32 dialogs/MFC WH_CBT/combo-list-button messages/sync WM_SIZE-WM_MOVE/WM_SHOWWINDOW/cursor image+warp/double-click; host SDL pointer lock + 32bpp/host-resolution modes (ddraw, present, sdl); ~35 kernel32/advapi/winmm/gdi32 APIs (nearly all are real WA.exe imports); DSCAPS stereo constants (plain bug); translator MSVC6 `mov reg,fs:[0]; push reg` SEH prologue; packed RCDF/RCWV asset decoding in kernel32/mmio (alternative: decode in `web/worker.js` at install, costs OPFS space).

### Easy group ported (2026-11-30)

`native/compat/` (registered by `install.cpp` after the kit's tables; helpers in `compat.h`): ~110 imports the stock kit lacks — kernel32 (atoms, profile strings, lstrcmp*/lstrcpynA, FindResourceA/ExA via FindResourceW, MoveFileExA, Module32*, console argcs), advapi32 (Reg*A via the kit's Reg*ExA/Reg*W; CryptoAPI RNG now OS-seeded, not fixed), winmm (mmioDescend/Ascend via mmioRead/Seek), user32 (rects, props, registered messages, wsprintfA via wvsprintfA, window text via SendMessageA, MoveWindow via SetWindowPos, LoadBitmapA/LoadImageA via resources + CreateDIBSection), gdi32 (CreatePen via CreatePenIndirect, OffsetViewportOrgEx via SetViewportOrgEx, inert mapping/pixel-format calls), shlwapi/comctl32/ole32/steam_api stubs, CreateSemaphoreA last-error wrapper (kit_shim from the exported table). `late_compat.cpp`: DirectSound GetCaps with correct stereo bits, registered from the guest's first GetVersion because dx_register_shims runs after start-up.

Verified on the current (fork-pinned) web build with these overriding the fork's versions: title → main menu → WormNET `#Intermediate` → Host dialog; late hook fires, GetCaps served game-side; no page errors (`build/diagnostics/kitdecouple/compat2-*`, `late-*`). Behaviour fix vs fork: `PathFileExistsA` returned the inverse of os_stat.

Evidence from bisecting: overriding the fork's SetWindowsHookExA (so WH_CBT no longer fires) blanks the whole front end — the MFC CBT hook is required. `LoadImageA` and `SetWindowsHookExA` defer to a kit version when one exists (packed-asset / CBT steps pending).

Not portable by wrapping (kit table not exported, would need the original): CreateDIBSection null-ppvBits, BitBlt with no source. Measure whether WA hits them before acting.

Stock-upstream build (2026-11-30): clone of upstream `4a7da07` at ignored `build/kit-upstream`, build root `build/upstream` (driver kept in the session scratchpad; not a repo tool yet). Translated with the **stock** translator and compiled + linked through CMake with all of `native/`; `kit/` and the clone unmodified. Not yet run: stock cannot read the packed (RCDF/RCWV) assets the web app stores.
- Translator: stock and fork translators produce byte-identical `gen/` (70 files) for WA.exe → the fork's MSVC6 SEH-prologue change is **not needed**.
- Spaces in the checkout path broke the stock link (unquoted `SHELL:--js-library`); `mods/CMakeLists.txt` now quotes it via `cmake_language(DEFER)` after the kit defines its host targets — no rename, no kit edit.

### Packed assets: decode in place on first open (2026-11-30)

`native/assets/packed_assets.cpp`: RCDF (zlib via kit miniz) and RCWV (IMA ADPCM → PCM WAV) files in OPFS are replaced in place by their decoded bytes the first time WA opens them (temp file + rename; dir cache invalidated). Triggers: wrapped kit CreateFileA (OPEN_EXISTING/OPEN_ALWAYS), CreateFileW (→ A, same UTF-8 path), mmioOpenA (read), our LoadImageA; FindFirst/NextFileA report decoded sizes from headers; new KERNEL32 OpenFile (stock has none). worker.js trusts only `.stamp`, so decoded files stay; a new pak reinstalls packed. `mods/CMakeLists.txt` gives pop_headless/pop_smoke the kit's miniz objects (stock links them only into recomp_app).

Verified:
- Fork-pinned build, existing profile: full walk to Host dialog; after it OPFS holds 248 plain files (47.7 MB) and 4162 still packed (170.8 MB), no temp files.
- **Stock upstream kit (unmodified) + this repo**, fresh profile installed from assets.pak: boots, decodes on first open, and the same walk reaches WormNET channel list → `#Intermediate` → Host dialog with no page errors (`build/diagnostics/kitdecouple/stock-*`). Correction: the earlier "CBT hook required" finding came from a hybrid test (our SetWindowsHookExA over the fork's, whose CreateWindowEx only fired its own list); stock does not need it for these screens.

Next: on the stock build, play an offline match / replay (mouse aiming and cursor warp, turn-end coroutines, sound) and walk options/scheme dialogs to find what is actually still missing, instead of porting the remaining fork changes blind.

### Stock-upstream gameplay check (2026-11-30)

Stock kit + this repo, browser, `build/diagnostics/kitdecouple/`:
- Replay (owned Quick CPU .WAgame via tools/profile_browser.cjs): plays to the end (~1.5 min game time, several turns, damage, terrain, HUD), audio 0 underruns, clean `ExitProcess(0)`; no SEH/coroutine errors (`replay-stock/`).
- Quick CPU match (`match-stock3/`): F1 bazooka, aim, fire, self-damage, turn end, CPU turn (wa_coro), back to player.
- In-game mouse (`match-stock5/` vs `match-fork2/`): right-click weapon panel opens with WA's cursor warp; mouse moves the cursor through the panel in both builds identically. Needs the page in front (`bringToFront`); otherwise neither build gets in-game mouse under automation. The fork's host mouse/pointer-lock changes are not needed for this.
- Both builds: the first click on the main menu is ignored under automation (not stock-specific); same `WrongDocumentError ... pointer lock` page error in both.

Difference found: with a physical gamepad connected (Xbox Series X), the **stock** build navigates menus by itself (title → main menu → Network within 30 s, no input); the fork build does not. With gamepads hidden from the page, stock behaves normally. Investigate stock pad handling vs `game.toml [controls] pad = "mapped"` (game-side setting).

Not yet tested on stock: Options/scheme/team dialogs (combo/list/button messages, dialog managers), graphics options (32 bpp / high-res modes), WormNET room creation + a second client joining, fullscreen.

### Gamepad focus, front-end controls and display modes on stock (2026-11-30)

- `web/gamepad-focus.mjs` (+ `tests/gamepad-focus.test.cjs`, wired in `web/app.js`): while the page is unfocused, `navigator.getGamepads()` returns each pad at rest under one fresh timestamp, so SDL releases held buttons and a controller used in another app no longer drives WA. Unit-tested; not reproducible under Playwright (it reports focus always) — verify by hand.
- `GetDiskFreeSpaceExA` added to `native/compat/kernel32_compat.cpp`: stock has none ("unimplemented import ... returning 0"), so WA warned about low disk space.
- Options screen, Advanced dialog (checkbox toggles), scheme/resolution dropdowns and the team editor render and respond on stock. Team editor speech/fanfare lists are empty on **both** stock and fork (banks are in `DATA/User/Speech/<bank>/`) — pre-existing directory-listing bug, not decoupling.
- WormNET Host → OK returns to the channel on **both** builds (create request reaches the server) — pre-existing with the current uncommitted server work.
- Typing into WA edit fields works on the fork, not on stock: stock registers only the "Static" class, so `CreateWindowEx("Edit")` fails (1407). Registering the system classes game-side (via the kit's RegisterClassA, DefWindowProcA as class proc) was tried and removed: results were confounded by the display issue below.
- **Display — framework gap, unresolved.** Stock DirectDraw offers only 8/16-bit modes (private table; `RECOMP_DDRAW_MODES` also rejects 32). WA's default renderer ("DirectDraw (32 bit)", `Renderer=1`) calls `SetDisplayMode(640,480,32)` on a fresh install → refused → WA enables windowed mode and exits (code 1). Reproduced on three fresh profiles (with/without gamepad). Afterwards, in WA's fallback settings (`Renderer=2`, windowed, 1024x768) the current stock build aborts at start with `SEH: unwind target has no live checkpoint (target=005b4cce)`. An earlier fresh stock run accepted `SetDisplayMode(640,480,32)` on the identical code path; not reproducible, cause unknown. Earlier stock results (menus, replay, match, mouse) therefore ran in states that a fresh install does not reach reliably. `Renderer=0` gave a blank screen. The fork avoids all of this with 32-bit modes in kit ddraw.
- Test harness note: never `bringToFront()` while the user is at the machine.

### Decision: kit stays on the frozen fork commit (2026-11-30)

User chose to keep `kit/` pinned to `c052cc1` (fork `dogukanduran/recomp-kit`, branch `wa-web`) rather than chase the 32-bit DirectDraw gap game-side. `.gitmodules` now points at that fork/branch so fresh clones and CI can fetch the pin (it is not on veritr1x). The fork is frozen: `tools/check_kit.py` (build + CI) rejects local edits; new behaviour goes in this repo. `native/` overrides keep working on the fork and remain the path to stock upstream later (`build/kit-upstream`, `build/upstream` hold the ignored stock experiment).

Final check on the fork build with all of today's code (`build/diagnostics/kitdecouple/final-fork/`): title → menu → WormNET `#Intermediate` → Host dialog, typing works ("PlayerFinal"), no page errors, no low-disk warning. Tests: gamepad-focus, stream-buffer, webgpu, 7 WormNET server tests pass.

### User test findings, triage (2026-11-30)

- **WormNET Host → OK hangs**: WA crashes after the create request: `call to 00000000 (return=0fdfff00)` on a separate stack (ESP 018b8558, all registers 0), then `SEH: unhandled exception code=c0000005`. Same crash with (A) today's build, (B) fork Winsock instead of `native/net`, (C) no `native/` code at all, (D) C without `wa-terrain` → pre-existing, not from decoupling. Matches the earlier "null-target callback" warning in the hosting room, now fatal. Next: find which host→guest callback (thread start / timer / hook / window proc) is null.
- **Relay 404 after disconnect** (fixed): `net_relay.handle_websocket` never returned True, so after a WebSocket closed `serve_web` also served `/net` as a file (404 + BrokenPipe in the log). Returns True now; WormNET server tests pass.
- **Gameplay stutter**: same replay (sha c13aee1e…), window not focused, user load on the machine: today's full build 61.8/54.2 fps, p99 36.8/37.2 ms (run 1 max 127.8 ms during first-open decoding; run 2 max 50.1 ms) ≈ the 2026-11-27 baseline (63.3 fps, p99 36.3 ms). No regression; stutter is the known pre-existing issue. First-open decoding adds one-time hitches on a fresh install.

## WormNET hosting hang fixed (thread handle lifetime)

- Symptom: after OK on the host dialog (room name/password) the game froze; log showed
  `call to 00000000 (return=0fdfff00)` then an unhandled SEH c0000005. Pre-existing (reproduced
  with no game-side native code at all).
- Cause: WA does `CreateThread(); CloseHandle(h);`. The kit's CloseHandle erases the thread
  object; a thread the cooperative scheduler had not started yet then reads start address 0
  (`thread_host_main`, kit/runtime/kernel32.cpp) and calls it from the callback sentinel.
- Fix (game side, `native/compat/kernel32_compat.cpp`): CreateThread/CloseHandle wrappers hold
  back the close of a still-alive thread (`guest_runtime_thread_alive`, exported in win32.h) and
  release it on a later CloseHandle once the thread has finished. Kit untouched.
- Verified: scripted host flow reaches the hosting lobby (no null call), screenshots in
  build/diagnostics/kitdecouple/fix/. Second-client join still untested.

## WormNET join fixed (2026-11-30)

Symptom: joining a hosted game froze the joiner on "Waiting for team information"; the
host saw the joiner. Verified fixed with two browsers (host "Player", joiner "Joiner"):
the joiner reaches the host's lobby, both players listed, chat works.

- Cause: the joiner loads the host's map preview through LEADTOOLS (LTFIL10N/LTKRN10N
  thunks 005f0eb0/005f0e92/005f0e98 in 0044a9a0). Those imports are unimplemented with an
  unknown argument count, so ESP drifted, 0044a9a0 restored garbage ESI, and 00448360 ->
  00449770 called through a null object (`call to 00000000 (return=0044998a)`); the guest
  thread died and the last frame stayed on screen.
- Fix: mods/core/wa-terrain already replaces exactly those thunks, but returned by editing
  EIP/ESP, which the hook API ignores ("neither delegated nor called hook_return; running
  the original"). It now returns with api->hook_return.
- Nicknames: WA reads/writes [NetSettings] (PlayerName etc.) with Get/WriteProfileStringA,
  which compat answered with the default and discarded. Now backed by
  HKCU\Software\Team17SoftwareLTD\WormsArmageddon\<section> (native/compat/kernel32_compat.cpp),
  so a typed nickname persists and game.toml's seed applies.
- wa_wsock.cpp: FD_READ/FD_ACCEPT re-armed after recv/accept when data remains (Win32
  semantics); socket events also posted from GetMessageA/DispatchMessageA/Sleep.
- Diagnostics kept (off unless called): Module._wa_net_debug_dump(), _wa_net_trace(1),
  _wa_debug_rd32(addr); WA_NET_DEBUG=1 for relay logging in tools/net_relay.py.
  RECOMP_WEB_PROFILING_FUNCS=ON at configure time keeps wasm function names.
- Not yet tested: starting an actual match between two players, password-protected rooms.

## Lobby map choice crash fixed: LEADTOOLS thumbnail path (2026-12-01)

- User report: "can't press Ready", "/ready, !ready don't work", joiner sees the yellow map as an invalid map.
- Reproduced with the user's own profiles: Ready works once a team is added (team/map/option changes un-ready everyone, as in WA). `/ready` and `!ready` are not WA commands. The real bug: when the host picks a built-in map (e.g. Beach) from the map dropdown, WA builds a colour thumbnail (`00448d00`, also `0043cc70` 480x174 and level colour reduction `0048d820`) through LEADTOOLS `L_ConvertFromDIB → L_ColorResBitmap → L_FreeBitmap → L_ConvertToDIB` (LTKRN ord 110/108/125/111). They were unimplemented with unknown argument counts → `memory access out of bounds`; the host's game froze (no Ready/Start possible) and the joiner never received a valid map.
- Fix (`mods/core/wa-terrain/wa_terrain.c`, kit untouched): every LEADTOOLS thunk WA imports (`005f0e8c`–`005f0ec2`) is replaced for all callers. Bitmaps are kept host-side by BITMAPHANDLE address. ColorRes implements 24 bpp expansion and 8 bpp with optimized palette (median cut) and Floyd–Steinberg (`0x10000`). Palette entry flags as WA sets them: 0 fixed usable, 1 unused, 2 empty → filled with optimized colours and written back to pPalette. LTRI loading now serves any caller (`.thm` thumbnails in `0048f2d0`), keeping the 1920x696 check only for the joiner loader `0044b011`. L_FileInfo/L_LoadFile/L_ResampleBitmap/L_SaveFileOffset (map-editor BMP/TGA import, CMP save) fail cleanly with the right stdcall arg counts (3/7/3/10); L_InitBitmap (4) succeeds as a no-op.
- Verified (web stamp `e7b226b33f6e`, two browsers from copies of the user's profiles): random map preview still reaches the joiner; host picks Beach → full-colour thumbnail on host and joiner, no errors; both add a team, both Ready, Start → match on Beach in sync. Captures in `build/diagnostics/lobby/r3-*`.
- Not yet: map-editor image import (BMP/TGA via LEADTOOLS) and saving maps that use `L_SaveFileOffset`; other built-in maps besides Beach; custom PNG maps from `User/SavedLevels`.

## Stale WormNET rooms after a tab closes (2026-12-04)

- User report: joining showed "Connection is taking a while…" forever. The joiner had picked a room ("Playeramciik", 10.0.0.2) whose host tab was already closed; the live room was another entry. A closed/reloaded tab never sends `Game.asp?Cmd=Close`, so rooms stayed listed until the 1 h TTL.
- Fix: `tools/net_relay.py` `HUB.on_disconnect` listeners run with the virtual IP when a relay WebSocket ends; `tools/serve_web.py` registers `close_game(host_ip=ip)`. IRC departure still does not remove listings (WA leaves IRC on entering its room). Test `test_closing_a_tab_removes_its_hosted_room` (real `handle_websocket` over a socketpair); 8 WormNET tests pass. No WASM rebuild.
- Also verified (two tabs, one Chrome profile, Chrome background throttling on): Ready works for host and joiner, including after 6 min in a background tab. The bulb stays off until the player has a team in the game (original WA rule). Two tabs in one profile share the saved nickname.

## Install stuck at 99% over ngrok (2026-12-04)

- Report: slow load over ngrok and a download stuck at 99%. ngrok's inspector showed every `assets.pak` (146.7 MB) transfer complete at ~2.3 MB/s (62–67 s); the stuck clients (user's Chrome and Firefox) never requested the WASM afterwards. The free ngrok plan then hit its monthly bandwidth cap (ERR_NGROK_725), about 6 fresh installs per month.
- Reproduced locally without ngrok: Chrome incognito-style context through a 2.3 MB/s throttling proxy, 2 of 4 installs hung forever. Instrumented: 13–23 `createSyncAccessHandle()` calls (files saved while music decodes on the page) never settled. The UI also froze its file counter because progress only updated on new bytes.
- Fix (`web/worker.js`): `openForWrite` waits 10 s per `createSyncAccessHandle` attempt, retries up to 5 times and closes a late handle; per-file timeouts for music decode (120 s) and saving (90 s); 30 s stall watchdog on the download stream (`StreamBuffer` `stallMs`, cancels the reader); progress keeps reporting during the install phase. Every failure now shows a message telling the user to reload. With the change, 12/12 throttled incognito installs finished in 66 s and none needed a retry (timer wakeups appear to avoid the stall; not proven). New stream-buffer test for the stall watchdog; 7 tests pass.
- Firefox (Playwright 142, Linux, private window): install completes (68 s), but there is no WebGPU, so Play shows "This browser does not support WebGPU." Use Chrome.
- Compressing the pak further barely helps (gzip −4%, brotli −8%); the data is already compressed. Speed over a tunnel is the tunnel's limit.
- Tunnel: ngrok free is capped (~1 GB/month). A Cloudflare quick tunnel (`cloudflared tunnel --protocol http2 --url http://127.0.0.1:8080`) downloads the pak in ~33 s. Use `--protocol http2`: on the default QUIC the tunnel timed out ("no recent network activity") three times in 10 min, dropping every relay WebSocket at once (players fell out of channels; a reconnect gets a new virtual IP).
