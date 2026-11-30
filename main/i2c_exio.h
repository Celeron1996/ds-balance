#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Main I2C bus (I2C0): SCL=GPIO10, SDA=GPIO11.
 * Devices: TCA9554PWR I/O expander @0x20, PCF85063A RTC @0x51, QMI8658 IMU @0x6B. */
#define I2C0_SCL_GPIO 10
#define I2C0_SDA_GPIO 11
#define I2C0_FREQ_HZ  400000

/* TCA9554PWR pins (1-based, matching the vendor demo) */
#define EXIO_TOUCH_RST 1
#define EXIO_LCD_RST   2

esp_err_t i2c_exio_init(void);

esp_err_t i2c0_write_reg(uint8_t addr, uint8_t reg, const uint8_t *data, size_t len);
esp_err_t i2c0_read_reg(uint8_t addr, uint8_t reg, uint8_t *data, size_t len);

/* TCA9554PWR helpers */
void exio_set(uint8_t pin, bool level);
void exio_write_reg(uint8_t reg, uint8_t value);
uint8_t exio_read_reg(uint8_t reg);

#ifdef __cplusplus
}
#endif
