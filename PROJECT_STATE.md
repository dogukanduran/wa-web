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
