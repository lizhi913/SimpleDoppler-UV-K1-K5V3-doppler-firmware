#ifndef SIM_APPS_APP_OVERLAY_H
#define SIM_APPS_APP_OVERLAY_H
#include <stdint.h>
/* Only the flash-map constants doppler.c asserts on. Values copied from
 * App/apps/app_overlay.h:64-70 (64 slots of 8 KiB at 0x102000 = 512 KiB).
 * 2026-11-28 审计：这里原来写 48u（v6 树的老值），与固件真头差 16 个槽。 */
#define APP_REGION_BASE   0x00102000u
#define APP_SLOT_STRIDE   0x00002000u
#define APP_SLOT_COUNT    64u
#define APP_SLOT_BASE(s)  (APP_REGION_BASE + (uint32_t)(s) * APP_SLOT_STRIDE)
#endif
