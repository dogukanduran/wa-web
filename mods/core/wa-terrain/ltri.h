/* Project-owned decoder for the uppercase LTRI one-bit terrain format.
 * Implemented from the behavioral format findings, not decompiled source. */
#ifndef WA_LTRI_H
#define WA_LTRI_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint32_t width, height, palette[2], stride;
  uint8_t *pixels;
} WaLtriImage;

typedef struct {
  uint16_t frequency[105];
  uint8_t symbol[105];
  uint32_t cumulative[105];
  unsigned count;
} WaLtriModel;

typedef struct {
  const uint8_t *input;
  size_t length, bit;
  uint32_t low, high, code;
  int failed;
} WaLtriReader;

static uint32_t wa_ltri_u16(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}
static uint32_t wa_ltri_u32(const uint8_t *p) {
  return wa_ltri_u16(p) | (wa_ltri_u16(p + 2) << 16);
}
static unsigned wa_ltri_bit(WaLtriReader *r) {
  if (r->bit / 8 >= r->length) {
    r->failed = 1;
    return 0;
  }
  unsigned value = (r->input[r->bit / 8] >> (7 - (r->bit & 7))) & 1;
  ++r->bit;
  return value;
}
static void wa_ltri_model_init(WaLtriModel *m, unsigned count) {
  memset(m, 0, sizeof *m);
  m->count = count;
  for (unsigned i = 1; i <= count; ++i) {
    m->frequency[i] = 1;
    m->symbol[i] = (uint8_t)(i - 1);
    m->cumulative[i - 1] = count + 1 - i;
  }
}
static int wa_ltri_symbol(WaLtriReader *r, WaLtriModel *m) {
  if (r->failed || r->high <= r->low || r->code < r->low || r->code >= r->high)
    return -1;
  uint32_t range = r->high - r->low, total = m->cumulative[0];
  uint32_t scaled =
      (uint32_t)(((uint64_t)(r->code - r->low + 1) * total - 1) / range);
  unsigned rank = 1;
  while (rank <= m->count && scaled < m->cumulative[rank])
    ++rank;
  if (rank > m->count || scaled >= m->cumulative[rank - 1])
    return -1;
  uint32_t base = r->low;
  r->high =
      base + (uint32_t)((uint64_t)range * m->cumulative[rank - 1] / total);
  r->low = base + (uint32_t)((uint64_t)range * m->cumulative[rank] / total);
  for (;;) {
    uint32_t shift;
    if (r->low >= 65536)
      shift = 65536;
    else if (r->low >= 32768 && r->high <= 98304)
      shift = 32768;
    else if (r->high <= 65536)
      shift = 0;
    else
      break;
    r->low = (r->low - shift) * 2;
    r->high = (r->high - shift) * 2;
    r->code = (r->code - shift) * 2 + wa_ltri_bit(r);
    if (r->failed)
      return -1;
  }
  int symbol = m->symbol[rank];
  if (m->cumulative[0] > 32766) {
    uint32_t cumulative = 0;
    for (unsigned i = m->count; i > 0; --i) {
      m->cumulative[i] = cumulative;
      m->frequency[i] = (uint16_t)((m->frequency[i] + 1) / 2);
      cumulative += m->frequency[i];
    }
    m->cumulative[0] = cumulative;
  }
  unsigned first = rank;
  while (first > 1 && m->frequency[first - 1] == m->frequency[rank])
    --first;
  uint8_t other = m->symbol[first];
  m->symbol[first] = m->symbol[rank];
  m->symbol[rank] = other;
  ++m->frequency[first];
  for (unsigned i = 0; i < first; ++i)
    ++m->cumulative[i];
  return symbol;
}
static int wa_ltri_run(WaLtriReader *r, WaLtriModel *m, uint32_t width) {
  uint32_t run = 0;
  for (uint32_t i = 0; i <= width / 64 + 2; ++i) {
    int symbol = wa_ltri_symbol(r, m);
    if (symbol < 0)
      return -1;
    if (symbol < 64)
      return (int)(run + (uint32_t)symbol);
    run += (uint32_t)(symbol - 63) * 64;
    if (run > width + 2560)
      return -1;
  }
  return -1;
}
static int wa_ltri_black(int32_t *edges, uint32_t *count, uint32_t capacity,
                         int32_t start, int32_t end, uint32_t width) {
  if (start < 0)
    start = 0;
  if (end > (int32_t)width)
    end = (int32_t)width;
  if (end <= start)
    return 1;
  if (*count && edges[*count] == start) {
    edges[*count] = end;
    return 1;
  }
  if (*count + 2 >= capacity - 3)
    return 0;
  edges[++*count] = start;
  edges[++*count] = end;
  return 1;
}
static void wa_ltri_fill(uint8_t *row, uint32_t start, uint32_t end) {
  while (start < end && (start & 7)) {
    row[start / 8] |= (uint8_t)(0x80u >> (start & 7));
    ++start;
  }
  uint32_t bytes = (end - start) / 8;
  if (bytes) {
    memset(row + start / 8, 255, bytes);
    start += bytes * 8;
  }
  while (start < end) {
    row[start / 8] |= (uint8_t)(0x80u >> (start & 7));
    ++start;
  }
}
static int wa_ltri_decode(const uint8_t *input, size_t length,
                          WaLtriImage *out) {
  memset(out, 0, sizeof *out);
  if (!input || length < 31 || memcmp(input, "LTRI", 4) ||
      wa_ltri_u16(input + 8) != 1 || wa_ltri_u16(input + 18) != 2 ||
      ((wa_ltri_u32(input + 4) & 0xf0) != 0 &&
       (wa_ltri_u32(input + 4) & 0xf0) != 0x40))
    return 0;
  uint32_t width = wa_ltri_u16(input + 10), height = wa_ltri_u16(input + 12);
  if (!width || !height || width > 16384 || height > 16384)
    return 0;
  uint32_t stride = ((width + 31) / 32) * 4;
  if ((uint64_t)stride * height > 64u * 1024 * 1024)
    return 0;
  WaLtriModel *models = (WaLtriModel *)calloc(83, sizeof *models);
  uint8_t *pixels = (uint8_t *)calloc(stride, height);
  uint32_t capacity = width + 8;
  int32_t *storage = (int32_t *)calloc(capacity * 2, sizeof *storage);
  int ok = 0;
  if (!models || !pixels || !storage)
    goto done;
  for (unsigned i = 0; i < 83; ++i)
    wa_ltri_model_init(&models[i], i < 81 ? 9 : 104);
  WaLtriReader r = {input + 28, length - 28, 0, 0, 131072, 0, 0};
  for (unsigned i = 0; i < 17; ++i)
    r.code = r.code * 2 + wa_ltri_bit(&r);
  int32_t *previous = storage, *current = storage + capacity;
  previous[0] = -30000;
  previous[1] = previous[2] = previous[3] = 30000;
  unsigned older = 4, recent = 4;
  for (uint32_t y = 0; y < height; ++y) {
    int32_t position = -1;
    unsigned color = 0;
    uint32_t count = 0, operations = 0;
    current[0] = -30000;
    while (position < (int32_t)width) {
      if (++operations > width * 4 + 64)
        goto done;
      int mode = wa_ltri_symbol(&r, &models[older * 9 + recent]);
      if (mode < 0)
        goto done;
      older = recent;
      recent = (unsigned)mode;
      if (!mode) {
        int run1 = wa_ltri_run(&r, &models[81 + color], width);
        int run2 = wa_ltri_run(&r, &models[82 - color], width);
        if (run1 < 0 || run2 < 0 || (!run1 && !run2))
          goto done;
        if (position < 0)
          position = 0;
        int32_t middle = position + run1;
        if (middle > (int32_t)width)
          middle = (int32_t)width;
        int32_t end = middle + run2;
        if (end > (int32_t)width)
          end = (int32_t)width;
        if (!wa_ltri_black(current, &count, capacity, color ? position : middle,
                           color ? middle : end, width))
          goto done;
        position = end;
      } else {
        uint32_t index = color ? 2 : 1;
        while (index < capacity - 1 && previous[index] <= position)
          index += 2;
        if (index >= capacity - 1)
          goto done;
        int32_t boundary = previous[index + (mode == 8)];
        if (boundary > (int32_t)width)
          boundary = (int32_t)width;
        int32_t end = boundary + (mode == 8 ? 0 : 4 - mode);
        if (end < position || end < 0)
          goto done;
        if (color &&
            !wa_ltri_black(current, &count, capacity, position, end, width))
          goto done;
        position = end;
        if (mode != 8)
          color ^= 1;
      }
    }
    uint32_t output_y = (input[4] & 0x40) ? height - 1 - y : y;
    for (uint32_t i = 1; i <= count; i += 2)
      wa_ltri_fill(pixels + (size_t)output_y * stride, (uint32_t)current[i],
                   (uint32_t)current[i + 1]);
    current[count + 1] = current[count + 2] = current[count + 3] = 30000;
    int32_t *swap = previous;
    previous = current;
    current = swap;
  }
  out->width = width;
  out->height = height;
  out->stride = stride;
  out->palette[0] = wa_ltri_u32(input + 20);
  out->palette[1] = wa_ltri_u32(input + 24);
  out->pixels = pixels;
  pixels = NULL;
  ok = 1;
done:
  free(pixels);
  free(models);
  free(storage);
  return ok;
}
#endif
