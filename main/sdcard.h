#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* TF/SD card (SDMMC 1-bit): CLK=GPIO14, CMD=GPIO17, D0=GPIO16.
 * Mounted at /sdcard with the IDF FATFS VFS driver. */
#define SDCARD_MOUNT_POINT "/sdcard"

/* One GIF per directory, in this fixed order. */
#define SDCARD_GIF_SLOT_COUNT 5
extern const char *const sdcard_gif_slots[SDCARD_GIF_SLOT_COUNT];

esp_err_t sdcard_init(void);
/* Retry mounting a card that was absent at boot. No-op when already mounted. */
esp_err_t sdcard_remount(void);
bool sdcard_mounted(void);

/* Find the first *.gif in /sdcard/<slot>/.
 * lv_path receives an LVGL FS path like "S:/normal/anim.gif".
 * fs_path (optional) receives the native path like "/sdcard/normal/anim.gif". */
bool sdcard_find_gif(const char *slot, char *lv_path, size_t lv_size,
                     char *fs_path, size_t fs_size);

bool sdcard_slot_valid(const char *slot);

#ifdef __cplusplus
}
#endif
