// Idle screen used when the screensaver GIF is off: clock, date, printer
// state and nozzle / bed temperatures on a ring in the theme color.
// Tap anywhere to open the temperature menu.
#include "ui/ui.h"
#include "knomi.h"
#include "lv_overlay.h"
#include "moonraker.h"
#include <time.h>

lv_obj_t * ui_ScreenIdleClock = NULL;
static lv_obj_t * ring;
static lv_obj_t * lbl_state;
static lv_obj_t * lbl_time;
static lv_obj_t * lbl_date;
static lv_obj_t * lbl_nozzle;
static lv_obj_t * lbl_bed;

#define IDLE_GREY   0x9D93B8
#define IDLE_AMBER  0xFBBF24
#define IDLE_RED    0xF87171

static void idle_clock_clicked(lv_event_t * e) {
    _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_FADE_ON, 300, 0, NULL);
}

static lv_obj_t * idle_label(const lv_font_t * font, lv_coord_t x, lv_coord_t y, uint32_t color) {
    lv_obj_t * l = lv_label_create(ui_ScreenIdleClock);
    lv_obj_set_align(l, LV_ALIGN_CENTER);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(l, "");
    return l;
}

static void idle_clock_create(void) {
    ui_ScreenIdleClock = lv_obj_create(NULL);
    lv_obj_clear_flag(ui_ScreenIdleClock, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(ui_ScreenIdleClock, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_ScreenIdleClock, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(ui_ScreenIdleClock, idle_clock_clicked, LV_EVENT_CLICKED, NULL);

    // thin full ring along the display edge
    ring = lv_arc_create(ui_ScreenIdleClock);
    lv_obj_set_size(ring, 232, 232);
    lv_obj_set_align(ring, LV_ALIGN_CENTER);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_value(ring, 100);
    lv_obj_set_style_arc_opa(ring, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_width(ring, 3, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ring, 0, LV_PART_KNOB | LV_STATE_DEFAULT);

    // layout for the 240 px round panel: every line stays inside a ~110 px radius
    lbl_state  = idle_label(&ui_font_InterSemiBold14, 0, -76, IDLE_GREY);
    lbl_time   = idle_label(&ui_font_InterSemiBold48, 0, -32, 0xFFFFFF);
    lbl_date   = idle_label(&ui_font_InterSemiBold16, 0, 6, IDLE_GREY);
    lbl_nozzle = idle_label(&ui_font_InterSemiBold24, -44, 48, 0xFFFFFF);
    lbl_bed    = idle_label(&ui_font_InterSemiBold24, 44, 48, 0xFFFFFF);
    lv_obj_t * cap_nozzle = idle_label(&ui_font_InterSemiBold14, -44, 74, IDLE_GREY);
    lv_obj_t * cap_bed    = idle_label(&ui_font_InterSemiBold14, 44, 74, IDLE_GREY);
    lv_label_set_text(cap_nozzle, "Nozzle");
    lv_label_set_text(cap_bed, "Bed");
}

// white when off, amber while heating up, theme color at temperature
static void idle_temp(lv_obj_t * l, int16_t actual, int16_t target) {
    lv_label_set_text_fmt(l, "%d℃", actual);
    lv_color_t c = lv_color_hex(0xFFFFFF);
    if (target > 0) c = (actual < target - 2) ? lv_color_hex(IDLE_AMBER) : lv_theme_color();
    lv_obj_set_style_text_color(l, c, LV_PART_MAIN | LV_STATE_DEFAULT);
}

void lv_goto_idle_clock(void) {
    if (ui_ScreenIdleClock == NULL) idle_clock_create();
    lv_idle_clock_refresh(true);
    _ui_screen_change(&ui_ScreenIdleClock, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
}

bool lv_idle_clock_active(void) {
    return ui_ScreenIdleClock != NULL && lv_scr_act() == ui_ScreenIdleClock;
}

// LVGL task; once a second while the screen shows (or right away with force)
void lv_idle_clock_refresh(bool force) {
    if (ui_ScreenIdleClock == NULL) return;
    if (!force && lv_scr_act() != ui_ScreenIdleClock) return;
    static uint32_t last_ms;
    if (!force && millis() - last_ms < 1000) return;
    last_ms = millis();

    lv_obj_set_style_arc_color(ring, lv_theme_color(), LV_PART_INDICATOR | LV_STATE_DEFAULT);

    time_t now;
    time(&now);
    if (now > 1700000000) { // clock set by NTP
        struct tm t;
        localtime_r(&now, &t);
        char buf[24];
        strftime(buf, sizeof(buf), "%H:%M", &t);
        lv_label_set_text(lbl_time, buf);
        strftime(buf, sizeof(buf), "%a %d %b", &t);
        lv_label_set_text(lbl_date, buf);
    } else {
        lv_label_set_text(lbl_time, "--:--");
        lv_label_set_text(lbl_date, "waiting for time");
    }

    const char * name = knomi_config.printers[knomi_config.active_printer].name;
    if (moonraker.unconnected) {
        lv_label_set_text_fmt(lbl_state, "%s offline", name);
        lv_obj_set_style_text_color(lbl_state, lv_color_hex(IDLE_RED), LV_PART_MAIN | LV_STATE_DEFAULT);
    } else if (moonraker.unready) {
        lv_label_set_text_fmt(lbl_state, "%s not ready", name);
        lv_obj_set_style_text_color(lbl_state, lv_color_hex(IDLE_AMBER), LV_PART_MAIN | LV_STATE_DEFAULT);
    } else {
        lv_label_set_text_fmt(lbl_state, "%s ready", name);
        lv_obj_set_style_text_color(lbl_state, lv_color_hex(IDLE_GREY), LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    // snapshot copy under data_lock, like the other LVGL readers; skip on contention
    if (xSemaphoreTake(moonraker.data_lock, 0) == pdTRUE) {
        int16_t n = moonraker.data.nozzle_actual, nt = moonraker.data.nozzle_target;
        int16_t b = moonraker.data.bed_actual, bt = moonraker.data.bed_target;
        xSemaphoreGive(moonraker.data_lock);
        idle_temp(lbl_nozzle, n, nt);
        idle_temp(lbl_bed, b, bt);
    }
}
