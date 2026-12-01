#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ui_action_cb_t)(void);

/* Create the LVGL timers (call once, after display_init). */
void ui_init(void);

/* Callbacks fired from the LVGL task for the touch controls. */
void ui_set_action_cbs(ui_action_cb_t refresh, ui_action_cb_t factory_reset);

/* Screen 1: provisioning help (SoftAP SSID and configuration URL). */
void ui_show_setup(const char *ap_ssid, const char *url);

/* Screen 2: connecting progress. */
void ui_show_connecting(void);
void ui_connecting_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Full-screen progress screen used while a firmware update is running. */
void ui_show_ota(void);
void ui_ota_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Screen 3: DeepSeek balance. */
typedef enum {
    UI_GIF_NORMAL = 0, /* idle animation */
    UI_GIF_CHARGE,     /* balance increased */
    UI_GIF_EXPEND,     /* balance decreased */
} ui_gif_t;

void ui_show_balance(void);
void ui_balance_set_amount(const char *text);
void ui_balance_set_wifi(bool connected); /* small icon: green wifi / gray wifi + red slash */
/* Show/hide the circular "refreshing" indicator and block the refresh button. */
void ui_balance_set_refreshing(bool refreshing);
void ui_balance_set_gif(ui_gif_t gif);
/* Play the full-screen charge/expend GIF once, then the matching small GIF
 * once. The amount field is updated while the small GIF plays, so the
 * balance change stays visible to the user. */
void ui_balance_flash_update(ui_gif_t gif, const char *amount_text);
/* Close/reopen the GIF files around a web upload (no-op when not on the
 * balance screen). */
void ui_gifs_suspend(void);
void ui_gifs_reload(void);
/* True while a full-screen/special GIF scene is playing. The balance task
 * uses this to avoid interrupting a scene with a routine refresh. */
bool ui_balance_scene_active(void);
/* Register a callback invoked from the LVGL task once a special scene
 * (charge/expend) finished its loop count. Use it to trigger a re-check. */
void ui_set_special_gif_done_cb(void (*cb)(void));
void ui_balance_set_api(const char *text);
void ui_balance_set_url(const char *text);
/* Battery voltage indicator (0 hides the label). */
void ui_balance_set_battery(float volts);

#ifdef __cplusplus
}
#endif
