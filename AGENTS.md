# AGENTS.md

Instructions for AI coding agents working on **Armageddon Recomp** (`/Users/0xbeef/armageddon`).

---

## 1. Copyright & Git Hygiene (Strict)

- `game/`, `original/`, `analysis/`, and `build/` are **git-ignored**.
- **NEVER** commit copyrighted *Worms Armageddon* binaries, assets, Ghidra listings, or lifted C output derived from `WA.exe`.
- Never bypass DRM/access controls or use pirated repacks; only use the user's legally owned DRM-free GOG.com v3.8.1 copy (`game/WA_GOG/WA.exe`, symlinked at `original/`).
- Keep all WA-specific configuration in `game.toml`, `globals.toml`, and clean-room shims/hooks.

---

## 2. Architecture (`recomp-kit`)

- `kit/` is a git submodule pinned to a frozen commit of the `dogukanduran/recomp-kit` fork (branch `wa-web`) of `veritr1x/recomp-kit`. The fork is kept only because stock upstream lacks 32-bit DirectDraw display modes that WA's default renderer needs; nothing is added to it. Treat its commit as a stable dependency. Do not edit it for Worms-specific behavior; put guest patches, overrides, configuration and compatibility code in this repository. A kit edit requires evidence of a framework-level defect and explicit user approval, and then goes upstream as a pull request, not into a fork.
- Game-owned native code lives in `native/` and is compiled into the kit's `recomp_runtime` by `mods/CMakeLists.txt` (the stock kit adds `<game>/mods` as a CMake subdirectory). Import shims there register after `imports_init()` and win over the kit's (`imports_register`: later registrations override). `native/net/wa_wsock.cpp` (Winsock over the WebSocket relay), `tools/net_relay.py` and `web/net-relay.mjs` are the multiplayer stack; `native/wa_coro.cpp` is the AI/turn coroutine bridge.
- `tools/check_kit.py` fails on any local kit change; `tools/build.py` runs it first.
- Target binary: 32-bit x86 PE `WA.exe` (GOG v3.8.1, `SHA-256: 10d8172b5761bb5a1cb4ec219fdaca5015c0b86b6638c8dbcc8f5d0618c0a8b9`).
  - `image_base = 0x00400000`, `entry_point = 0x005d8b6c`, `.text = 0x00401000..0x006194d3`.
  - Extra translator `entry_points` in `game.toml`: `[0x005d8b6c, 0x005ddccf, 0x006060f4, 0x005c4c43]` (`0x005c4c43` = `_AfxCbtFilterHook`).
- GOG v3.8.1 statically imports LEADTOOLS (`LTKRN10N.dll`, `LTFIL10N.DLL`), so the kit must keep resolving those imports, but it doesn't call them for the front end; it loads BMPs directly via `CreateFileA`/`ReadFile` (front-end sprites) and `LoadImageA(..., LR_CREATEDIBSECTION | LR_LOADFROMFILE)` (fonts, cursor, icons).
- Primary delivery target is **WebAssembly + WebGPU** (`build/cmake/web`, target `ArmageddonRecomp.js`), served via `kit/tools/web_launcher.py`. Use native `pop_headless` (`build/cmake/macos`) for fast local debugging and frame verification.

---

## 3. Build & Debugging Tips

- Always run `pop_headless` with a clean registry: `rm -f /tmp/wa_clean_reg.json && RECOMP_REGISTRY=/tmp/wa_clean_reg.json ./build/recomp/pop_headless`.
- Use `RECOMP_LOG=2` for full Win32 API call traces, and `RECOMP_WATCH=0xADDR` (with 10-frame backtrace in `kit/runtime/memory.cpp`) to catch exact memory writes.
- Emscripten link step (`ArmageddonRecomp.js`) may require writing a lockfile in Homebrew's Emscripten cache (`/opt/homebrew/Cellar/emscripten/.../cache/symbol_lists/`). Compile object files sandboxed first, then link if needed.
- Always check `STATUS.md` at the start of a new session for current progress and open issues.

---

## 4. Reverse Engineering (REA + Ghidra)

- Use the `rea` MCP server (with Ghidra configured via `GHIDRA_INSTALL_DIR`) or `build/recomp/gen/chunk_*.c` to inspect `WA.exe` entry points, MFC message handlers, DirectDraw/DirectInput setup, and indirect call targets.
- Document verified addresses and symbol names in `globals.toml`, `game.toml`, and `STATUS.md`.
- Keep persistent Ghidra project data under ignored `analysis/ghidra/`; never commit Ghidra databases or copyrighted disassembly. Reuse the configured local Ghidra project and cached decompilation. Use `tools/wa_function.py` for address/function lookups across Ghidra exports and generated C++ instead of scanning whole generated binaries.
- Record verified reusable findings in `PROJECT_STATE.md` and `STATUS.md`, with address, evidence source, confidence, and generated-code mapping where known.

---

## 5. Context & Token Hygiene

- **Redirect noisy logs:** Redirect `pop_headless` (especially with `RECOMP_LOG=2`) and `cmake` build output to `/tmp/*.log` (`> /tmp/wa.log 2>&1`), then inspect only `tail` or `rg` slices.
- **Targeted reads only:** Never read whole `build/recomp/gen/chunk_*.c` files or large docs like `kit/CHANGELOG.md`; run `rg -n` for the address/symbol first and read only the relevant function's line range.
- **Targeted `rea` calls:** Prefer `procedure_pseudo_code`, `xrefs`, and `search_procedures` over `batch_decompile` or `decompile_all`.
- **Delegate broad searches:** Use the `research` subagent for multi-file RE traces or broad `kit/` surveys to keep raw search output out of the main context.
- Keep `PROJECT_STATE.md` concise and current; check it at session start. `CLAUDE.md` mirrors these repository workflow constraints for Claude sessions.
