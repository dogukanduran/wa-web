/* WA 3.8.1's LEADTOOLS 10 calls (LTKRN10N/LTFIL10N), served game-side. The
 * runtime has no LEADTOOLS, and each unimplemented import has an unknown
 * stdcall argument count, so a call drifts the guest stack and crashes WA.
 *
 * Every thunk WA imports is replaced here for every caller:
 *   L_LoadFileOffset   monochrome LTRI terrain/thumbnail (.thm, joiner map)
 *   L_ConvertFromDIB   DIB -> bitmap (map thumbnails, level colour reduction)
 *   L_ColorResBitmap   reduce to 8 bpp with an optimized palette, or to 24 bpp
 *   L_ConvertToDIB     bitmap -> GlobalAlloc'd packed DIB
 *   L_FreeBitmap
 * File import/export through LEADTOOLS (L_FileInfo, L_LoadFile, L_InitBitmap,
 * L_ResampleBitmap, L_SaveFileOffset: BMP/TGA import and CMP saving in the map
 * editor) is not implemented; those calls fail cleanly with the right
 * argument count, so WA reports the error instead of crashing.
 *
 * Bitmaps live host-side, keyed by the guest address of WA's BITMAPHANDLE.
 * WA only reaches their pixels through ConvertToDIB. All file IO and DIB
 * memory go through the guest's own Win32 imports; no kit source changes. */
#include "ltri.h"
#include "pop_mod_api.h"
POP_MOD_DECLARE_ABI();

#define LT_SUCCESS 1
#define LT_ERROR_NO_MEMORY ((uint32_t)-1)
#define LT_ERROR_INV_PARAMETER ((uint32_t)-13)
#define LT_ERROR_FILE_FORMAT ((uint32_t)-9)
#define LT_ERROR_FEATURE ((uint32_t)-14)

/* Win32 imports, called through WA's IAT. */
#define IAT_SET_FILE_POINTER 0x0061a360
#define IAT_GET_FILE_SIZE 0x0061a368
#define IAT_READ_FILE 0x0061a37c
#define IAT_GLOBAL_FREE 0x0061a380
#define IAT_GLOBAL_ALLOC 0x0061a3a4

/* The joiner's map preview loader (0044a9a0) assumes a 1920x696 terrain. */
#define TERRAIN_LOADER_CALLER 0x0044b011

typedef struct {
  uint32_t key; /* guest BITMAPHANDLE address; 0 = free slot */
  uint32_t width, height, bpp, stride;
  uint8_t *pixels; /* top-down rows, DIB row layout */
  uint32_t palette[256]; /* 0x00RRGGBB, as in an RGBQUAD */
  uint32_t colors;
} Bitmap;

static Bitmap bitmaps[16];

static uint32_t read32(const PopModApi *api, uint32_t address) {
  uint32_t value = 0;
  api->guest_read_u32(api, address, &value);
  return value;
}
static uint32_t arg(const PopModApi *api, const pop_cpu_v1 *cpu, unsigned i) {
  return read32(api, cpu->esp + 4 + 4 * i);
}
static uint32_t win32(const PopModApi *api, uint32_t iat, const uint32_t *args,
                      uint32_t count) {
  uint32_t result = 0;
  api->guest_call(api, read32(api, iat), 0, args, count, &result);
  return result;
}
/* hook_return is the only way a REPLACE hook may return: editing EIP/ESP by
 * hand is not seen as handled and the kit then runs the unimplemented import. */
static void finish(const PopModApi *api, pop_cpu_v1 *cpu, uint32_t args,
                   uint32_t result) {
  api->hook_return(api, cpu, result, args * 4);
}

static uint32_t dib_stride(uint32_t width, uint32_t bpp) {
  return (uint32_t)((((uint64_t)width * bpp + 31) / 32) * 4);
}
static Bitmap *bitmap_find(uint32_t key) {
  if (!key)
    return NULL;
  for (unsigned i = 0; i < sizeof bitmaps / sizeof *bitmaps; ++i)
    if (bitmaps[i].key == key)
      return &bitmaps[i];
  return NULL;
}
static void bitmap_clear(Bitmap *b) {
  free(b->pixels);
  memset(b, 0, sizeof *b);
}
static void bitmap_drop(uint32_t key) {
  Bitmap *b = bitmap_find(key);
  if (b)
    bitmap_clear(b);
}
/* Stores `pixels` (owned from here on) under `key`, replacing any bitmap. */
static Bitmap *bitmap_store(uint32_t key, uint32_t width, uint32_t height,
                            uint32_t bpp, uint8_t *pixels) {
  Bitmap *b = bitmap_find(key);
  if (!b)
    for (unsigned i = 0; i < sizeof bitmaps / sizeof *bitmaps && !b; ++i)
      if (!bitmaps[i].key)
        b = &bitmaps[i];
  if (!b) { /* WA leaked handles: reuse the first slot */
    b = &bitmaps[0];
  }
  bitmap_clear(b);
  b->key = key;
  b->width = width;
  b->height = height;
  b->bpp = bpp;
  b->stride = dib_stride(width, bpp);
  b->pixels = pixels;
  return b;
}
static uint32_t pixel_rgb(const Bitmap *b, uint32_t x, uint32_t y) {
  const uint8_t *row = b->pixels + (size_t)y * b->stride;
  switch (b->bpp) {
  case 1:
    return b->palette[(row[x >> 3] >> (7 - (x & 7))) & 1];
  case 4:
    return b->palette[(row[x >> 1] >> (x & 1 ? 0 : 4)) & 15];
  case 8:
    return b->palette[row[x]];
  default: {
    const uint8_t *p = row + (size_t)x * 3;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
  }
  }
}

/* --- L_LoadFileOffset(hFile, offset, size, pBitmap, bpp, order, flags,
 *                      pLoadInfo, pFileInfo): LTRI monochrome only. --------- */
static void load(const PopModApi *api, pop_cpu_v1 *cpu, PopHookInvocation *inv,
                 void *user) {
  (void)inv;
  (void)user;
  const uint32_t caller = read32(api, cpu->esp);
  const uint32_t handle = arg(api, cpu, 0), offset = arg(api, cpu, 1);
  const uint32_t requested = arg(api, cpu, 2), key = arg(api, cpu, 3);
  uint32_t size_args[] = {handle, 0};
  uint32_t size = win32(api, IAT_GET_FILE_SIZE, size_args, 2);
  uint32_t buffer = 0, result = LT_ERROR_FILE_FORMAT;
  WaLtriImage image;
  memset(&image, 0, sizeof image);
  bitmap_drop(key);
  if (!key || size == UINT32_MAX || offset >= size)
    goto done;
  uint32_t length = size - offset;
  if (requested && length > requested)
    length = requested;
  if (length > 16 * 1024 * 1024)
    goto done;
  uint32_t aligned = (length + 3) & ~3u;
  if (api->guest_alloc(api, aligned + 4, &buffer) != POP_OK)
    goto done;
  uint32_t seek_args[] = {handle, offset, 0, 0};
  if (win32(api, IAT_SET_FILE_POINTER, seek_args, 4) != offset)
    goto done;
  uint32_t read_args[] = {handle, buffer, length, buffer + aligned, 0};
  if (!win32(api, IAT_READ_FILE, read_args, 5) ||
      read32(api, buffer + aligned) != length)
    goto done;
  void *data = NULL;
  if (api->guest_ptr(api, buffer, length, &data) != POP_OK ||
      !wa_ltri_decode((const uint8_t *)data, length, &image))
    goto done;
  if (caller == TERRAIN_LOADER_CALLER &&
      (image.width != 1920 || image.height != 696))
    goto done;
  Bitmap *b = bitmap_store(key, image.width, image.height, 1, image.pixels);
  image.pixels = NULL;
  b->palette[0] = image.palette[0] & 0xffffff;
  b->palette[1] = image.palette[1] & 0xffffff;
  b->colors = 2;
  result = LT_SUCCESS;
done:
  free(image.pixels);
  if (buffer)
    api->guest_free(api, buffer);
  if (result != LT_SUCCESS)
    api->log(api, "wa.terrain: compressed terrain could not be decoded");
  finish(api, cpu, 9, result);
}

/* --- L_ConvertFromDIB(pBitmap, pBitmapInfo, pBits) ----------------------- */
static void from_dib(const PopModApi *api, pop_cpu_v1 *cpu,
                     PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  const uint32_t key = arg(api, cpu, 0), info = arg(api, cpu, 1);
  uint32_t bits = arg(api, cpu, 2), result = LT_ERROR_INV_PARAMETER;
  uint8_t *pixels = NULL;
  bitmap_drop(key);
  const uint32_t header = read32(api, info);
  const int32_t width = (int32_t)read32(api, info + 4);
  const int32_t signed_height = (int32_t)read32(api, info + 8);
  const uint32_t planes_bpp = read32(api, info + 12);
  const uint32_t bpp = planes_bpp >> 16, compression = read32(api, info + 16);
  if (!key || header < 40 || width <= 0 || !signed_height ||
      signed_height == INT32_MIN || compression != 0 ||
      (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32))
    goto done;
  const uint32_t height =
      (uint32_t)(signed_height < 0 ? -signed_height : signed_height);
  if (width > 16384 || height > 16384)
    goto done;
  uint32_t colors = 0;
  if (bpp <= 8) {
    colors = read32(api, info + 32);
    if (!colors || colors > (1u << bpp))
      colors = 1u << bpp;
  }
  if (!bits)
    bits = info + header + colors * 4;
  const uint32_t in_stride = dib_stride((uint32_t)width, bpp);
  const uint32_t out_bpp = bpp == 32 ? 24 : bpp;
  const uint32_t out_stride = dib_stride((uint32_t)width, out_bpp);
  void *view = NULL;
  if (api->guest_ptr(api, bits, in_stride * height, &view) != POP_OK) {
    result = LT_ERROR_INV_PARAMETER;
    goto done;
  }
  pixels = (uint8_t *)malloc((size_t)out_stride * height);
  if (!pixels) {
    result = LT_ERROR_NO_MEMORY;
    goto done;
  }
  for (uint32_t y = 0; y < height; ++y) {
    /* Store top-down; a positive DIB height is bottom-up. */
    const uint32_t source_row = signed_height > 0 ? height - 1 - y : y;
    const uint8_t *src = (const uint8_t *)view + (size_t)source_row * in_stride;
    uint8_t *dst = pixels + (size_t)y * out_stride;
    if (bpp != 32) {
      memcpy(dst, src, out_stride);
    } else {
      memset(dst, 0, out_stride);
      for (int32_t x = 0; x < width; ++x)
        memcpy(dst + (size_t)x * 3, src + (size_t)x * 4, 3);
    }
  }
  Bitmap *b = bitmap_store(key, (uint32_t)width, height, out_bpp, pixels);
  pixels = NULL;
  b->colors = colors;
  for (uint32_t i = 0; i < colors; ++i)
    b->palette[i] = read32(api, info + header + i * 4) & 0xffffff;
  result = LT_SUCCESS;
done:
  free(pixels);
  finish(api, cpu, 3, result);
}

/* --- colour reduction ----------------------------------------------------- */
typedef struct {
  uint32_t first, last; /* bin index range in the sorted bin list */
  uint64_t count;
} Box;

static uint32_t bin_of(uint32_t rgb) {
  return ((rgb >> 9) & 0x7c00) | ((rgb >> 6) & 0x3e0) | ((rgb >> 3) & 0x1f);
}
static int sort_channel;
static int compare_bins(const void *a, const void *b) {
  const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
  const uint32_t cx = (x >> (10 - 5 * sort_channel)) & 31;
  const uint32_t cy = (y >> (10 - 5 * sort_channel)) & 31;
  return cx < cy ? -1 : cx > cy ? 1 : (x < y ? -1 : x > y);
}

/* Median cut over a 15-bit histogram: at most `wanted` colours. */
static uint32_t median_cut(const Bitmap *src, uint32_t wanted,
                           uint32_t *out) {
  uint32_t *count = (uint32_t *)calloc(32768, sizeof *count);
  uint64_t *sum = (uint64_t *)calloc(32768 * 3, sizeof *sum);
  uint32_t *bins = (uint32_t *)malloc(32768 * sizeof *bins);
  Box *boxes = (Box *)malloc(256 * sizeof *boxes);
  uint32_t made = 0;
  if (!count || !sum || !bins || !boxes || !wanted)
    goto done;
  for (uint32_t y = 0; y < src->height; ++y)
    for (uint32_t x = 0; x < src->width; ++x) {
      const uint32_t rgb = pixel_rgb(src, x, y), bin = bin_of(rgb);
      ++count[bin];
      sum[bin * 3] += (rgb >> 16) & 255;
      sum[bin * 3 + 1] += (rgb >> 8) & 255;
      sum[bin * 3 + 2] += rgb & 255;
    }
  uint32_t used = 0;
  for (uint32_t i = 0; i < 32768; ++i)
    if (count[i])
      bins[used++] = i;
  if (!used)
    goto done;
  uint32_t nboxes = 1;
  boxes[0].first = 0;
  boxes[0].last = used - 1;
  boxes[0].count = (uint64_t)src->width * src->height;
  while (nboxes < wanted) {
    /* Split the box with the most pixels times its widest channel range. */
    int best = -1, best_channel = 0;
    uint64_t best_score = 0;
    for (uint32_t i = 0; i < nboxes; ++i) {
      if (boxes[i].first == boxes[i].last)
        continue;
      uint32_t lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
      for (uint32_t k = boxes[i].first; k <= boxes[i].last; ++k)
        for (int c = 0; c < 3; ++c) {
          const uint32_t v = (bins[k] >> (10 - 5 * c)) & 31;
          if (v < lo[c])
            lo[c] = v;
          if (v > hi[c])
            hi[c] = v;
        }
      int channel = 0;
      for (int c = 1; c < 3; ++c)
        if (hi[c] - lo[c] > hi[channel] - lo[channel])
          channel = c;
      const uint64_t score =
          boxes[i].count * (uint64_t)(hi[channel] - lo[channel] + 1);
      if (best < 0 || score > best_score) {
        best = (int)i;
        best_score = score;
        best_channel = channel;
      }
    }
    if (best < 0)
      break;
    Box *box = &boxes[best];
    sort_channel = best_channel;
    qsort(bins + box->first, box->last - box->first + 1, sizeof *bins,
          compare_bins);
    uint64_t half = box->count / 2, seen = 0;
    uint32_t split = box->first;
    while (split < box->last && seen + count[bins[split]] <= half)
      seen += count[bins[split++]];
    if (split == box->first) /* keep at least one bin on the left */
      seen += count[bins[split++]];
    Box *next = &boxes[nboxes++];
    next->first = split;
    next->last = box->last;
    next->count = box->count - seen;
    box->last = split - 1;
    box->count = seen;
  }
  for (uint32_t i = 0; i < nboxes; ++i) {
    uint64_t n = 0, r = 0, g = 0, b = 0;
    for (uint32_t k = boxes[i].first; k <= boxes[i].last; ++k) {
      n += count[bins[k]];
      r += sum[bins[k] * 3];
      g += sum[bins[k] * 3 + 1];
      b += sum[bins[k] * 3 + 2];
    }
    if (n)
      out[made++] = (uint32_t)(((r + n / 2) / n) << 16 |
                               ((g + n / 2) / n) << 8 | ((b + n / 2) / n));
  }
done:
  free(count);
  free(sum);
  free(bins);
  free(boxes);
  return made;
}

typedef struct {
  const uint32_t *palette;
  const uint8_t *usable; /* indices WA allows in the result */
  uint32_t nusable;
  int16_t cache[32768];
} Matcher;

static uint8_t nearest(Matcher *m, int r, int g, int b) {
  r = r < 0 ? 0 : r > 255 ? 255 : r;
  g = g < 0 ? 0 : g > 255 ? 255 : g;
  b = b < 0 ? 0 : b > 255 ? 255 : b;
  const uint32_t bin = ((uint32_t)r >> 3) << 10 | ((uint32_t)g >> 3) << 5 |
                       ((uint32_t)b >> 3);
  if (m->cache[bin] >= 0)
    return (uint8_t)m->cache[bin];
  const int cr = (r & ~7) | 4, cg = (g & ~7) | 4, cb = (b & ~7) | 4;
  uint32_t best = m->usable[0], best_distance = UINT32_MAX;
  for (uint32_t i = 0; i < m->nusable; ++i) {
    const uint32_t c = m->palette[m->usable[i]];
    const int dr = (int)((c >> 16) & 255) - cr, dg = (int)((c >> 8) & 255) - cg,
              db = (int)(c & 255) - cb;
    const uint32_t d = (uint32_t)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
    if (d < best_distance) {
      best_distance = d;
      best = m->usable[i];
    }
  }
  m->cache[bin] = (int16_t)best;
  return (uint8_t)best;
}

/* --- L_ColorResBitmap(pSrc, pDst, bpp, flags, pPalette, uColors, cb, user)
 * Palette flags (rgbReserved of each pPalette entry), as WA sets them:
 *   0 fixed colour the result may use, 1 entry not to be used,
 *   2 empty entry the optimized palette fills (written back to pPalette).
 * uFlags: 0x0002 optimized palette, 0x10000 Floyd-Steinberg dithering. */
static void color_res(const PopModApi *api, pop_cpu_v1 *cpu,
                      PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  const uint32_t src_key = arg(api, cpu, 0), dst_key = arg(api, cpu, 1);
  const uint32_t bpp = arg(api, cpu, 2), flags = arg(api, cpu, 3);
  const uint32_t user_palette = arg(api, cpu, 4);
  uint32_t limit = arg(api, cpu, 5), result = LT_ERROR_INV_PARAMETER;
  Bitmap *src = bitmap_find(src_key);
  uint8_t *pixels = NULL;
  Matcher *matcher = NULL;
  int16_t *errors = NULL;
  if (!src || !dst_key)
    goto done;
  const uint32_t width = src->width, height = src->height;
  if (bpp == 24) {
    const uint32_t stride = dib_stride(width, 24);
    pixels = (uint8_t *)calloc(stride, height);
    if (!pixels) {
      result = LT_ERROR_NO_MEMORY;
      goto done;
    }
    for (uint32_t y = 0; y < height; ++y)
      for (uint32_t x = 0; x < width; ++x) {
        const uint32_t rgb = pixel_rgb(src, x, y);
        uint8_t *p = pixels + (size_t)y * stride + (size_t)x * 3;
        p[0] = rgb & 255;
        p[1] = (rgb >> 8) & 255;
        p[2] = (rgb >> 16) & 255;
      }
    bitmap_store(dst_key, width, height, 24, pixels);
    pixels = NULL;
    result = LT_SUCCESS;
    goto done;
  }
  if (bpp != 8) {
    result = LT_ERROR_FEATURE;
    goto done;
  }
  if (!limit || limit > 256)
    limit = 256;
  uint32_t palette[256], entry_flags[256];
  for (uint32_t i = 0; i < 256; ++i) {
    if (user_palette) {
      const uint32_t q = read32(api, user_palette + i * 4);
      palette[i] = q & 0xffffff;
      entry_flags[i] = q >> 24;
    } else if (!(flags & 2) && src->bpp <= 8 && i < src->colors) {
      palette[i] = src->palette[i];
      entry_flags[i] = 0;
    } else {
      palette[i] = 0;
      entry_flags[i] = (flags & 2) ? 2 : 1;
    }
    if (i >= limit)
      entry_flags[i] = 1;
  }
  if (flags & 2) {
    uint32_t empty[256], nempty = 0, made[256];
    for (uint32_t i = 0; i < 256; ++i)
      if (entry_flags[i] == 2)
        empty[nempty++] = i;
    const uint32_t nmade = median_cut(src, nempty, made);
    for (uint32_t k = 0; k < nempty; ++k) {
      if (k < nmade) {
        palette[empty[k]] = made[k];
        entry_flags[empty[k]] = 0;
      } else {
        entry_flags[empty[k]] = 1; /* more slots than distinct colours */
      }
      if (user_palette)
        api->guest_write_u32(api, user_palette + empty[k] * 4,
                             palette[empty[k]]);
    }
  }
  uint8_t usable[256];
  uint32_t nusable = 0;
  for (uint32_t i = 0; i < 256; ++i)
    if (entry_flags[i] == 0)
      usable[nusable++] = (uint8_t)i;
  if (!nusable)
    goto done;
  const uint32_t stride = dib_stride(width, 8);
  pixels = (uint8_t *)calloc(stride, height);
  matcher = (Matcher *)malloc(sizeof *matcher);
  const int dither = (flags & 0xf0000) != 0;
  if (dither)
    errors = (int16_t *)calloc((size_t)(width + 2) * 2 * 3, sizeof *errors);
  if (!pixels || !matcher || (dither && !errors)) {
    result = LT_ERROR_NO_MEMORY;
    goto done;
  }
  matcher->palette = palette;
  matcher->usable = usable;
  matcher->nusable = nusable;
  memset(matcher->cache, 0xff, sizeof matcher->cache);
  for (uint32_t y = 0; y < height; ++y) {
    int16_t *here = errors ? errors + (size_t)(y & 1) * (width + 2) * 3 : NULL;
    int16_t *below =
        errors ? errors + (size_t)((y + 1) & 1) * (width + 2) * 3 : NULL;
    if (below)
      memset(below, 0, (size_t)(width + 2) * 3 * sizeof *below);
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t rgb = pixel_rgb(src, x, y);
      int r = (int)((rgb >> 16) & 255), g = (int)((rgb >> 8) & 255),
          b = (int)(rgb & 255);
      if (here) {
        r += here[(x + 1) * 3] / 16;
        g += here[(x + 1) * 3 + 1] / 16;
        b += here[(x + 1) * 3 + 2] / 16;
      }
      const uint8_t index = nearest(matcher, r, g, b);
      pixels[(size_t)y * stride + x] = index;
      if (here) {
        const uint32_t c = palette[index];
        const int e[3] = {r - (int)((c >> 16) & 255), g - (int)((c >> 8) & 255),
                          b - (int)(c & 255)};
        for (int k = 0; k < 3; ++k) {
          here[(x + 2) * 3 + k] += (int16_t)(e[k] * 7);
          below[x * 3 + k] += (int16_t)(e[k] * 3);
          below[(x + 1) * 3 + k] += (int16_t)(e[k] * 5);
          below[(x + 2) * 3 + k] += (int16_t)e[k];
        }
      }
    }
  }
  /* src may equal dst: storing replaces it only now. */
  Bitmap *dst = bitmap_store(dst_key, width, height, 8, pixels);
  pixels = NULL;
  memcpy(dst->palette, palette, sizeof palette);
  dst->colors = 256;
  result = LT_SUCCESS;
done:
  free(pixels);
  free(matcher);
  free(errors);
  finish(api, cpu, 8, result);
}

/* --- L_ConvertToDIB(pBitmap): GlobalAlloc'd packed bottom-up DIB, so the
 * guest's GlobalLock/GlobalFree own and release it normally. ------------- */
static void to_dib(const PopModApi *api, pop_cpu_v1 *cpu,
                   PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  uint32_t result = 0;
  const Bitmap *b = bitmap_find(arg(api, cpu, 0));
  if (b && b->pixels) {
    const uint32_t colors = b->bpp <= 8 ? (b->bpp == 8 ? 256 : 1u << b->bpp) : 0;
    const uint32_t bytes = b->stride * b->height, head = 40 + colors * 4;
    uint32_t args[] = {0x40 /* GMEM_ZEROINIT */, head + bytes};
    result = win32(api, IAT_GLOBAL_ALLOC, args, 2);
    void *view = NULL;
    if (result && api->guest_ptr(api, result, head + bytes, &view) == POP_OK) {
      api->guest_write_u32(api, result, 40);
      api->guest_write_u32(api, result + 4, b->width);
      api->guest_write_u32(api, result + 8, b->height);
      api->guest_write_u32(api, result + 12, 1u | (b->bpp << 16));
      api->guest_write_u32(api, result + 20, bytes);
      api->guest_write_u32(api, result + 32, colors);
      for (uint32_t i = 0; i < colors; ++i)
        api->guest_write_u32(api, result + 40 + i * 4, b->palette[i]);
      uint8_t *pixels = (uint8_t *)view + head;
      for (uint32_t y = 0; y < b->height; ++y)
        memcpy(pixels + (size_t)y * b->stride,
               b->pixels + (size_t)(b->height - 1 - y) * b->stride, b->stride);
    } else if (result) {
      uint32_t free_args[] = {result};
      win32(api, IAT_GLOBAL_FREE, free_args, 1);
      result = 0;
    }
  }
  finish(api, cpu, 1, result);
}

static void release(const PopModApi *api, pop_cpu_v1 *cpu,
                    PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  bitmap_drop(arg(api, cpu, 0));
  finish(api, cpu, 1, 0);
}

/* L_InitBitmap(pBitmap, width, height, bpp): only ever followed by L_LoadFile,
 * which fails below; drop any stale bitmap under the handle. */
static void init_bitmap(const PopModApi *api, pop_cpu_v1 *cpu,
                        PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  bitmap_drop(arg(api, cpu, 0));
  finish(api, cpu, 4, LT_SUCCESS);
}

/* Unsupported LEADTOOLS file calls: fail with the stdcall argument count WA
 * pushes (user = count), so the stack stays balanced. */
static void unsupported(const PopModApi *api, pop_cpu_v1 *cpu,
                        PopHookInvocation *inv, void *user) {
  (void)inv;
  api->log(api, "wa.terrain: unsupported LEADTOOLS file call (map editor "
                "image import/export); reporting a file format error");
  finish(api, cpu, (uint32_t)(uintptr_t)user, LT_ERROR_FILE_FORMAT);
}

PopModStatus pop_mod_init(const PopModApi *api) {
  static const struct {
    uint32_t thunk;
    PopHookFn fn;
    uintptr_t args;
  } hooks[] = {
      {0x005f0e8c, color_res, 0},   /* LTKRN ord 108 L_ColorResBitmap */
      {0x005f0e92, to_dib, 0},      /* LTKRN ord 111 L_ConvertToDIB */
      {0x005f0e98, release, 0},     /* LTKRN ord 125 L_FreeBitmap */
      {0x005f0e9e, from_dib, 0},    /* LTKRN ord 110 L_ConvertFromDIB */
      {0x005f0ea4, init_bitmap, 0}, /* LTKRN ord 134 L_InitBitmap */
      {0x005f0eaa, unsupported, 3}, /* LTKRN ord 198 L_ResampleBitmap */
      {0x005f0eb0, load, 0},        /* LTFIL ord 113 L_LoadFileOffset */
      {0x005f0eb6, unsupported, 3}, /* LTFIL ord 100 L_FileInfo */
      {0x005f0ebc, unsupported, 7}, /* LTFIL ord 102 L_LoadFile */
      {0x005f0ec2, unsupported, 10}, /* LTFIL ord 112 L_SaveFileOffset */
  };
  for (unsigned i = 0; i < sizeof hooks / sizeof *hooks; ++i) {
    uint32_t hook;
    PopModStatus status = api->hook_install_ex(
        api, hooks[i].thunk, 0, hooks[i].fn, POP_HOOK_REPLACE,
        POP_HOOK_NO_GAME_VIEW, (void *)hooks[i].args, &hook);
    if (status != POP_OK)
      return status;
  }
  return POP_OK;
}
PopModStatus pop_mod_exit(void) {
  for (unsigned i = 0; i < sizeof bitmaps / sizeof *bitmaps; ++i)
    bitmap_clear(&bitmaps[i]);
  return POP_OK;
}
