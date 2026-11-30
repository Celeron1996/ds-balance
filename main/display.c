#include "display.h"

#include "board.h"
#include "cst816.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "lcd_panel_st77916.h"
#include "st77916_vendor_init.h"

static const char *TAG = "display";

#define LCD_HOST           SPI2_HOST
#define LCD_PIXEL_CLK_HZ   (80 * 1000 * 1000)
#define LCD_SCLK_GPIO      40
#define LCD_D0_GPIO        46
#define LCD_D1_GPIO        45
#define LCD_D2_GPIO        42
#define LCD_D3_GPIO        41
#define LCD_CS_GPIO        21

#define LCD_CMD_BITS       32
#define LCD_PARAM_BITS     8
#define LCD_DRAW_BUF_LINES 40

static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_io;

static void touch_indev_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    static bool s_touch_down;
    uint16_t x = 0;
    uint16_t y = 0;
    uint8_t count = 0;

    esp_lcd_touch_handle_t tp = touch_get_handle();
    if (tp == NULL) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    esp_lcd_touch_read_data(tp);
    bool pressed = esp_lcd_touch_get_coordinates(tp, &x, &y, NULL, &count, 1);
    if (pressed && count > 0) {
        if (!s_touch_down) {
            ESP_LOGI(TAG, "touch down: %u,%u", x, y);
            s_touch_down = true;
        }
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        if (s_touch_down) {
            ESP_LOGI(TAG, "touch up");
            s_touch_down = false;
        }
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static esp_err_t touch_indev_init(void)
{
    ESP_RETURN_ON_ERROR(touch_init(), TAG, "touch init failed");

    lvgl_port_lock(0);
    lv_indev_t *indev = lv_indev_create();
    if (indev == NULL) {
        lvgl_port_unlock();
        return ESP_ERR_NO_MEM;
    }
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_indev_read);
    lvgl_port_unlock();

    ESP_LOGI(TAG, "touch input registered");
    return ESP_OK;
}

esp_err_t display_init(void)
{
    ESP_LOGI(TAG, "init QSPI bus (SCLK=%d D0=%d D1=%d D2=%d D3=%d CS=%d)",
             LCD_SCLK_GPIO, LCD_D0_GPIO, LCD_D1_GPIO, LCD_D2_GPIO, LCD_D3_GPIO, LCD_CS_GPIO);

    const spi_bus_config_t bus_cfg = {
        .sclk_io_num = LCD_SCLK_GPIO,
        .data0_io_num = LCD_D0_GPIO,
        .data1_io_num = LCD_D1_GPIO,
        .data2_io_num = LCD_D2_GPIO,
        .data3_io_num = LCD_D3_GPIO,
        .max_transfer_sz = BOARD_LCD_H_RES * LCD_DRAW_BUF_LINES * sizeof(uint16_t),
        .flags = SPICOMMON_BUSFLAG_MASTER,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO), TAG, "spi bus init failed");

    /* Release the panel from reset before talking to it (EXIO2). */
    ESP_RETURN_ON_ERROR(board_panel_hw_reset(), TAG, "panel hw reset failed");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = LCD_CS_GPIO,
        .dc_gpio_num = -1,
        .spi_mode = 0,
        .pclk_hz = 3 * 1000 * 1000,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = LCD_CMD_BITS,
        .lcd_param_bits = LCD_PARAM_BITS,
        .flags = {
            .quad_mode = 1,
        },
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &s_io),
                        TAG, "panel io init failed");

    /* The panel comes in two variants: read register 0x04 to select the
     * matching vendor initialization sequence (same check as the demo). */
    uint8_t id[4] = { 0, 0, 0, 0 };
    uint32_t read_cmd = (0x0Bu << 24) | (0x04u << 8);
    esp_err_t id_err = esp_lcd_panel_io_rx_param(s_io, read_cmd, id, sizeof(id));
    ESP_LOGI(TAG, "panel id read: %s (%02x %02x %02x %02x)", esp_err_to_name(id_err), id[0], id[1], id[2], id[3]);

    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_del(s_io), TAG, "panel io del failed");
    s_io = NULL;

    io_cfg.pclk_hz = LCD_PIXEL_CLK_HZ;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &s_io),
                        TAG, "panel io init failed");

    bool variant2 = (id[0] == 0x00 && id[1] == 0x02 && id[2] == 0x7F && id[3] == 0x7F);
    st77916_vendor_config_t vendor_cfg = {
        .init_cmds = variant2 ? vendor_specific_init_new : NULL,
        .init_cmds_size = variant2 ? sizeof(vendor_specific_init_new) / sizeof(st77916_lcd_init_cmd_t) : 0,
        .flags = {
            .use_qspi_interface = 1,
        },
    };

    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .flags = {
            .reset_active_high = 0,
        },
        .vendor_config = &vendor_cfg,
    };

    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st77916(s_io, &panel_cfg, &s_panel), TAG, "panel create failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "panel reset failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "panel init failed");
    /* The vendor demo mirrors X in the default orientation. */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(s_panel, true, false), TAG, "panel mirror failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "panel on failed");

    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "lvgl port init failed");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_io,
        .panel_handle = s_panel,
        .buffer_size = BOARD_LCD_H_RES * LCD_DRAW_BUF_LINES,
        .double_buffer = true,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .monochrome = false,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = true,
            .swap_bytes = true,
        },
    };
    ESP_RETURN_ON_FALSE(lvgl_port_add_disp(&disp_cfg) != NULL, ESP_FAIL, TAG, "add lvgl display failed");

    ESP_RETURN_ON_ERROR(touch_indev_init(), TAG, "touch init failed");

    board_set_backlight(70);
    ESP_LOGI(TAG, "LCD ready (%dx%d QSPI @ %d MHz)", BOARD_LCD_H_RES, BOARD_LCD_V_RES, LCD_PIXEL_CLK_HZ / 1000000);
    return ESP_OK;
}
