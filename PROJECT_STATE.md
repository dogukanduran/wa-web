# Project state

Updated: 2026-11-28  
Repository: `wa-web`, branch `codex/profile-offline-stutter`  
Kit: pinned submodule `dce6bc9f77f411fd5694bd5e91fdb0745436c6e0` (PR #1 pending upstream).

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
