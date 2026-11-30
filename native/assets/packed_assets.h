// packed_assets.h - the web app's packed game files, decoded on first open.
//
// tools/serve_web.py packs WA's files into assets.pak and web/worker.js writes
// them to OPFS still packed:
//   RCDF: "RCDF" u32le original_size, then a zlib stream          (most files)
//   RCWV: "RCWV" u32le samples_per_channel u32le rate u16le channels u16le 0,
//         per channel {s16le predictor, u8 step index, u8 0}, then 4-bit IMA
//         ADPCM nibbles (stereo: low nibble left, high nibble right)  (.wav)
// The first time WA opens one, it is replaced in place by its decoded bytes,
// so OPFS keeps the decoded copy and later opens cost nothing. A new
// assets.pak (new .stamp) reinstalls everything packed again.
#pragma once

#include <cstdint>
#include <string>

namespace wa_assets {

// Decodes `host_path` in place if it is packed. True when the file is now
// plain (it already was, or it was decoded); false only on a failed decode.
bool ensure_decoded(const std::string &host_path);

// The decoded size of a packed file from its header, without decoding it.
bool packed_size(const std::string &host_path, uint64_t *size);

// Starts (once) a background thread that decodes every still-packed file under
// game_dir, so a match start does not stall on first opens.
void start_background_decode(const std::string &game_dir);

// Applies, on the guest thread, a directory-cache refresh the background
// decoder asked for. Called from the file-API wrappers.
void sync_dir_cache();

} // namespace wa_assets
