#include "i2c_exio.h"

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "i2c_exio";

#define TCA9554_ADDR 0x20
#define TCA9554_INPUT_REG  0x00
#define TCA9554_OUTPUT_REG 0x01

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_exio;

esp_err_t i2c0_write_reg(uint8_t addr, uint8_t reg, const uint8_t *data, size_t len)
{
    i2c_master_dev_handle_t dev = NULL;
    esp_err_t err = i2c_master_bus_add_device(s_bus, &(i2c_device_config_t) {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = I2C0_FREQ_HZ,
    }, &dev);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t buf[8];
    if (len > sizeof(buf) - 1) {
        i2c_master_bus_rm_device(dev);
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = reg;
    for (size_t i = 0; i < len; i++) {
        buf[1 + i] = data[i];
    }
    err = i2c_master_transmit(dev, buf, len + 1, 100);
    i2c_master_bus_rm_device(dev);
    return err;
}

esp_err_t i2c0_read_reg(uint8_t addr, uint8_t reg, uint8_t *data, size_t len)
{
    i2c_master_dev_handle_t dev = NULL;
    esp_err_t err = i2c_master_bus_add_device(s_bus, &(i2c_device_config_t) {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = I2C0_FREQ_HZ,
    }, &dev);
    if (err != ESP_OK) {
        return err;
    }
    err = i2c_master_transmit_receive(dev, &reg, 1, data, len, 100);
    i2c_master_bus_rm_device(dev);
    return err;
}

void exio_write_reg(uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = { reg, value };
    esp_err_t err = i2c_master_transmit(s_exio, buf, sizeof(buf), 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "exio write reg 0x%02x failed: %s", reg, esp_err_to_name(err));
    }
}

uint8_t exio_read_reg(uint8_t reg)
{
    uint8_t value = 0;
    esp_err_t err = i2c_master_transmit_receive(s_exio, &reg, 1, &value, 1, 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "exio read reg 0x%02x failed: %s", reg, esp_err_to_name(err));
    }
    return value;
}

void exio_set(uint8_t pin, bool level)
{
    if (pin < 1 || pin > 8) {
        return;
    }
    uint8_t value = exio_read_reg(TCA9554_OUTPUT_REG);
    if (level) {
        value |= (uint8_t)(1u << (pin - 1));
    } else {
        value &= (uint8_t)~(1u << (pin - 1));
    }
    exio_write_reg(TCA9554_OUTPUT_REG, value);
}

esp_err_t i2c_exio_init(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,
        .scl_io_num = I2C0_SCL_GPIO,
        .sda_io_num = I2C0_SDA_GPIO,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_bus), TAG, "i2c bus init failed");

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = TCA9554_ADDR,
        .scl_speed_hz = I2C0_FREQ_HZ,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_bus, &dev_cfg, &s_exio), TAG, "exio add failed");

    /* All pins output. Keep the power-on default (high) for the SD card's
     * EXIO3/EXIO4 (SD_CS / SD_D3); the LCD and touch resets are toggled
     * explicitly later. The vendor Arduino demo also leaves them high. */
    exio_write_reg(0x03, 0x00); /* configuration: output */
    exio_write_reg(TCA9554_OUTPUT_REG, 0xFF);
    vTaskDelay(pdMS_TO_TICKS(10));

    ESP_LOGI(TAG, "I2C0 ready (SCL=%d SDA=%d), TCA9554 configured", I2C0_SCL_GPIO, I2C0_SDA_GPIO);
    return ESP_OK;
}
