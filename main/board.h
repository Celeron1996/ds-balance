#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Waveshare ESP32-S3-Touch-LCD-1.85 board support:
 * power latch, LCD backlight, battery ADC and the EXIO-controlled resets. */

#define BOARD_LCD_H_RES 360
#define BOARD_LCD_V_RES 360

#define BOARD_PWR_KEY_GPIO   6   /* power key, active low */
#define BOARD_PWR_LATCH_GPIO 7   /* drive high to keep the board powered */
#define BOARD_BL_GPIO        5   /* LCD backlight (LEDC) */
#define BOARD_BAT_ADC_CHAN   7   /* ADC1 channel 7 = GPIO8, battery divider */

esp_err_t board_init(void);

void board_set_backlight(uint8_t percent);
void board_poweroff(void);

/* Battery voltage in volts; 0 when no battery / ADC unavailable. */
float board_battery_voltage(void);

/* Hardware resets through the TCA9554PWR expander. */
esp_err_t board_panel_hw_reset(void);
esp_err_t board_touch_hw_reset(void);

#ifdef __cplusplus
}
#endif
