#include "board.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_adc/adc_cali.h"
#include "esp_check.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_exio.h"

static const char *TAG = "board";

#define LEDC_MAX_DUTY ((1 << LEDC_TIMER_13_BIT) - 1)
#define PWR_OFF_HOLD_MS 8000

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_cali_ok;

static void backlight_init(void)
{
    const gpio_config_t bk_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << BOARD_BL_GPIO,
    };
    ESP_ERROR_CHECK(gpio_config(&bk_cfg));

    const ledc_timer_config_t timer = {
        .duty_resolution = LEDC_TIMER_13_BIT,
        .freq_hz = 5000,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    const ledc_channel_config_t channel = {
        .channel = LEDC_CHANNEL_0,
        .duty = 0,
        .gpio_num = BOARD_BL_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_sel = LEDC_TIMER_0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

void board_set_backlight(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    uint32_t duty = (percent == 0) ? 0 : (LEDC_MAX_DUTY - 81u * (100u - percent));
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void battery_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    if (adc_oneshot_new_unit(&unit_cfg, &s_adc) != ESP_OK) {
        ESP_LOGW(TAG, "battery ADC init failed");
        return;
    }

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, BOARD_BAT_ADC_CHAN, &chan_cfg));

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = BOARD_BAT_ADC_CHAN,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_cali_ok = (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali) == ESP_OK);
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    const adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_cali_ok = (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali) == ESP_OK);
#else
    s_cali_ok = false;
#endif
}

float board_battery_voltage(void)
{
    if (s_adc == NULL) {
        return 0;
    }
    int raw = 0;
    if (adc_oneshot_read(s_adc, BOARD_BAT_ADC_CHAN, &raw) != ESP_OK) {
        return 0;
    }
    int mv;
    if (s_cali_ok) {
        if (adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) {
            return 0;
        }
    } else {
        mv = raw * 3300 / 4095;
    }
    /* divider ratio ~1/3, plus the vendor demo's calibration factor */
    return (float)mv * 3.0f / 1000.0f / 0.9945f;
}

void board_poweroff(void)
{
    ESP_LOGW(TAG, "power off");
    board_set_backlight(0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(BOARD_PWR_LATCH_GPIO, 0);
}

static void power_task(void *arg)
{
    int held_ms = 0;
    while (true) {
        if (gpio_get_level(BOARD_PWR_KEY_GPIO) == 0) {
            held_ms += 100;
            if (held_ms >= PWR_OFF_HOLD_MS) {
                /* Only cut the power when a battery actually feeds the board;
                 * on USB only this would kill the display but not the power. */
                if (board_battery_voltage() > 2.5f) {
                    board_poweroff();
                }
                held_ms = 0;
                vTaskDelay(pdMS_TO_TICKS(2000));
            }
        } else {
            held_ms = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t board_panel_hw_reset(void)
{
    exio_set(EXIO_LCD_RST, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(EXIO_LCD_RST, true);
    vTaskDelay(pdMS_TO_TICKS(50));
    return ESP_OK;
}

esp_err_t board_touch_hw_reset(void)
{
    exio_set(EXIO_TOUCH_RST, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(EXIO_TOUCH_RST, true);
    vTaskDelay(pdMS_TO_TICKS(50));
    return ESP_OK;
}

esp_err_t board_init(void)
{
    const gpio_config_t latch_cfg = {
        .pin_bit_mask = 1ULL << BOARD_PWR_LATCH_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&latch_cfg), TAG, "power latch config failed");
    gpio_set_level(BOARD_PWR_LATCH_GPIO, 1); /* latch battery power */

    const gpio_config_t key_cfg = {
        .pin_bit_mask = 1ULL << BOARD_PWR_KEY_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&key_cfg), TAG, "power key config failed");

    ESP_RETURN_ON_ERROR(i2c_exio_init(), TAG, "i2c/exio init failed");

    backlight_init();
    board_set_backlight(0);
    battery_init();

    xTaskCreate(power_task, "power_key", 3072, NULL, 3, NULL);

    ESP_LOGI(TAG, "board ready (LCD 360x360 ST77916, touch CST816S)");
    return ESP_OK;
}
