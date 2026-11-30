/* WA 3.8.1's monochrome terrain loading path. All file IO and DIB ownership
 * stay with the existing guest Win32 APIs; no kit source changes. */
#include "ltri.h"
#include "pop_mod_api.h"
POP_MOD_DECLARE_ABI();

static WaLtriImage pending;
static uint32_t pending_bitmap;

static uint32_t read32(const PopModApi *api, uint32_t address) {
  uint32_t value = 0;
  api->guest_read_u32(api, address, &value);
  return value;
}
static uint32_t win32(const PopModApi *api, uint32_t iat, const uint32_t *args,
                      uint32_t count) {
  uint32_t result = 0;
  api->guest_call(api, read32(api, iat), 0, args, count, &result);
  return result;
}
/* Returns from the replaced stdcall wrapper. hook_return is the only way a
 * REPLACE hook may return: editing EIP/ESP by hand is not seen as handled, so
 * the kit ran the original - an unimplemented LEADTOOLS import with an unknown
 * argument count, which left the guest stack off and crashed a WormNET join
 * when the host's map preview was loaded. */
static void finish(const PopModApi *api, pop_cpu_v1 *cpu, uint32_t args,
                   uint32_t result) {
  api->hook_return(api, cpu, result, args * 4);
}
static void discard(void) {
  free(pending.pixels);
  memset(&pending, 0, sizeof pending);
  pending_bitmap = 0;
}
/* L_LoadFileOffset's nine-argument stdcall wrapper, scoped to the verified
 * 0044a9a0 terrain loader. The caller uses its bitmap only through the two
 * wrappers below. Other LEADTOOLS callers keep their original behavior. */
static void load(const PopModApi *api, pop_cpu_v1 *cpu, PopHookInvocation *inv,
                 void *user) {
  (void)inv;
  (void)user;
  uint32_t handle = read32(api, cpu->esp + 4);
  uint32_t offset = read32(api, cpu->esp + 8);
  uint32_t requested = read32(api, cpu->esp + 12);
  uint32_t bitmap = read32(api, cpu->esp + 16);
  uint32_t size_args[] = {handle, 0};
  uint32_t size = win32(api, 0x0061a368, size_args, 2);
  uint32_t buffer = 0, result = (uint32_t)-13;
  discard();
  if (!bitmap || size == UINT32_MAX || offset >= size)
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
  if (win32(api, 0x0061a360, seek_args, 4) != offset)
    goto done;
  uint32_t read_args[] = {handle, buffer, length, buffer + aligned, 0};
  if (!win32(api, 0x0061a37c, read_args, 5) ||
      read32(api, buffer + aligned) != length)
    goto done;
  void *data = NULL;
  if (api->guest_ptr(api, buffer, length, &data) != POP_OK ||
      !wa_ltri_decode((const uint8_t *)data, length, &pending))
    goto done;
  if (pending.width != 1920 || pending.height != 696) {
    discard();
    goto done;
  }
  pending_bitmap = bitmap;
  result = 1;
done:
  if (buffer)
    api->guest_free(api, buffer);
  if (result != 1)
    api->log(api, "wa.terrain: compressed terrain could not be decoded");
  finish(api, cpu, 9, result);
}
/* L_ConvertToDIB: allocate through GlobalAlloc so the guest's existing
 * GlobalLock/GlobalFree calls own and release the result normally. */
static void dib(const PopModApi *api, pop_cpu_v1 *cpu, PopHookInvocation *inv,
                void *user) {
  (void)inv;
  (void)user;
  uint32_t result = 0;
  if (pending_bitmap == read32(api, cpu->esp + 4) && pending.pixels) {
    uint32_t bytes = pending.stride * pending.height;
    uint32_t args[] = {0x40, bytes + 48};
    result = win32(api, 0x0061a3a4, args, 2);
    void *view = NULL;
    if (result && api->guest_ptr(api, result, bytes + 48, &view) == POP_OK) {
      api->guest_write_u32(api, result, 40);
      api->guest_write_u32(api, result + 4, pending.width);
      api->guest_write_u32(api, result + 8, pending.height);
      api->guest_write_u32(api, result + 12, 0x00010001);
      api->guest_write_u32(api, result + 20, bytes);
      api->guest_write_u32(api, result + 32, 2);
      api->guest_write_u32(api, result + 40, pending.palette[0]);
      api->guest_write_u32(api, result + 44, pending.palette[1]);
      uint8_t *pixels = (uint8_t *)view + 48;
      for (uint32_t y = 0; y < pending.height; ++y)
        memcpy(pixels + (size_t)y * pending.stride,
               pending.pixels +
                   (size_t)(pending.height - 1 - y) * pending.stride,
               pending.stride);
    } else if (result) {
      uint32_t free_args[] = {result};
      win32(api, 0x0061a380, free_args, 1);
      result = 0;
    }
  }
  finish(api, cpu, 1, result);
}
static void release(const PopModApi *api, pop_cpu_v1 *cpu,
                    PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  if (pending_bitmap == read32(api, cpu->esp + 4))
    discard();
  finish(api, cpu, 1, 0);
}
PopModStatus pop_mod_init(const PopModApi *api) {
  const uint32_t targets[] = {0x005f0eb0, 0x005f0e92, 0x005f0e98};
  const uint32_t callers[] = {0x0044b011, 0x0044b01b, 0x0044b10d};
  PopHookFn callbacks[] = {load, dib, release};
  for (unsigned i = 0; i < 3; ++i) {
    uint32_t hook;
    PopModStatus status = api->hook_install_ex(
        api, targets[i], callers[i], callbacks[i], POP_HOOK_REPLACE,
        POP_HOOK_NO_GAME_VIEW, NULL, &hook);
    if (status != POP_OK)
      return status;
  }
  return POP_OK;
}
PopModStatus pop_mod_exit(void) {
  discard();
  return POP_OK;
}
