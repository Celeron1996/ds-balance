#include "ui.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "board.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "lvgl.h"
#include "sdcard.h"

static const char *TAG = "ui";

#define COL_BG          lv_color_hex(0xFFFFFF) /* white page */
#define COL_ACCENT      lv_color_hex(0x2563EB) /* blue accent */
#define COL_TEXT        lv_color_hex(0x1E293B) /* dark slate text */
#define COL_DIM         lv_color_hex(0x64748B) /* secondary text */
#define COL_AMOUNT      lv_color_hex(0x1D4ED8) /* strong blue amount */
#define COL_SPINNER_BG  lv_color_hex(0xDBEAFE) /* spinner track / button bg */
#define COL_WIFI_OK     lv_color_hex(0x16A34A) /* green: connected */
#define COL_WIFI_OFF    lv_color_hex(0x94A3B8) /* gray: disconnected */
#define COL_WIFI_SLASH  lv_color_hex(0xDC2626) /* red slash on the off icon */
#define COL_RESET_BG    lv_color_hex(0xFEE2E2)
#define COL_RESET_FG    lv_color_hex(0xDC2626)

/* Currency symbols rendered as small RGB565 icons (LVGL Montserrat has no
 * yuan glyph). Index 0 = CNY, 1 = USD. */
#define CURRENCY_W 32
#define CURRENCY_H 52

extern const uint8_t currency_cny_bin_start[] asm("_binary_currency_cny_bin_start");
extern const uint8_t currency_usd_bin_start[] asm("_binary_currency_usd_bin_start");

static const uint8_t *const s_currency_bin[2] = {
    currency_cny_bin_start,
    currency_usd_bin_start,
};
static lv_image_dsc_t s_currency_dsc[2];

/* GIF sizes: the small mascot box and the full-screen overlay. LVGL's
 * LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE fits any GIF size into the box. */
#define GIF_SMALL_BOX 132
#define GIF_BIG_BOX   360

#define AMOUNT_SLIDE_PX 36
#define AMOUNT_ANIM_MS  400
#define AMOUNT_DELAY_MS 500

typedef enum {
    SCENE_IDLE = 0,
    SCENE_BIG,
    SCENE_SMALL,
} scene_t;

static lv_obj_t *s_conn_status;
static lv_obj_t *s_amount;       /* flex row: currency icon + numeric label */
static lv_obj_t *s_amount_icon;
static lv_obj_t *s_amount_text;
static lv_obj_t *s_wifi_icon;
static lv_obj_t *s_wifi_slash;
static lv_obj_t *s_refresh_btn;
static lv_obj_t *s_refresh_icon;
static lv_obj_t *s_refresh_overlay;
static bool s_refreshing;
static lv_obj_t *s_api;
static lv_obj_t *s_url;
static lv_obj_t *s_clock;
static lv_obj_t *s_battery;

/* GIF widgets loaded from the TF card (LVGL stdio FS, "S:/...") */
static lv_obj_t *s_gif_small;
static lv_obj_t *s_gif_big;
static lv_obj_t *s_gif_big_overlay;
static bool s_small_normal; /* the small widget currently plays the normal GIF */

static scene_t s_scene;
static ui_gif_t s_scene_gif;
static bool s_on_balance;
static bool s_pending_valid;
static char s_pending_amount[40];

static char s_path_normal[300];
static char s_path_big[300];
static char s_path_small[300];

static lv_timer_t *s_apply_timer;
static lv_timer_t *s_scene_timer;
static void (*s_scene_next)(void);
static void (*s_gif_done_cb)(void);

static void amount_apply_locked(const char *text, bool animate, bool up);

static ui_action_cb_t s_refresh_cb;
static ui_action_cb_t s_reset_cb;
static lv_timer_t *s_reset_hold_timer;
static lv_obj_t *s_reset_label;

void ui_set_action_cbs(ui_action_cb_t refresh, ui_action_cb_t factory_reset)
{
    s_refresh_cb = refresh;
    s_reset_cb = factory_reset;
}

/* ------------------------- timer / scene helpers ------------------------- */

static void cancel_apply_timer(void)
{
    if (s_apply_timer != NULL) {
        lv_timer_delete(s_apply_timer);
        s_apply_timer = NULL;
    }
}

static void scene_timer_cb(lv_timer_t *timer)
{
    s_scene_timer = NULL;
    void (*next)(void) = s_scene_next;
    s_scene_next = NULL;
    if (next != NULL) {
        next();
    }
}

static void cancel_scene_timer(void)
{
    if (s_scene_timer != NULL) {
        lv_timer_delete(s_scene_timer);
        s_scene_timer = NULL;
    }
    s_scene_next = NULL;
}

static void scene_schedule(void (*next)(void), uint32_t delay_ms)
{
    cancel_scene_timer();
    s_scene_next = next;
    s_scene_timer = lv_timer_create(scene_timer_cb, delay_ms, NULL);
    lv_timer_set_repeat_count(s_scene_timer, 1);
}

/* ----------------------------- screen helpers ----------------------------- */

static lv_obj_t *screen_prepare(void)
{
    cancel_apply_timer();
    cancel_scene_timer();

    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, COL_BG, LV_PART_MAIN);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_text_font(scr, &lv_font_montserrat_14, LV_PART_MAIN);

    s_conn_status = NULL;
    s_amount = NULL;
    s_amount_icon = NULL;
    s_amount_text = NULL;
    s_wifi_icon = NULL;
    s_wifi_slash = NULL;
    s_refresh_btn = NULL;
    s_refresh_icon = NULL;
    s_refresh_overlay = NULL;
    s_refreshing = false;
    s_api = NULL;
    s_url = NULL;
    s_clock = NULL;
    s_battery = NULL;
    s_gif_small = NULL;
    s_gif_big = NULL;
    s_gif_big_overlay = NULL;
    s_small_normal = false;
    s_reset_label = NULL;
    s_scene = SCENE_IDLE;
    s_on_balance = false;
    s_pending_valid = false;

    if (s_reset_hold_timer != NULL) {
        lv_timer_delete(s_reset_hold_timer);
        s_reset_hold_timer = NULL;
    }
    return scr;
}

/* The 1.85" panel is round: everything must stay inside the inscribed circle
 * (diameter 360). Titles are centered instead of using a full-width bar. */
static lv_obj_t *make_title(lv_obj_t *scr, const char *title)
{
    lv_obj_t *label = lv_label_create(scr);
    lv_label_set_text(label, title);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, COL_ACCENT, LV_PART_MAIN);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 26);
    return label;
}

static void make_center_line(lv_obj_t *scr, const char *text, int y,
                             const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(scr);
    lv_obj_set_width(label, 300);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, color, LV_PART_MAIN);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
}

/* ------------------------- touch action helpers ------------------------- */

static void refresh_scale_anim_cb(void *var, int32_t value)
{
    lv_obj_t *obj = (lv_obj_t *)var;
    lv_obj_set_style_transform_scale_x(obj, value, LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(obj, value, LV_PART_MAIN);
}

static void refresh_scale_to(lv_obj_t *btn, int32_t to, uint32_t ms)
{
    lv_anim_delete(btn, refresh_scale_anim_cb);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, btn);
    lv_anim_set_exec_cb(&anim, refresh_scale_anim_cb);
    lv_anim_set_values(&anim, lv_obj_get_style_transform_scale_x(btn, LV_PART_MAIN), to);
    lv_anim_set_duration(&anim, ms);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

static void refresh_rotation_anim_cb(void *var, int32_t value)
{
    lv_obj_set_style_transform_rotation((lv_obj_t *)var, value, LV_PART_MAIN);
}

static void refresh_spin_icon(void)
{
    if (s_refresh_icon == NULL) {
        return;
    }
    lv_anim_delete(s_refresh_icon, refresh_rotation_anim_cb);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, s_refresh_icon);
    lv_anim_set_exec_cb(&anim, refresh_rotation_anim_cb);
    lv_anim_set_values(&anim, 0, 3600); /* 0.1 degree units: one full turn */
    lv_anim_set_duration(&anim, 450);
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

static void refresh_button_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *btn = lv_event_get_target(e);

    if (code == LV_EVENT_PRESSED) {
        refresh_scale_to(btn, 220, 70);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        refresh_scale_to(btn, 256, 120);
    } else if (code == LV_EVENT_CLICKED) {
        refresh_spin_icon();
        ui_balance_set_refreshing(true);
        if (s_refresh_cb != NULL) {
            s_refresh_cb();
        }
    }
}

static void reset_hold_cb(lv_timer_t *timer)
{
    s_reset_hold_timer = NULL;
    if (s_reset_cb != NULL) {
        s_reset_cb();
    }
}

static void reset_button_event_cb(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *label = s_reset_label != NULL ? s_reset_label : lv_obj_get_child(btn, 0);

    if (code == LV_EVENT_PRESSED) {
        if (label != NULL) {
            lv_label_set_text(label, "Keep holding...");
        }
        if (s_reset_hold_timer != NULL) {
            lv_timer_delete(s_reset_hold_timer);
        }
        s_reset_hold_timer = lv_timer_create(reset_hold_cb, 3000, NULL);
        lv_timer_set_repeat_count(s_reset_hold_timer, 1);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (s_reset_hold_timer != NULL) {
            lv_timer_delete(s_reset_hold_timer);
            s_reset_hold_timer = NULL;
        }
        if (label != NULL) {
            lv_label_set_text(label, "Hold 3s: Reset");
        }
    }
}

static lv_obj_t *make_refresh_button(lv_obj_t *scr)
{
    lv_obj_t *btn = lv_obj_create(scr);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 58, 58);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -20, 20);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, COL_SPINNER_BG, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, COL_ACCENT, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(btn, 8);

    lv_obj_set_style_transform_pivot_x(btn, lv_pct(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(btn, lv_pct(50), LV_PART_MAIN);

    lv_obj_t *icon = lv_label_create(btn);
    lv_label_set_text(icon, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_set_style_text_color(icon, COL_ACCENT, LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_x(icon, lv_pct(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(icon, lv_pct(50), LV_PART_MAIN);
    lv_obj_center(icon);

    s_refresh_btn = btn;
    s_refresh_icon = icon;
    lv_obj_add_event_cb(btn, refresh_button_event_cb, LV_EVENT_ALL, NULL);
    return btn;
}

static lv_obj_t *make_reset_button(lv_obj_t *scr)
{
    lv_obj_t *btn = lv_obj_create(scr);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 180, 42);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -36);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, COL_RESET_BG, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, COL_RESET_FG, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(btn, 6);

    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, "Hold 3s: Reset");
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, COL_RESET_FG, LV_PART_MAIN);
    lv_obj_center(label);

    s_reset_label = label;
    lv_obj_add_event_cb(btn, reset_button_event_cb, LV_EVENT_ALL, NULL);
    return btn;
}

/* ------------------------------ currency ------------------------------ */

static void currency_icons_init(void)
{
    static bool inited = false;
    if (inited) {
        return;
    }
    inited = true;

    for (int i = 0; i < 2; i++) {
        s_currency_dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
        s_currency_dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
        s_currency_dsc[i].header.w = CURRENCY_W;
        s_currency_dsc[i].header.h = CURRENCY_H;
        s_currency_dsc[i].header.stride = CURRENCY_W * 2;
        s_currency_dsc[i].data_size = CURRENCY_W * CURRENCY_H * 2;
        s_currency_dsc[i].data = s_currency_bin[i];
    }
}

/* ------------------------------ GIF scenes ------------------------------ */

static const char *slot_for_gif(ui_gif_t gif, bool big)
{
    if (gif == UI_GIF_CHARGE) {
        return big ? "increase-big" : "increase";
    }
    return big ? "decrease-big" : "decrease";
}

static bool gif_load(lv_obj_t *gif, const char *path, uint16_t box, int32_t loops)
{
    if (gif == NULL) {
        return false;
    }

    /* lv_gif_set_src(NULL) resumes the internal timer before closing the
     * decoder. Pausing right after the close prevents the timer from running
     * GIF_playFrame on a closed handle (crash). A following set_src(path)
     * resumes the timer again. */
    lv_gif_set_src(gif, NULL);
    lv_gif_pause(gif);
    if (path == NULL || path[0] == '\0') {
        return false;
    }

    lv_obj_set_size(gif, box, box);
    lv_image_set_inner_align(gif, box == GIF_BIG_BOX ? LV_IMAGE_ALIGN_CONTAIN
                                                     : LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE);
    lv_gif_set_src(gif, path);
    if (!lv_gif_is_loaded(gif)) {
        ESP_LOGW(TAG, "GIF load failed: %s", path);
        lv_gif_set_src(gif, NULL);
        lv_gif_pause(gif);
        return false;
    }
    /* Must be set after the source is open; setting it before is a no-op. */
    lv_gif_set_loop_count(gif, loops);
    return true;
}

static void start_normal(void)
{
    if (!s_on_balance || s_gif_small == NULL) {
        return;
    }
    if (s_path_normal[0] == '\0') {
        sdcard_find_gif("normal", s_path_normal, sizeof(s_path_normal), NULL, 0);
    }
    lv_obj_set_hidden(s_gif_small, false);
    s_small_normal = gif_load(s_gif_small, s_path_normal, GIF_SMALL_BOX, 0);
    if (!s_small_normal) {
        ESP_LOGW(TAG, "normal GIF unavailable (normal folder)");
    } else {
        ESP_LOGI(TAG, "normal GIF: %s", s_path_normal);
    }
}

static void notify_special_done(void)
{
    if (s_gif_done_cb != NULL) {
        s_gif_done_cb();
    }
}

static void apply_pending_locked(void)
{
    if (s_pending_valid) {
        s_pending_valid = false;
        amount_apply_locked(s_pending_amount, true, s_scene_gif == UI_GIF_CHARGE);
    }
}

static void apply_timer_cb(lv_timer_t *timer)
{
    s_apply_timer = NULL;
    apply_pending_locked();
}

static void schedule_apply_locked(uint32_t delay_ms)
{
    cancel_apply_timer();
    s_apply_timer = lv_timer_create(apply_timer_cb, delay_ms, NULL);
    lv_timer_set_repeat_count(s_apply_timer, 1);
}

static void small_done(void)
{
    s_scene = SCENE_IDLE;
    ESP_LOGI(TAG, "special scene finished");
    start_normal();
    notify_special_done();
}

static void start_small_scene(void)
{
    if (s_gif_big_overlay != NULL) {
        lv_obj_set_hidden(s_gif_big_overlay, true);
    }
    if (s_gif_big != NULL) {
        lv_gif_set_src(s_gif_big, NULL);
        lv_gif_pause(s_gif_big);
    }

    if (s_gif_small == NULL) {
        s_scene = SCENE_IDLE;
        apply_pending_locked();
        notify_special_done();
        return;
    }

    lv_obj_set_hidden(s_gif_small, false);
    if (gif_load(s_gif_small, s_path_small, GIF_SMALL_BOX, 1)) {
        s_small_normal = false;
        s_scene = SCENE_SMALL;
        ESP_LOGI(TAG, "small GIF: %s", slot_for_gif(s_scene_gif, false));
        schedule_apply_locked(AMOUNT_DELAY_MS);
    } else {
        ESP_LOGW(TAG, "special GIF unavailable (%s folder)", slot_for_gif(s_scene_gif, false));
        s_scene = SCENE_IDLE;
        start_normal();
        apply_pending_locked();
        notify_special_done();
    }
}

static void big_done(void)
{
    s_scene = SCENE_IDLE;
    if (s_gif_big_overlay != NULL) {
        lv_obj_set_hidden(s_gif_big_overlay, true);
    }
    if (s_gif_big != NULL) {
        lv_gif_set_src(s_gif_big, NULL);
        lv_gif_pause(s_gif_big);
    }
    start_small_scene();
}

static void gif_ready_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    if (obj == s_gif_big && s_scene == SCENE_BIG) {
        /* Do not change the source inside the GIF's own timer callback. */
        scene_schedule(big_done, 30);
    } else if (obj == s_gif_small && s_scene == SCENE_SMALL) {
        scene_schedule(small_done, 30);
    } else if (obj == s_gif_small && s_scene == SCENE_IDLE) {
        /* The GIF file's own repeat count can be "play once" even when it
         * should loop. Set it back to infinite *before* the GIF timer checks
         * the count after this event and pauses itself. */
        lv_gif_set_loop_count(s_gif_small, 0);
    }
}

/* ------------------------------ screens ------------------------------ */

void ui_show_setup(const char *ap_ssid, const char *url)
{
    lvgl_port_lock(0);

    lv_obj_t *scr = screen_prepare();
    make_title(scr, "Wi-Fi Setup");

    make_center_line(scr, "1. Join Wi-Fi hotspot:", 64, &lv_font_montserrat_16, COL_TEXT);
    make_center_line(scr, ap_ssid, 90, &lv_font_montserrat_20, COL_ACCENT);
    make_center_line(scr, "2. Open in browser:", 124, &lv_font_montserrat_16, COL_TEXT);
    make_center_line(scr, url, 150, &lv_font_montserrat_20, COL_ACCENT);
    make_center_line(scr, "3. Fill in the form and save.", 186, &lv_font_montserrat_14, COL_DIM);
    make_center_line(scr, "No pop-up? Open the URL manually.", 210, &lv_font_montserrat_12, COL_DIM);
    make_center_line(scr, "Config page stays available.", 234, &lv_font_montserrat_12, COL_DIM);

    make_reset_button(scr);
    lvgl_port_unlock();
}

static void show_busy_screen(const char *title, const char *message)
{
    lvgl_port_lock(0);

    lv_obj_t *scr = screen_prepare();
    make_title(scr, title);

    lv_obj_t *spinner = lv_spinner_create(scr);
    lv_obj_set_size(spinner, 86, 86);
    lv_obj_set_style_arc_color(spinner, COL_SPINNER_BG, LV_PART_MAIN);
    lv_obj_set_style_arc_color(spinner, COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(spinner, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(spinner, 7, LV_PART_MAIN);
    lv_obj_align(spinner, LV_ALIGN_CENTER, 0, -20);
    lv_obj_set_clickable(spinner, false);
    lv_spinner_set_anim_params(spinner, 1000, 60);

    s_conn_status = lv_label_create(scr);
    lv_obj_set_width(s_conn_status, 280);
    lv_label_set_long_mode(s_conn_status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_conn_status, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_conn_status, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_conn_status, COL_TEXT, LV_PART_MAIN);
    lv_label_set_text(s_conn_status, message);
    lv_obj_align(s_conn_status, LV_ALIGN_CENTER, 0, 74);

    lvgl_port_unlock();
}

void ui_show_connecting(void)
{
    show_busy_screen("Connecting Wi-Fi", "Connecting...");
}

void ui_show_ota(void)
{
    show_busy_screen("Firmware Update", "Starting update...\nDo not power off");
}

void ui_ota_status(const char *fmt, ...)
{
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    lvgl_port_lock(0);
    if (s_conn_status != NULL) {
        lv_label_set_text(s_conn_status, buf);
    }
    lvgl_port_unlock();
}

void ui_connecting_status(const char *fmt, ...)
{
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    lvgl_port_lock(0);
    if (s_conn_status != NULL) {
        lv_label_set_text(s_conn_status, buf);
    }
    lvgl_port_unlock();
}

void ui_show_balance(void)
{
    lvgl_port_lock(0);

    lv_obj_t *scr = screen_prepare();
    s_on_balance = true;
    make_title(scr, "DeepSeek Balance");

    s_clock = lv_label_create(scr);
    lv_obj_set_style_text_font(s_clock, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_clock, COL_ACCENT, LV_PART_MAIN);
    lv_label_set_text(s_clock, "--:--:--");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 54);

    s_battery = lv_label_create(scr);
    lv_obj_set_style_text_font(s_battery, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_battery, COL_DIM, LV_PART_MAIN);
    lv_label_set_text(s_battery, "");
    lv_obj_align(s_battery, LV_ALIGN_TOP_MID, 0, 76);

    currency_icons_init();
    s_amount = lv_obj_create(scr);
    lv_obj_remove_style_all(s_amount);
    lv_obj_set_size(s_amount, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_amount, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_amount, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(s_amount, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_amount, 4, LV_PART_MAIN);
    lv_obj_align(s_amount, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_set_clickable(s_amount, false);

    s_amount_icon = lv_image_create(s_amount);
    lv_image_set_src(s_amount_icon, &s_currency_dsc[0]);
    lv_obj_set_hidden(s_amount_icon, true);
    lv_obj_set_clickable(s_amount_icon, false);

    s_amount_text = lv_label_create(s_amount);
    lv_obj_set_style_text_font(s_amount_text, &lv_font_montserrat_48, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_amount_text, COL_AMOUNT, LV_PART_MAIN);
    lv_label_set_text(s_amount_text, "--");

    /* small mascot GIF (normal / one-shot special) */
    s_path_normal[0] = '\0';
    s_gif_small = lv_gif_create(scr);
    lv_obj_set_size(s_gif_small, GIF_SMALL_BOX, GIF_SMALL_BOX);
    lv_image_set_inner_align(s_gif_small, LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE);
    lv_obj_align(s_gif_small, LV_ALIGN_TOP_MID, 0, 158);
    lv_obj_set_clickable(s_gif_small, false);
    lv_obj_add_event_cb(s_gif_small, gif_ready_cb, LV_EVENT_READY, NULL);
    start_normal();

    /* small Wi-Fi state icon */
    lv_obj_t *icon_box = lv_obj_create(scr);
    lv_obj_remove_style_all(icon_box);
    lv_obj_set_size(icon_box, 30, 30);
    lv_obj_align(icon_box, LV_ALIGN_TOP_MID, 95, 50);
    lv_obj_set_scrollable(icon_box, false);
    lv_obj_set_clickable(icon_box, false);

    s_wifi_icon = lv_label_create(icon_box);
    lv_obj_set_style_text_font(s_wifi_icon, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_wifi_icon, COL_WIFI_OFF, LV_PART_MAIN);
    lv_label_set_text(s_wifi_icon, LV_SYMBOL_WIFI);
    lv_obj_center(s_wifi_icon);

    static lv_point_precise_t wifi_slash_pts[2] = { { 3, 24 }, { 27, 6 } };
    s_wifi_slash = lv_line_create(icon_box);
    lv_line_set_points(s_wifi_slash, wifi_slash_pts, 2);
    lv_obj_set_style_line_width(s_wifi_slash, 3, LV_PART_MAIN);
    lv_obj_set_style_line_color(s_wifi_slash, COL_WIFI_SLASH, LV_PART_MAIN);

    s_api = lv_label_create(scr);
    lv_obj_set_width(s_api, 240);
    lv_label_set_long_mode(s_api, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_api, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_api, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_api, COL_DIM, LV_PART_MAIN);
    lv_label_set_text(s_api, "Waiting for data...");
    lv_obj_align(s_api, LV_ALIGN_BOTTOM_MID, 0, -44);

    s_url = lv_label_create(scr);
    lv_obj_set_style_text_font(s_url, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_url, COL_DIM, LV_PART_MAIN);
    lv_label_set_text(s_url, "cfg: waiting network");
    lv_obj_align(s_url, LV_ALIGN_BOTTOM_MID, 0, -18);

    make_refresh_button(scr);

    /* circular loading indicator shown while a manual refresh is running */
    s_refresh_overlay = lv_obj_create(scr);
    lv_obj_remove_style_all(s_refresh_overlay);
    lv_obj_set_size(s_refresh_overlay, 108, 108);
    lv_obj_align(s_refresh_overlay, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(s_refresh_overlay, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_refresh_overlay, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_refresh_overlay, LV_OPA_90, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_refresh_overlay, 3, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_refresh_overlay, COL_SPINNER_BG, LV_PART_MAIN);
    lv_obj_set_scrollable(s_refresh_overlay, false);
    lv_obj_set_clickable(s_refresh_overlay, false);
    lv_obj_set_hidden(s_refresh_overlay, true);

    lv_obj_t *refresh_spinner = lv_spinner_create(s_refresh_overlay);
    lv_obj_set_size(refresh_spinner, 64, 64);
    lv_obj_set_style_arc_color(refresh_spinner, COL_SPINNER_BG, LV_PART_MAIN);
    lv_obj_set_style_arc_color(refresh_spinner, COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(refresh_spinner, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(refresh_spinner, 8, LV_PART_MAIN);
    lv_obj_center(refresh_spinner);
    lv_obj_set_clickable(refresh_spinner, false);
    lv_spinner_set_anim_params(refresh_spinner, 900, 60);

    /* full-screen GIF overlay (hidden until the balance changes) */
    s_gif_big_overlay = lv_obj_create(scr);
    lv_obj_remove_style_all(s_gif_big_overlay);
    lv_obj_set_size(s_gif_big_overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_align(s_gif_big_overlay, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_gif_big_overlay, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_gif_big_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_scrollable(s_gif_big_overlay, false);
    lv_obj_set_clickable(s_gif_big_overlay, false);
    lv_obj_set_hidden(s_gif_big_overlay, true);

    s_gif_big = lv_gif_create(s_gif_big_overlay);
    /* The full-screen GIFs are opaque/white; RGB565 halves the framebuffer
     * and palette write cost. (Transparent custom full-screen GIFs would
     * show black where transparent; the web page recommends opaque files.) */
    lv_gif_set_color_format(s_gif_big, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_size(s_gif_big, GIF_BIG_BOX, GIF_BIG_BOX);
    lv_image_set_inner_align(s_gif_big, LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE);
    lv_obj_center(s_gif_big);
    lv_obj_add_event_cb(s_gif_big, gif_ready_cb, LV_EVENT_READY, NULL);

    lvgl_port_unlock();
}

/* ------------------------------ amount ------------------------------ */

static void set_label_text(lv_obj_t **label, const char *text)
{
    lvgl_port_lock(0);
    if (*label != NULL) {
        lv_label_set_text(*label, text);
    }
    lvgl_port_unlock();
}

/* Slide-in transition of the amount row. Runs inside the LVGL task (started
 * from the scene/apply timers), so it must not take the port lock. */
static void amount_anim_exec(void *var, int32_t offset)
{
    lv_obj_t *obj = (lv_obj_t *)var;
    lv_obj_set_style_translate_y(obj, offset, LV_PART_MAIN);
    int32_t dist = offset < 0 ? -offset : offset;
    lv_obj_set_style_opa(obj, (lv_opa_t)(255 - (dist * 255) / AMOUNT_SLIDE_PX), LV_PART_MAIN);
}

static void amount_apply_locked(const char *text, bool animate, bool up)
{
    if (s_amount == NULL || s_amount_text == NULL || s_amount_icon == NULL) {
        return;
    }

    /* "CNY 41.06" / "USD 1.23" -> symbol icon + "41.06"; unknown currencies
     * keep the code in the text label (the font covers ASCII). */
    int icon = -1;
    const char *value = text;
    const char *space = strchr(text, ' ');
    if (space != NULL && (size_t)(space - text) == 3) {
        if (strncmp(text, "CNY", 3) == 0) {
            icon = 0;
            value = space + 1;
        } else if (strncmp(text, "USD", 3) == 0) {
            icon = 1;
            value = space + 1;
        }
    }

    lv_anim_delete(s_amount, NULL);
    if (icon >= 0) {
        lv_image_set_src(s_amount_icon, &s_currency_dsc[icon]);
        lv_obj_set_hidden(s_amount_icon, false);
    } else {
        lv_obj_set_hidden(s_amount_icon, true);
    }
    lv_label_set_text(s_amount_text, value);

    if (!animate) {
        lv_obj_set_style_translate_y(s_amount, 0, LV_PART_MAIN);
        lv_obj_set_style_opa(s_amount, LV_OPA_COVER, LV_PART_MAIN);
        return;
    }

    /* increased: slide up from below; decreased: slide down from above */
    int32_t from = up ? AMOUNT_SLIDE_PX : -AMOUNT_SLIDE_PX;
    lv_obj_set_style_translate_y(s_amount, from, LV_PART_MAIN);
    lv_obj_set_style_opa(s_amount, LV_OPA_TRANSP, LV_PART_MAIN);

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, s_amount);
    lv_anim_set_exec_cb(&anim, amount_anim_exec);
    lv_anim_set_values(&anim, from, 0);
    lv_anim_set_duration(&anim, AMOUNT_ANIM_MS);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void ui_balance_set_amount(const char *text)
{
    lvgl_port_lock(0);
    amount_apply_locked(text, false, false);
    lvgl_port_unlock();
}

void ui_balance_set_wifi(bool connected)
{
    lvgl_port_lock(0);
    if (s_wifi_icon != NULL) {
        lv_obj_set_style_text_color(s_wifi_icon, connected ? COL_WIFI_OK : COL_WIFI_OFF, LV_PART_MAIN);
    }
    if (s_wifi_slash != NULL) {
        lv_obj_set_hidden(s_wifi_slash, connected);
    }
    lvgl_port_unlock();
}

void ui_balance_set_refreshing(bool refreshing)
{
    lvgl_port_lock(0);
    if (s_refreshing == refreshing) {
        lvgl_port_unlock();
        return;
    }
    s_refreshing = refreshing;

    if (s_refresh_btn != NULL) {
        lv_obj_set_clickable(s_refresh_btn, !refreshing);
        lv_obj_set_style_opa(s_refresh_btn, refreshing ? LV_OPA_40 : LV_OPA_COVER, LV_PART_MAIN);
    }
    if (s_refresh_overlay != NULL) {
        lv_obj_set_hidden(s_refresh_overlay, !refreshing);
        if (refreshing) {
            lv_obj_move_foreground(s_refresh_overlay);
        }
    }
    lvgl_port_unlock();
}

static void stop_scene_locked(void)
{
    cancel_apply_timer();
    cancel_scene_timer();
    s_scene = SCENE_IDLE;
    s_pending_valid = false;
    if (s_gif_big_overlay != NULL) {
        lv_obj_set_hidden(s_gif_big_overlay, true);
    }
    if (s_gif_big != NULL) {
        lv_gif_set_src(s_gif_big, NULL);
        lv_gif_pause(s_gif_big);
    }
}

bool ui_balance_scene_active(void)
{
    lvgl_port_lock(0);
    bool active = s_scene != SCENE_IDLE;
    lvgl_port_unlock();
    return active;
}

void ui_balance_set_gif(ui_gif_t gif)
{
    if (gif != UI_GIF_NORMAL) {
        return;
    }
    lvgl_port_lock(0);
    if (s_on_balance) {
        /* The normal animation is already running: do not close/reopen the
         * file on every unchanged balance poll (a failed reopen would leave
         * the mascot area blank). */
        if (s_scene == SCENE_IDLE && s_small_normal) {
            lvgl_port_unlock();
            return;
        }
        stop_scene_locked();
        start_normal();
    }
    lvgl_port_unlock();
}

void ui_balance_flash_update(ui_gif_t gif, const char *amount_text)
{
    if (gif != UI_GIF_CHARGE && gif != UI_GIF_EXPEND) {
        return;
    }
    lvgl_port_lock(0);
    if (!s_on_balance || s_gif_small == NULL || s_gif_big == NULL || s_gif_big_overlay == NULL ||
        amount_text == NULL) {
        lvgl_port_unlock();
        return;
    }

    stop_scene_locked();
    strlcpy(s_pending_amount, amount_text, sizeof(s_pending_amount));
    s_pending_valid = true;
    s_scene_gif = gif;

    sdcard_find_gif(slot_for_gif(gif, true), s_path_big, sizeof(s_path_big), NULL, 0);
    sdcard_find_gif(slot_for_gif(gif, false), s_path_small, sizeof(s_path_small), NULL, 0);

    /* Hide/pause the mascot while the full-screen GIF is playing. */
    if (s_path_big[0] != '\0') {
        lv_obj_set_hidden(s_gif_small, true);
        lv_gif_pause(s_gif_small);
        lv_obj_set_hidden(s_gif_big_overlay, false);
        lv_obj_move_foreground(s_gif_big_overlay);
        if (gif_load(s_gif_big, s_path_big, GIF_BIG_BOX, 1)) {
            s_scene = SCENE_BIG;
            ESP_LOGI(TAG, "full-screen GIF: %s", slot_for_gif(gif, true));
            lvgl_port_unlock();
            return;
        }
        lv_obj_set_hidden(s_gif_big_overlay, true);
    }

    s_scene = SCENE_IDLE;
    start_small_scene();
    lvgl_port_unlock();
}

void ui_set_special_gif_done_cb(void (*cb)(void))
{
    s_gif_done_cb = cb;
}

void ui_balance_set_api(const char *text)
{
    set_label_text(&s_api, text);
}

void ui_balance_set_url(const char *text)
{
    set_label_text(&s_url, text);
}

void ui_balance_set_battery(float volts)
{
    lvgl_port_lock(0);
    if (s_battery != NULL) {
        if (volts > 2.5f) {
            lv_label_set_text_fmt(s_battery, "Battery %.2f V", volts);
        } else {
            lv_label_set_text(s_battery, "");
        }
    }
    lvgl_port_unlock();
}

/* ------------------------- GIF reload (web upload) ------------------------- */

void ui_gifs_suspend(void)
{
    lvgl_port_lock(0);
    stop_scene_locked();
    if (s_gif_small != NULL) {
        lv_gif_set_src(s_gif_small, NULL);
        lv_gif_pause(s_gif_small);
    }
    if (s_gif_big != NULL) {
        lv_gif_set_src(s_gif_big, NULL);
        lv_gif_pause(s_gif_big);
    }
    s_small_normal = false;
    s_path_normal[0] = '\0';
    lvgl_port_unlock();
}

void ui_gifs_reload(void)
{
    lvgl_port_lock(0);
    if (s_on_balance) {
        stop_scene_locked();
        s_path_normal[0] = '\0';
        start_normal();
    }
    lvgl_port_unlock();
}

/* ------------------------------ timers ------------------------------ */

static void clock_timer_cb(lv_timer_t *timer)
{
    static uint8_t tick;
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);

    if (s_clock != NULL) {
        if (tm_now.tm_year + 1900 < 2024) {
            lv_label_set_text(s_clock, "--:--:--");
        } else {
            lv_label_set_text_fmt(s_clock, "%02d:%02d:%02d",
                                  tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);
        }
    }

    if (s_battery != NULL && (tick++ % 5) == 0) {
        float volts = board_battery_voltage();
        if (volts > 2.5f) {
            lv_label_set_text_fmt(s_battery, "Battery %.2f V", volts);
        } else {
            lv_label_set_text(s_battery, "");
        }
    }
}

void ui_init(void)
{
    lv_timer_create(clock_timer_cb, 1000, NULL);
}
