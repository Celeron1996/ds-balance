#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* QSPI ST77916 panel + CST816S touch + LVGL port.
 * Must be called after board_init(). */
esp_err_t display_init(void);

#ifdef __cplusplus
}
#endif
