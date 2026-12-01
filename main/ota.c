#include "ota.h"

#include <stdint.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ota";

static const esp_partition_t *s_update;
static esp_ota_handle_t s_handle;
static size_t s_expected;
static size_t s_written;
static volatile uint32_t s_restart_gen;
static volatile uint32_t s_restart_delay_ms;
static volatile bool s_restart_cancelable;
static bool s_boot_switched;

bool ota_apply_in_progress(void)
{
    return s_handle != 0;
}

esp_err_t ota_apply_begin(size_t image_size)
{
    if (s_handle != 0 || s_boot_switched) {
        return ESP_ERR_INVALID_STATE;
    }
    /* A retry must cancel the "restart after failure" task from the previous
     * attempt, otherwise it would reboot in the middle of this update. */
    if (s_restart_cancelable) {
        s_restart_gen++;
        s_restart_cancelable = false;
    }
    if (image_size == 0 || image_size > OTA_IMAGE_MAX_BYTES) {
        return ESP_ERR_INVALID_SIZE;
    }

    s_update = esp_ota_get_next_update_partition(NULL);
    if (s_update == NULL) {
        ESP_LOGE(TAG, "no OTA update partition (check partitions.csv)");
        return ESP_ERR_NOT_FOUND;
    }
    if (image_size > s_update->size) {
        ESP_LOGE(TAG, "image %u bytes does not fit in %s (%u bytes)",
                 (unsigned)image_size, s_update->label, (unsigned)s_update->size);
        return ESP_ERR_INVALID_SIZE;
    }

    /* Pass the exact size so only the required sectors are erased. */
    esp_ota_handle_t handle = 0;
    esp_err_t err = esp_ota_begin(s_update, image_size, &handle);
    if (err != ESP_OK) {
        if (handle != 0) {
            esp_ota_abort(handle);
        }
        ESP_LOGE(TAG, "esp_ota_begin(%s) failed: %s", s_update->label, esp_err_to_name(err));
        return err;
    }

    s_handle = handle;
    s_expected = image_size;
    s_written = 0;
    ESP_LOGI(TAG, "OTA started: %s, %u bytes", s_update->label, (unsigned)image_size);
    return ESP_OK;
}

esp_err_t ota_apply_write(const void *data, size_t len)
{
    if (s_handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (len == 0 || s_written + len > s_expected) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_write(s_handle, data, len);
    if (err == ESP_OK) {
        s_written += len;
    } else {
        ESP_LOGE(TAG, "esp_ota_write failed at %u/%u: %s",
                 (unsigned)s_written, (unsigned)s_expected, esp_err_to_name(err));
    }
    return err;
}

esp_err_t ota_apply_finish(void)
{
    if (s_handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_written != s_expected) {
        esp_ota_abort(s_handle);
        s_handle = 0;
        ESP_LOGE(TAG, "OTA size mismatch: wrote %u of %u", (unsigned)s_written, (unsigned)s_expected);
        return ESP_ERR_INVALID_SIZE;
    }

    /* esp_ota_end() frees the handle on both success and failure. */
    esp_ota_handle_t handle = s_handle;
    s_handle = 0;
    esp_err_t err = esp_ota_end(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "image verification failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_app_desc_t desc = {0};
    err = esp_ota_get_partition_description(s_update, &desc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot read image description: %s", esp_err_to_name(err));
        return err;
    }

    const esp_app_desc_t *running = esp_app_get_description();
    if (strncmp(desc.project_name, running->project_name, sizeof(desc.project_name)) != 0) {
        ESP_LOGE(TAG, "project mismatch: image=%s running=%s",
                 desc.project_name, running->project_name);
        return ESP_ERR_INVALID_ARG;
    }

    err = esp_ota_set_boot_partition(s_update);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        return err;
    }
    s_boot_switched = true;

    ESP_LOGW(TAG, "OTA image ready: %s %s (built %s %s), boot partition switched",
             desc.project_name, desc.version, desc.date, desc.time);
    return ESP_OK;
}

void ota_apply_abort(void)
{
    if (s_handle != 0) {
        esp_ota_abort(s_handle);
        s_handle = 0;
        ESP_LOGW(TAG, "OTA aborted; running firmware is unchanged");
    }
    s_written = 0;
    s_expected = 0;
}

static void restart_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    TickType_t start = xTaskGetTickCount();

    while (s_restart_gen == gen) {
        if ((xTaskGetTickCount() - start) >= pdMS_TO_TICKS(s_restart_delay_ms)) {
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    /* A new OTA attempt started; leave the device running. */
    ESP_LOGI(TAG, "pending restart canceled by a new update");
    vTaskDelete(NULL);
}

void ota_schedule_restart(uint32_t delay_ms)
{
    s_restart_delay_ms = delay_ms;
    s_restart_cancelable = false;
    uint32_t gen = ++s_restart_gen;

    if (xTaskCreate(restart_task, "ota_restart", 2048, (void *)(uintptr_t)gen, 5, NULL) != pdPASS) {
        ESP_LOGW(TAG, "restart task alloc failed, restarting now");
        esp_restart();
    }
}

void ota_schedule_failure_restart(uint32_t delay_ms)
{
    s_restart_delay_ms = delay_ms;
    s_restart_cancelable = true;
    uint32_t gen = ++s_restart_gen;

    if (xTaskCreate(restart_task, "ota_restart", 2048, (void *)(uintptr_t)gen, 5, NULL) != pdPASS) {
        ESP_LOGW(TAG, "restart task alloc failed, restarting now");
        esp_restart();
    }
}

void ota_mark_app_valid(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "running partition: %s", running != NULL ? running->label : "unknown");

    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "running firmware marked valid");
    } else {
        /* Factory/USB-flashed images have no pending-verify state. */
        ESP_LOGD(TAG, "mark valid returned %s (not a pending OTA image)", esp_err_to_name(err));
    }
}
