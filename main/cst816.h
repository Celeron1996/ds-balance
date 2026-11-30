#pragma once

#include "esp_err.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

/* CST816S capacitive touch controller (I2C1: SDA=GPIO1, SCL=GPIO3, INT=GPIO4).
 * Reset is driven through the TCA9554PWR expander (EXIO1). */
esp_err_t touch_init(void);
esp_lcd_touch_handle_t touch_get_handle(void);

/* Low level driver, mirroring the vendor demo API. */
esp_err_t esp_lcd_touch_new_i2c_cst816s(const esp_lcd_panel_io_handle_t io,
                                        const esp_lcd_touch_config_t *config,
                                        esp_lcd_touch_handle_t *tp);

#define ESP_LCD_TOUCH_IO_I2C_CST816S_ADDRESS 0x15

#ifdef __cplusplus
}
#endif
