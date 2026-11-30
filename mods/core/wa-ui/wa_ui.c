/* WA 3.8.1 Host/join-control clipping compatibility. No kit source changes. */
#include "pop_mod_api.h"
#include <stdint.h>
POP_MOD_DECLARE_ABI();
static uint32_t dialog_object, dialog_hwnd;
static uint32_t read32(const PopModApi *api, uint32_t a) {
  uint32_t v = 0;
  api->guest_read_u32(api, a, &v);
  return v;
}
static int32_t maximum(int32_t a, int32_t b) { return a > b ? a : b; }
static int32_t minimum(int32_t a, int32_t b) { return a < b ? a : b; }
/* The popup clip is popup-client relative, but its control rectangle is in
 * the lobby's drawing frame. Their already-computed parent-relative copy
 * gives the translation between those frames. Intersect in one frame and
 * derive the allocation rectangle relative to the control, as the guest
 * does on its successful layout path. */
static void layout(const PopModApi *api, pop_cpu_v1 *cpu,
                   PopHookInvocation *inv, void *user) {
  uint32_t object = cpu->ecx;
  (void)inv;
  (void)user;
  api->call_original(api, cpu->target, cpu);
  if (!dialog_hwnd || read32(api, dialog_object + 0x20) != dialog_hwnd ||
      read32(api, object + 0x94) != dialog_object + 0x74 ||
      !read32(api, object + 0x84))
    return;
  int32_t r[4], q[4], clip[4], intersection[4], allocation[4];
  for (uint32_t i = 0; i < 4; i++) {
    r[i] = (int32_t)read32(api, object + 0xc + 4 * i);
    q[i] = (int32_t)read32(api, object + 0x1c + 4 * i);
    clip[i] = (int32_t)read32(api, object + 0x2c + 4 * i);
  }
  int32_t dx = r[0] - q[0], dy = r[1] - q[1];
  for (uint32_t i = 0; i < 4; i++)
    clip[i] += (i & 1) ? dy : dx;
  intersection[0] = maximum(r[0], clip[0]);
  intersection[1] = maximum(r[1], clip[1]);
  intersection[2] = minimum(r[2], clip[2]);
  intersection[3] = minimum(r[3], clip[3]);
  if (intersection[2] <= intersection[0] ||
      intersection[3] <= intersection[1]) {
    for (uint32_t i = 0; i < 4; i++)
      api->guest_write_u32(api, object + 0x3c + 4 * i, 0);
    return;
  }
  for (uint32_t i = 0; i < 4; i++) {
    allocation[i] = intersection[i] - r[i & 1];
    api->guest_write_u32(api, object + 0x2c + 4 * i, (uint32_t)clip[i]);
    api->guest_write_u32(api, object + 0x3c + 4 * i, (uint32_t)allocation[i]);
    api->guest_write_u32(api, object + 0x4c + 4 * i, (uint32_t)intersection[i]);
  }
  api->guest_write_u32(api, object + 0x84, 0);
  api->guest_write_u32(api, dialog_object + 0x74 + 0x88, 0);
  api->guest_write_u32(api, dialog_object + 0x74 + 0x8c, 0);
}
static void init_dialog(const PopModApi *api, pop_cpu_v1 *cpu,
                        PopHookInvocation *inv, void *user) {
  (void)inv;
  (void)user;
  dialog_object = cpu->ecx;
  dialog_hwnd = read32(api, dialog_object + 0x20);
  api->call_original(api, cpu->target, cpu);
}
PopModStatus pop_mod_init(const PopModApi *api) {
  uint32_t hook;
  PopModStatus s =
      api->hook_install_ex(api, 0x0045d1d0, 0, init_dialog, POP_HOOK_REPLACE,
                           POP_HOOK_NO_GAME_VIEW, NULL, &hook);
  if (s != POP_OK)
    return s;
  s = api->hook_install_ex(api, 0x00439b50, 0, init_dialog, POP_HOOK_REPLACE,
                           POP_HOOK_NO_GAME_VIEW, NULL, &hook);
  if (s != POP_OK)
    return s;
  return api->hook_install_ex(api, 0x0040c750, 0, layout, POP_HOOK_REPLACE,
                              POP_HOOK_NO_GAME_VIEW, NULL, &hook);
}
