#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* Must match the OTA slot size in partitions.csv (currently 7 MB). */
#define OTA_IMAGE_MAX_BYTES (7u * 1024u * 1024u)

#ifdef __cplusplus
extern "C" {
#endif

/* Streaming firmware update through the OTA_0/OTA_1 partitions.
 *
 * The web upload handler calls begin/write/finish while it receives the
 * request body. The image is written to the inactive partition; the boot
 * partition is only switched after esp_ota_end() validated the image.
 * A failed update never touches the running firmware. */

bool ota_apply_in_progress(void);

esp_err_t ota_apply_begin(size_t image_size);
esp_err_t ota_apply_write(const void *data, size_t len);
esp_err_t ota_apply_finish(void);
void ota_apply_abort(void);

/* Reboot after delay_ms without blocking the caller (used after a successful
 * update). */
void ota_schedule_restart(uint32_t delay_ms);
/* Reboot after a failed update so the normal UI returns. A new update attempt
 * cancels this pending restart automatically. */
void ota_schedule_failure_restart(uint32_t delay_ms);

/* Confirm the running image after a successful boot. Required when
 * CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE is set; otherwise the bootloader
 * rolls the image back on the next reset. Safe to call on factory/USB-flashed
 * images too (it logs and ignores the "not pending" result). */
void ota_mark_app_valid(void);

#ifdef __cplusplus
}
#endif
