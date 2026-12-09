#include "ui/ui.h"
#include "knomi.h"
#include "moonraker.h"
#include "lv_overlay.h"

// On-device printer switcher: a 2x2 grid of tiles (one per MAX_PRINTERS slot)
// plus a Back button. Configured slots show their number (1-4) in the theme
// color (brighter if it's the currently active one); unconfigured slots are
// dimmed and ignore taps. Reachable from Settings -> Printers, and also
// directly via swipe-left on ui_ScreenPrinting - that screen only has
// up/down gestures bound (cancel/pause), and switching printers has to stay
// reachable while one of them is mid-print, otherwise the whole point of
// having more than one configured printer is lost.

static lv_obj_t * ui_ScreenPrinters = NULL;
static lv_obj_t * printer_btn[MAX_PRINTERS];
static lv_obj_t * printer_btn_label[MAX_PRINTERS];
// wherever lv_printer_select_goto_screen() was entered from, so Back returns
// there instead of assuming Settings - it's reachable from more than one place
static lv_obj_t * printer_select_return_screen = NULL;

// Shown for a couple seconds after picking a different printer: a fresh poll
// of the new target takes a moment (HTTP round trip + up to a few hundred ms
// of poll-loop cadence), and without this the screen just sat on the old
// printer's stale view and then jumped without warning once data arrived -
// confusing, looked like the tap hadn't done anything.
//
// Reuses ui_ScreenMainGif + the single shared ui_img_main_gif widget rather
// than creating a second lv_gif_create() instance - GIF decoding is memory-
// heavy enough on the ESP32 that the rest of the codebase deliberately keeps
// just one gif widget alive and only ever swaps its src (see gif_idle[] /
// lv_goto_busy_screen()). A second decoder instance exhausted the heap and
// took the whole display down to a blank white screen until power-cycled.
static lv_obj_t * ui_label_switching_name = NULL;
static uint32_t switching_until_ms = 0;
#define SWITCHING_SCREEN_MS 2000

static void printer_btn_refresh(void) {
    char buf[4];
    for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
        bool configured = (knomi_config.printers[i].ip[0] != 0);
        if (configured) {
            snprintf(buf, sizeof(buf), "%d", i + 1);
            lv_label_set_text(printer_btn_label[i], buf);
            lv_obj_set_style_bg_color(printer_btn[i],
                (i == knomi_config.active_printer) ? lv_theme_color() : lv_color_hex(0x555555),
                LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(printer_btn[i], 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        } else {
            lv_label_set_text(printer_btn_label[i], "");
            lv_obj_set_style_bg_color(printer_btn[i], lv_color_hex(0x2A2A2A), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(printer_btn[i], 120, LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }
}

static void switching_label_create_once(void) {
    if (ui_label_switching_name != NULL) return;
    ui_label_switching_name = lv_label_create(ui_ScreenMainGif);
    lv_obj_set_width(ui_label_switching_name, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_label_switching_name, LV_SIZE_CONTENT);
    lv_obj_set_align(ui_label_switching_name, LV_ALIGN_BOTTOM_MID);
    lv_obj_set_y(ui_label_switching_name, -20);
    lv_obj_set_style_text_font(ui_label_switching_name, &ui_font_InterSemiBold16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(ui_label_switching_name, "");
}

static void printer_btn_event_cb(lv_event_t * e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (knomi_config.printers[idx].ip[0] == 0) return; // not configured, ignore tap

    if (idx != knomi_config.active_printer) {
        knomi_config.active_printer = idx;
        knomi_config_require_change(WEB_POST_MOONRAKER);
        // clears the published data now; moonraker_task drops anything it
        // was still fetching from the old printer
        moonraker.request_reset();

        switching_label_create_once();
        printer_profile_t * p = &knomi_config.printers[idx];
        char buf[32];
        snprintf(buf, sizeof(buf), "Switching to %s...", p->name[0] ? p->name : "printer");
        lv_label_set_text(ui_label_switching_name, buf);
        lv_gif_set_src(ui_img_main_gif, &gif_standby);
        lv_obj_clear_flag(ui_ScreenMainGif, LV_OBJ_FLAG_CLICKABLE); // match lv_goto_busy_screen()'s convention while this is a transient status screen
        switching_until_ms = millis() + SWITCHING_SCREEN_MS;
        _ui_screen_change(&ui_ScreenMainGif, LV_SCR_LOAD_ANIM_FADE_ON, 300, 0, NULL);
        return; // lv_loop_printer_select() picks the real destination once the wait is up
    }

    if (printer_select_return_screen != NULL) {
        _ui_screen_change(&printer_select_return_screen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    } else {
        _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    }
}

// called every LVGL loop tick (lvgl_usr.cpp) - advances off the "Switching
// to X..." screen once the wait is up, choosing the destination based on
// whatever moonraker.data looks like by then (freshly polled, if the HTTP
// round trip finished in time)
void lv_loop_printer_select(void) {
    // the active printer can change here or from the web UI; either way the
    // print-animation state belonged to the old printer
    static uint8_t seen_printer = 0xFF;
    if (knomi_config.active_printer != seen_printer) {
        if (seen_printer != 0xFF) lv_moonraker_screen_reset();
        seen_printer = knomi_config.active_printer;
    }

    if (switching_until_ms == 0 || millis() < switching_until_ms) return;
    switching_until_ms = 0;
    if (ui_label_switching_name) lv_label_set_text(ui_label_switching_name, "");
    if (lv_scr_act() != ui_ScreenMainGif) return; // user already navigated away manually

    if (moonraker.data.printing) {
        _ui_screen_change(&ui_ScreenPrinting, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    } else if (printer_select_return_screen != NULL) {
        _ui_screen_change(&printer_select_return_screen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    } else {
        _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    }
}

static void printers_back_event_cb(lv_event_t * e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    lv_popup_rearm();
    if (printer_select_return_screen == ui_ScreenRoller) {
        // the roller shows whatever cur_menu was last set to (untouched by
        // this screen), so this still lands back on the Settings list
        _ui_screen_change(&ui_ScreenRoller, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    } else if (printer_select_return_screen != NULL) {
        _ui_screen_change(&printer_select_return_screen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    } else {
        _ui_screen_change(&ui_ScreenTemp, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    }
}

static void printer_select_screen_create_once(void) {
    if (ui_ScreenPrinters != NULL) return;

    ui_ScreenPrinters = lv_obj_create(NULL);
    lv_obj_clear_flag(ui_ScreenPrinters, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(ui_ScreenPrinters, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_ScreenPrinters, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t * title = lv_label_create(ui_ScreenPrinters);
    lv_label_set_text(title, "Select Printer");
    lv_obj_set_align(title, LV_ALIGN_TOP_MID);
    lv_obj_set_y(title, 14);

    const lv_coord_t btn_w = 68, btn_h = 68;
    const int16_t dx[MAX_PRINTERS] = {-40, 40, -40, 40};
    const int16_t dy[MAX_PRINTERS] = {-32, -32, 42, 42};

    for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
        printer_btn[i] = lv_btn_create(ui_ScreenPrinters);
        lv_obj_set_width(printer_btn[i], btn_w);
        lv_obj_set_height(printer_btn[i], btn_h);
        lv_obj_set_align(printer_btn[i], LV_ALIGN_CENTER);
        lv_obj_set_x(printer_btn[i], dx[i]);
        lv_obj_set_y(printer_btn[i], dy[i]);
        lv_obj_set_style_radius(printer_btn[i], 10, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_btn_set_style(printer_btn[i], 10, lv_theme_color());
        lv_obj_add_event_cb(printer_btn[i], printer_btn_event_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        printer_btn_label[i] = lv_label_create(printer_btn[i]);
        lv_obj_set_align(printer_btn_label[i], LV_ALIGN_CENTER);
        lv_obj_set_style_text_font(printer_btn_label[i], &ui_font_InterSemiBold14, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    lv_obj_t * back_btn = lv_btn_create(ui_ScreenPrinters);
    lv_obj_set_width(back_btn, 76);
    lv_obj_set_height(back_btn, 26);
    lv_obj_set_align(back_btn, LV_ALIGN_BOTTOM_MID);
    lv_obj_set_y(back_btn, -10);
    lv_obj_set_style_radius(back_btn, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_btn_set_style(back_btn, 6, lv_theme_color());
    lv_obj_add_event_cb(back_btn, printers_back_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t * back_label = lv_label_create(back_btn);
    lv_label_set_text(back_label, "Back");
    lv_obj_set_align(back_label, LV_ALIGN_CENTER);
}

bool lv_printer_select_is_switching(void) {
    return switching_until_ms != 0;
}

void lv_printer_select_goto_screen(lv_event_t * e) {
    printer_select_screen_create_once();
    printer_btn_refresh();
    // transient screens are no place to return to: the popup that led here
    // is gone once its cause clears, and Back would land on a dead popup
    lv_obj_t * from = lv_scr_act();
    printer_select_return_screen = (from == ui_ScreenPopup || from == ui_ScreenDialog || from == ui_ScreenMainGif)
        ? ui_ScreenTemp : from;
    _ui_screen_change(&ui_ScreenPrinters, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
}
