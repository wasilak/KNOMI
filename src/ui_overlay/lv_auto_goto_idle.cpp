#include "ui/ui.h"
#include "knomi.h"
#include "lv_overlay.h"
#include "moonraker.h"

static uint32_t touch_idle_sec = 0;

void touch_idle_time_clear(void) {
    touch_idle_sec = 0;
}

// Shown on ui_ScreenTemp only while it's standing in for the idle screensaver
// (screensaver_enabled == false). lv_loop_auto_idle() only ever reaches the
// idle-switch below when moonraker.data.printing is false (checked up front,
// and the moonraker screen-change state machine force-switches to
// ui_ScreenPrinting the instant a print starts) - so by the time this screen
// is shown the printer is guaranteed idle, and the text never needs updating.
static lv_obj_t * ui_label_idle_status = NULL;
static void idle_status_label_create_once(void) {
    if (ui_label_idle_status != NULL) return;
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

    // ui_ScreenMainGif is also the screen lv_wifi_change_screen.cpp falls
    // back to by default right after boot/reconnect (before any screen has
    // ever been "current" to restore). With the screensaver disabled that's
    // not a valid resting place - without this check the guard below treats
    // landing there as "already idle, nothing to do" and the device would
    // get stuck showing whatever gif happened to be loaded, forever, since
    // touch_idle_sec never has a chance to start counting.
    if (!knomi_config.screensaver_enabled && ui_now == ui_ScreenMainGif
        && status == WIFI_STATUS_CONNECTED && !moonraker.data.printing) {
        idle_status_label_create_once();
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
    static uint32_t ms;
    if (ms > millis()) return;
    ms = millis() + 1000; // 1 sec;
    if (ms < millis()) return; // Avoid goes straight to sleep when the cycle overflow.
    touch_idle_sec++;

    if (touch_idle_sec >= GOT_IDLE_SECS) {
        if (knomi_config.screensaver_enabled) {
            lv_gif_set_src(ui_img_main_gif, gif_idle[0]);
            lv_obj_add_flag(ui_ScreenMainGif, LV_OBJ_FLAG_CLICKABLE);
            _ui_screen_change(&ui_ScreenMainGif, LV_SCR_LOAD_ANIM_NONE, 500, 0, NULL);
        } else {
            idle_status_label_create_once();
            _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_NONE, 500, 0, NULL);
        }
        touch_idle_sec = 0;
    }
}
