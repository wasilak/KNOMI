#include "ui/ui.h"
#include "knomi.h"
#include "lv_overlay.h"
#include "moonraker.h"

static uint32_t touch_idle_sec = 0;

// Shown on ui_ScreenTemp only while it stands in for the idle screensaver
// (screensaver_enabled == false); hidden again on the next touch, so it
// doesn't stay on the Temp screen when the user opens it normally.
static lv_obj_t * ui_label_idle_status = NULL;

// called from the touch read callback (LVGL task)
void touch_idle_time_clear(void) {
    touch_idle_sec = 0;
    if (ui_label_idle_status) lv_obj_add_flag(ui_label_idle_status, LV_OBJ_FLAG_HIDDEN);
}

static void idle_status_label_show(void) {
    if (ui_label_idle_status != NULL) {
        lv_obj_clear_flag(ui_label_idle_status, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    ui_label_idle_status = lv_label_create(ui_ScreenTemp);
    lv_obj_set_width(ui_label_idle_status, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_label_idle_status, LV_SIZE_CONTENT);
    lv_obj_set_align(ui_label_idle_status, LV_ALIGN_TOP_MID);
    lv_obj_set_y(ui_label_idle_status, 10);
    lv_obj_set_style_text_font(ui_label_idle_status, &ui_font_InterSemiBold14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(ui_label_idle_status, "Printer is idle");
}

#define GOT_IDLE_SECS 60  // 60s
void lv_loop_auto_idle(wifi_status_t status) {
    lv_obj_t * ui_now = lv_scr_act();

    // With the screensaver off, the idle GIF (where lv_wifi_change_screen.cpp
    // lands after boot/reconnect) is no resting place: go to the status
    // screen. Only when ui_ScreenMainGif really shows the idle GIF - it also
    // carries the homing/probing/QGL, print-finished and "Switching to X"
    // animations, which must play out.
    if (!knomi_config.screensaver_enabled && ui_now == ui_ScreenMainGif
        && status == WIFI_STATUS_CONNECTED && !moonraker.data.printing
        && lv_moonraker_screen_is_idle() && !lv_printer_select_is_switching()) {
        idle_status_label_show();
        _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_NONE, 500, 0, NULL);
        touch_idle_sec = 0;
        return;
    }

    if ((ui_now == ui_ScreenMainGif) || (ui_now == ui_ScreenPopup)
         || (ui_now == ui_ScreenHeatingNozzle) || (ui_now == ui_ScreenHeatingBed)
         || (moonraker.data.printing) || (status != WIFI_STATUS_CONNECTED)) {
        touch_idle_sec = 0;
        return;
    }
    static uint32_t last_ms;
    if (millis() - last_ms < 1000) return; // wrap-safe 1 s tick
    last_ms = millis();
    touch_idle_sec++;

    if (touch_idle_sec >= GOT_IDLE_SECS) {
        if (knomi_config.screensaver_enabled) {
            lv_gif_set_src(ui_img_main_gif, gif_idle[0]);
            lv_obj_add_flag(ui_ScreenMainGif, LV_OBJ_FLAG_CLICKABLE);
            _ui_screen_change(&ui_ScreenMainGif, LV_SCR_LOAD_ANIM_NONE, 500, 0, NULL);
        } else {
            idle_status_label_show();
            _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_NONE, 500, 0, NULL);
        }
        touch_idle_sec = 0;
    }
}
