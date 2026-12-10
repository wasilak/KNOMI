#include "ui/ui.h"
#include "knomi.h"
#include "lv_overlay.h"
#include "moonraker.h"

static uint32_t touch_idle_sec = 0;

// called from the touch read callback (LVGL task)
void touch_idle_time_clear(void) {
    touch_idle_sec = 0;
}

#define GOT_IDLE_SECS 60  // 60s
void lv_loop_auto_idle(wifi_status_t status) {
    lv_obj_t * ui_now = lv_scr_act();

    // With the screensaver off, the idle GIF (where lv_wifi_change_screen.cpp
    // lands after boot/reconnect) is no resting place: go to the status
    // clock screen. Only when ui_ScreenMainGif really shows the idle GIF - it also
    // carries the homing/probing/QGL, print-finished and "Switching to X"
    // animations, which must play out.
    if (!knomi_config.screensaver_enabled && ui_now == ui_ScreenMainGif
        && status == WIFI_STATUS_CONNECTED && !moonraker.data.printing
        && lv_moonraker_screen_is_idle() && !lv_printer_select_is_switching()) {
        lv_goto_idle_clock();
        touch_idle_sec = 0;
        return;
    }

    // the clock is a resting screen only while it is the idle screen; with
    // the screensaver switched on again, the timer below moves on to the GIF
    if ((ui_now == ui_ScreenMainGif) || (ui_now == ui_ScreenPopup)
         || (lv_idle_clock_active() && !knomi_config.screensaver_enabled)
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
            lv_goto_idle_clock();
        }
        touch_idle_sec = 0;
    }
}
