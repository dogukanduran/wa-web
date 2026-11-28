# Project state

Last verified: 2026-11-28. Web build `1d3806517347`.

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
