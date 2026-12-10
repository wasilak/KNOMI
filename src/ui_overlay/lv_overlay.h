#ifndef _LV_OVERLAY_H
#define _LV_OVERLAY_H

#include "lvgl.h"

extern lv_obj_t * ui_img_main_gif;
extern const lv_img_dsc_t * gif_idle[];

LV_IMG_DECLARE(gif_welcome);
LV_IMG_DECLARE(gif_voron);
LV_IMG_DECLARE(gif_standby);
LV_IMG_DECLARE(gif_homing);
LV_IMG_DECLARE(gif_probing);
LV_IMG_DECLARE(gif_qgling);
LV_IMG_DECLARE(gif_heated);
LV_IMG_DECLARE(gif_print);
LV_IMG_DECLARE(gif_print_ok);
LV_IMG_DECLARE(gif_printed);

// lv_button_style.cpp
void lv_btn_add_style(void);
void lv_btn_set_style(lv_obj_t * const obj, lv_coord_t radius, lv_color_t outline_color);
// lv_printer_select.cpp
// lv_printer_select_goto_screen() is declared in ui/ui_events.h instead
// (needs the extern "C" linkage that header already provides, since ui.c -
// a plain C file - calls it directly from a gesture handler)
void lv_loop_printer_select(void);
void lv_loop_roller_fetch(void); // file/service lists fetched off the lvgl task
bool lv_printer_select_is_switching(void);
// lv_theme_color.cpp
lv_color_t lv_theme_color(void);
// idle screen with clock and temperatures (lv_idle_clock.cpp)
void lv_goto_idle_clock(void);
bool lv_idle_clock_active(void);
void lv_idle_clock_refresh(bool force);
void lv_theme_update_color(lv_color_t c);
void lv_theme_color_style(void);
void lv_loop_theme_color_sync(void);
//lv_wifi_change_screen.cpp
void lv_loop_wifi_change_screen(wifi_status_t status);
// lv_moonraker_change_screen.cpp
void lv_loop_moonraker_change_screen(void);
void lv_moonraker_screen_reset(void);
bool lv_moonraker_screen_is_idle(void);
void lv_loop_moonraker_change_screen_value(void);
// lv_set_temp.cpp
void lv_loop_set_temp_screen(void);
// lv_popup.cpp
void lv_loop_popup_screen(void);
void lv_popup_rearm(void);
void lv_popup_warning(const char * warning, bool clickable);
void lv_loop_http_error_popup(void);
// lv_dialog.cpp
void lv_dialog_goto_print(void);
void lv_dialog_goto_reset_wifi(void);
// lv_btn_event.cpp
void lv_btn_init(void);
void lv_loop_btn_event(void);
// lv_auto_goto_idle.cpp
void touch_idle_time_clear(void);
void lv_loop_auto_idle(wifi_status_t status);

#endif
