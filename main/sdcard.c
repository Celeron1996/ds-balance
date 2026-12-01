#include "sdcard.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_exio.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sdcard";

#define SD_PIN_CLK 14
#define SD_PIN_CMD 17
#define SD_PIN_D0  16

const char *const sdcard_gif_slots[SDCARD_GIF_SLOT_COUNT] = {
    "normal",
    "decrease-big",
    "decrease",
    "increase-big",
    "increase",
};

static bool s_mounted;
static sdmmc_card_t *s_card;

const char *sdcard_mount_point(void)
{
    return SDCARD_MOUNT_POINT;
}

bool sdcard_mounted(void)
{
    return s_mounted;
}

bool sdcard_slot_valid(const char *slot)
{
    for (int i = 0; i < SDCARD_GIF_SLOT_COUNT; i++) {
        if (strcmp(slot, sdcard_gif_slots[i]) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_gif_name(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot != NULL && strcasecmp(dot, ".gif") == 0;
}

bool sdcard_find_gif(const char *slot, char *lv_path, size_t lv_size,
                     char *fs_path, size_t fs_size)
{
    if (!s_mounted || !sdcard_slot_valid(slot)) {
        return false;
    }

    char dir_path[64];
    snprintf(dir_path, sizeof(dir_path), SDCARD_MOUNT_POINT "/%s", slot);

    DIR *dir = opendir(dir_path);
    if (dir == NULL) {
        return false;
    }

    bool found = false;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || !is_gif_name(entry->d_name)) {
            continue;
        }
        char native[512];
        snprintf(native, sizeof(native), "%s/%s", dir_path, entry->d_name);
        struct stat st;
        if (stat(native, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        if (lv_path != NULL) {
            snprintf(lv_path, lv_size, "S:/%s/%s", slot, entry->d_name);
        }
        if (fs_path != NULL) {
            snprintf(fs_path, fs_size, "%s", native);
        }
        found = true;
        break;
    }
    closedir(dir);
    return found;
}

static void log_slot_files(void)
{
    for (int i = 0; i < SDCARD_GIF_SLOT_COUNT; i++) {
        char dir_path[64];
        snprintf(dir_path, sizeof(dir_path), SDCARD_MOUNT_POINT "/%s", sdcard_gif_slots[i]);
        if (mkdir(dir_path, 0777) != 0 && errno != EEXIST) {
            ESP_LOGW(TAG, "slot %s: cannot create %s (errno=%d)", sdcard_gif_slots[i], dir_path, errno);
            continue;
        }

        DIR *dir = opendir(dir_path);
        if (dir == NULL) {
            ESP_LOGW(TAG, "slot %s: cannot open %s (errno=%d)", sdcard_gif_slots[i], dir_path, errno);
            continue;
        }
        int count = 0;
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (entry->d_name[0] == '.' || !is_gif_name(entry->d_name)) {
                continue;
            }
            char native[512];
            snprintf(native, sizeof(native), "%s/%s", dir_path, entry->d_name);
            struct stat st;
            if (stat(native, &st) == 0) {
                ESP_LOGI(TAG, "slot %s: %s (%ld bytes)", sdcard_gif_slots[i],
                         entry->d_name, (long)st.st_size);
                count++;
            }
        }
        closedir(dir);
        if (count == 0) {
            ESP_LOGW(TAG, "slot %s: no GIF found", sdcard_gif_slots[i]);
        }
    }
}

static esp_err_t mount_card(int freq_khz)
{
    /* The microSD card's CD/DAT3 line is wired to the TCA9554PWR (EXIO3,
     * named SD_CS in the schematic, TF pin 2). Keep it high and give the
     * card a short power-on pulse before talking to it. EXIO4 is the IMU
     * interrupt and is left alone. */
    exio_set(3, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(3, true);
    vTaskDelay(pdMS_TO_TICKS(50));

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false, /* never format the user's card */
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = freq_khz;
    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 1;
    slot_cfg.clk = SD_PIN_CLK;
    slot_cfg.cmd = SD_PIN_CMD;
    slot_cfg.d0 = SD_PIN_D0;
    slot_cfg.d1 = -1;
    slot_cfg.d2 = -1;
    slot_cfg.d3 = -1;
    slot_cfg.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    s_mounted = false;
    s_card = NULL;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(SDCARD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        return err;
    }

    s_mounted = true;
    ESP_LOGI(TAG, "SD mounted at %s (%d kHz, 1-bit)", SDCARD_MOUNT_POINT, freq_khz);
    return ESP_OK;
}

static esp_err_t mount_with_fallback(void)
{
    ESP_LOGI(TAG, "TCA9554 output=0x%02x input=0x%02x", exio_read_reg(0x01), exio_read_reg(0x00));

    esp_err_t err = mount_card(40000);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount at 40 MHz failed (%s), retrying at 20 MHz", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(100));
        err = mount_card(20000);
    }
    return err;
}

esp_err_t sdcard_init(void)
{
    esp_err_t err = mount_with_fallback();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s (animations run without files)", esp_err_to_name(err));
        return err;
    }

    sdmmc_card_print_info(stdout, s_card);
    log_slot_files();
    return ESP_OK;
}

esp_err_t sdcard_remount(void)
{
    /* Only safe while no GIF file handles are open, i.e. when the card is
     * currently unmounted. Callers that show animations must reload them
     * after a successful remount. */
    if (s_mounted) {
        return ESP_OK;
    }

    ESP_LOGW(TAG, "retrying SD card mount");
    esp_err_t err = mount_with_fallback();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD remount failed: %s", esp_err_to_name(err));
        return err;
    }

    sdmmc_card_print_info(stdout, s_card);
    log_slot_files();
    return ESP_OK;
}
