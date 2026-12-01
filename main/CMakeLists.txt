idf_component_register(
    SRCS
        "main.c"
        "display.c"
        "board.c"
        "sdcard.c"
        "i2c_exio.c"
        "cst816.c"
        "esp_lcd_touch.c"
        "lcd_panel_st77916.c"
        "button.c"
        "config_store.c"
        "wifi_mgr.c"
        "webserver.c"
        "balance.c"
        "ntp_time.c"
        "ui.c"
        "ota.c"
    INCLUDE_DIRS
        "."
    EMBED_FILES
        "currency_cny.bin"
        "currency_usd.bin"
    EMBED_TXTFILES
        "deepseek_ca.pem"
    REQUIRES
        esp_wifi
        esp_netif
        esp_event
        nvs_flash
        esp_http_client
        esp_http_server
        esp-tls
        mbedtls
        json
        lwip
        driver
        esp_lcd
        app_update
        esp_app_format
        esp_adc
        esp_timer
        fatfs
        sdmmc
        esp_driver_sdmmc
)

# managed_components/ is not committed; verify the LVGL GIF turbo patch on
# every build. The check only warns, so a fresh checkout can configure and
# build before the patch is applied (the animations just decode slower).
idf_build_get_property(python PYTHON)
add_custom_target(gif_turbo_patch_check ALL
    COMMAND ${python} ${CMAKE_SOURCE_DIR}/tools/apply_gif_turbo_patch.py --check --warn
    COMMENT "Checking LVGL GIF turbo patch"
    VERBATIM)
add_dependencies(${COMPONENT_LIB} gif_turbo_patch_check)
