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

esp_err_t sdcard_init(void)
{
    /* The microSD card's CD/DAT3 line is wired to the TCA9554PWR (EXIO3,
     * named SD_CS in the schematic, TF pin 2). Keep it high and give the
     * card a short power-on pulse before talking to it. EXIO4 is the IMU
     * interrupt and is left alone. */
    exio_set(3, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(3, true);
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_LOGI(TAG, "TCA9554 output=0x%02x input=0x%02x", exio_read_reg(0x01), exio_read_reg(0x00));

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false, /* never format the user's card */
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = 40000; /* high-speed; 1-bit bus */
    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 1;
    slot_cfg.clk = SD_PIN_CLK;
    slot_cfg.cmd = SD_PIN_CMD;
    slot_cfg.d0 = SD_PIN_D0;
    slot_cfg.d1 = -1;
    slot_cfg.d2 = -1;
    slot_cfg.d3 = -1;
    slot_cfg.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    esp_err_t err = esp_vfs_fat_sdmmc_mount(SDCARD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s (animations run without files)", esp_err_to_name(err));
        s_mounted = false;
        return err;
    }

    s_mounted = true;
    ESP_LOGI(TAG, "SD mounted at %s", SDCARD_MOUNT_POINT);
    sdmmc_card_print_info(stdout, s_card);
    log_slot_files();
    return ESP_OK;
}
