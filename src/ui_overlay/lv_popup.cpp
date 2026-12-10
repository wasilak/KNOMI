#include "ui/ui.h"
#include "knomi.h"
#include "moonraker.h"

typedef enum {
    LV_POPUP_NULL = 0,
    LV_POPUP_UNCONNECT,
    LV_POPUP_PRINTER_ERR,
    LV_POPUP_ACTION_ERR,
} lv_popup_status_t;

static lv_popup_status_t lv_popup_status = LV_POPUP_NULL;
static lv_obj_t * previous_menu;
// set just before lv_goto_popup_screen() for the unconnected/unready cases:
// dismissing those needs to go to the printer picker, not back to
// previous_menu - that screen is exactly where the still-unreachable
// printer's data would be shown again, which re-triggers this same popup
// next tick and turns one tap into a show/hide flicker loop.
static bool popup_route_to_printer_select = false;

void lv_popup_warning(const char * warning, bool clickable) {
    lv_textarea_set_text(ui_textarea_popup, warning);

    if (clickable) {
        lv_obj_clear_flag(ui_btn_popup_ok, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(ui_img_popup, -15);
    } else {
        lv_obj_add_flag(ui_btn_popup_ok, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(ui_img_popup, 0);
    }

    if (lv_scr_act() != ui_ScreenPopup) {
        previous_menu = lv_scr_act();
        _ui_screen_change(&ui_ScreenPopup, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    }
}

static void lv_popup_remove(lv_event_t * e) {
    if (previous_menu && (previous_menu != lv_scr_act())) {
        _ui_screen_change(&previous_menu, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0, NULL);
    }
    previous_menu = NULL;
}

void ui_event_popup_ok(lv_event_t * e)
{
    lv_event_code_t event_code = lv_event_get_code(e);
    lv_obj_t * target = lv_event_get_target(e);
    if(event_code == LV_EVENT_CLICKED) {
        if (popup_route_to_printer_select) {
            popup_route_to_printer_select = false;
            previous_menu = NULL;
            lv_printer_select_goto_screen(e);
        } else {
            lv_popup_remove(e);
        }
    }
}

// route_to_printer_select is applied only when this popup is actually shown,
// so it can't overwrite the routing of an HTTP error popup that is up
// the picker was left without switching: if the printer is still down, the
// connection popup should come back instead of stale data without warning
void lv_popup_rearm(void) {
    if (lv_popup_status == LV_POPUP_UNCONNECT || lv_popup_status == LV_POPUP_PRINTER_ERR)
        lv_popup_status = LV_POPUP_NULL;
}

static void lv_goto_popup_screen(lv_popup_status_t state, const char * warning, bool clickable, bool route_to_printer_select) {
    if (lv_popup_status == state) return;
    lv_popup_status = state;
    popup_route_to_printer_select = route_to_printer_select;
    lv_popup_warning(warning, clickable);
}

static void lv_remove_popup_screen(void) {
    if (lv_popup_status == LV_POPUP_NULL) return;
    lv_popup_status = LV_POPUP_NULL;
    popup_route_to_printer_select = false;
    lv_popup_remove(NULL);
}

// moonraker_task sets moonraker.http_error_pending/http_error_msg instead of
// calling lv_popup_warning() itself (see moonraker.cpp send_request()) - LVGL
// calls have to happen on the LVGL task, and a cross-task call here was seen
// to wedge both tasks against each other mid-print (2026-10-08).
void lv_loop_http_error_popup(void) {
    if (!moonraker.http_error_pending) return;
    // copy under data_lock: a second 400 may be writing the text right now
    char msg[sizeof(moonraker.http_error_msg)];
    if (xSemaphoreTake(moonraker.data_lock, 0) != pdTRUE) return;  // next loop
    strlcpy(msg, moonraker.http_error_msg, sizeof(msg));
    moonraker.http_error_pending = false;
    xSemaphoreGive(moonraker.data_lock);
    // plain dismiss, unless the connection popup is what is showing
    if (lv_popup_status == LV_POPUP_NULL) popup_route_to_printer_select = false;
    lv_popup_warning(msg, true);
}

void lv_loop_popup_screen(void) {
    if (moonraker.unconnected) {
        // was previously clickable=false with no way off this screen at
        // all for a printer that's legitimately offline (sleeping, powered
        // down) - only escape used to be the physical BOOT button
        lv_goto_popup_screen(LV_POPUP_UNCONNECT, "Moonraker Connect failed\nTap to pick a different printer", true, true);
        return;
    }
    if (moonraker.unready) {
        lv_goto_popup_screen(LV_POPUP_PRINTER_ERR, "Printer is Unoperational\nTap to pick a different printer", true, true);
        return;
    }
    lv_remove_popup_screen();
}
