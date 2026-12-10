#include <stdio.h> // sprintf
#include <Arduino.h>
#include "esp_timer.h"

#include "lvgl_hal.h"
#include "lvgl_usr.h"
#include "ui/ui.h"
#include "moonraker.h"
#include "ui_overlay/lv_overlay.h"
#include "knomi.h"

volatile const char * lvgl_stage = "init";
volatile uint32_t lvgl_heartbeat_ms = 0; // 0 until the task starts
volatile uint64_t lvgl_handler_us = 0, lvgl_flush_us = 0, lvgl_flush_px = 0;

// /api/screenshot: the web handler raises shot_req, the lvgl ui task renders
// the shown screen into shot_buf (PSRAM, allocated on first use) on its next
// loop and gives shot_done. lv_snapshot must run on the lvgl task.
static volatile bool shot_req = false, shot_ok = false;
static SemaphoreHandle_t shot_done = NULL;
static uint16_t * shot_buf = NULL;
static const uint32_t shot_size = TFT_WIDTH * TFT_HEIGHT * sizeof(lv_color_t);

const uint16_t * lvgl_screenshot(uint32_t timeout_ms) {
    if (!shot_done) return NULL; // lvgl task not started yet
    xSemaphoreTake(shot_done, 0); // drop a stale give from a timed-out request
    shot_req = true;
    if (xSemaphoreTake(shot_done, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) return NULL;
    return shot_ok ? shot_buf : NULL;
}

static void lv_loop_screenshot(void) {
    if (!shot_req) return;
    shot_req = false;
    if (!shot_buf) shot_buf = (uint16_t *)heap_caps_malloc(shot_size, MALLOC_CAP_SPIRAM);
    lv_img_dsc_t dsc;
    shot_ok = shot_buf && lv_snapshot_take_to_buf(lv_scr_act(), LV_IMG_CF_TRUE_COLOR, &dsc, shot_buf, shot_size) == LV_RES_OK;
    xSemaphoreGive(shot_done);
}


/****************** lvgl ui call function ******************/
//
void lv_tft_set_backlight(lv_event_t * e) {
    int32_t light = lv_slider_get_value(ui_slider_backlight);
    tft_set_backlight(light);
}

// extruder speed
void lv_btn_set_extrude(lv_event_t * e) {
    // Initialize parameter values from roller settings
    char roller_str[10];
    lv_roller_get_selected_str(ui_roller_set_extrude_length, roller_str, sizeof(roller_str));
    lv_label_set_text(ui_label_extruder_length, roller_str);
    uint32_t sel = lv_roller_get_selected(ui_roller_set_extrude_length);
    lv_obj_set_user_data(ui_label_extruder_length, (void *)sel);
    lv_roller_get_selected_str(ui_roller_set_extrude_speed, roller_str, sizeof(roller_str));
    lv_label_set_text(ui_label_extruder_speed, roller_str);
    sel = lv_roller_get_selected(ui_roller_set_extrude_speed);
    lv_obj_set_user_data(ui_label_extruder_speed, (void *)sel);
}

// set extruder roller
void lv_roller_set_extrude(lv_event_t * e) {
    // Initialize parameter values from roller settings
    uint32_t sel = (uint32_t)lv_obj_get_user_data(ui_label_extruder_length);
    lv_roller_set_selected(ui_roller_set_extrude_length, sel, LV_ANIM_OFF);

    sel = (uint32_t)lv_obj_get_user_data(ui_label_extruder_speed);
    lv_roller_set_selected(ui_roller_set_extrude_speed, sel, LV_ANIM_OFF);
}
/***********************************************************/


// GIFs keep decoding on screens that are not shown (~15-20 % of the lvgl
// task with nothing on the panel changing): run their timers only while
// their screen is the active one
static lv_obj_t * img_welcome_gif = NULL;
static void gif_run_only_when_shown(lv_obj_t * obj) {
    if (obj == NULL) return;
    lv_gif_t * gif = (lv_gif_t *)obj;
    if (gif->timer == NULL) return;
    if (lv_obj_get_screen(obj) == lv_scr_act()) lv_timer_resume(gif->timer);
    else lv_timer_pause(gif->timer);
}

void lv_popup_warning(const char * warning, bool clickable);
void lv_popup_remove(lv_event_t * e) ;
// lvgl ui
void lvgl_ui_task(void * parameter) {
    // the guard watches the init too: a hang here leaves the screen dark
    lvgl_heartbeat_ms = millis();
    lvgl_stage = "init_button";
    lv_btn_init();
    lvgl_hal_init();
    lvgl_stage = "init_ui";
    ui_init();
    lvgl_stage = "init_ui_extra";

    lv_obj_t * label = lv_label_create(ui_ScreenTestImg);
    lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_label_set_text_static(label, FW_VERSION);

    // Add all button style
    lv_btn_add_style();

    // Set theme color
    lv_theme_color_style();

    // Add logo gif
    ui_img_main_gif = lv_gif_create(ui_ScreenMainGif);
    lv_gif_set_src(ui_img_main_gif, gif_idle[0]);
    lv_obj_align(ui_img_main_gif, LV_ALIGN_CENTER, 0, 0);

    // Add welcome gif
    img_welcome_gif = lv_gif_create(ui_ScreenWelcome);
    lv_gif_set_src(img_welcome_gif, &gif_welcome);
    lv_obj_align(img_welcome_gif, LV_ALIGN_CENTER, 0, -36);

    // Create a QR Code
    lv_obj_t * qr = lv_qrcode_create(ui_ScreenQRCode, 130, LV_COLOR_MAKE(0xff, 0xff, 0xff), LV_COLOR_MAKE(0, 0, 0));
    const char * data = "https://bigtreetech.github.io/docs/KNOMI2.html";
    lv_qrcode_update(qr, data, strlen(data));
    lv_obj_center(qr);

    // Initialize extruder speed/length roller options
    const char *extrude_len = {
        EXTRUDE_MM_0_LABEL "\n"\
        EXTRUDE_MM_1_LABEL "\n"\
        EXTRUDE_MM_2_LABEL "\n"\
        EXTRUDE_MM_3_LABEL "\n"\
        EXTRUDE_MM_4_LABEL
    };
    lv_roller_set_options(ui_roller_set_extrude_length, extrude_len, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_selected(ui_roller_set_extrude_length, 1, LV_ANIM_ON); // 5mm
    const char *EXTRUDE_MM_S = {
        EXTRUDE_MM_S_0_LABEL "\n"\
        EXTRUDE_MM_S_1_LABEL "\n"\
        EXTRUDE_MM_S_2_LABEL "\n"\
        EXTRUDE_MM_S_3_LABEL "\n"\
        EXTRUDE_MM_S_4_LABEL
    };
    lv_roller_set_options(ui_roller_set_extrude_speed, EXTRUDE_MM_S, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_selected(ui_roller_set_extrude_speed, 2, LV_ANIM_ON); // 10mm/s
    // Initialize extruder speed/length values from roller settings
    lv_btn_set_extrude(NULL);

    shot_done = xSemaphoreCreateBinary();

    for(;;) {
        lvgl_heartbeat_ms = millis();
        // lvgl task, must run in loop first.
        lvgl_stage = "timer_handler";
        int64_t t0 = esp_timer_get_time();
        lv_timer_handler();
        lvgl_handler_us += esp_timer_get_time() - t0;

        wifi_status_t status = wifi_get_connect_status();

        lvgl_stage = "wifi_screen";
        lv_loop_wifi_change_screen(status);

        if (status == WIFI_STATUS_CONNECTED) {

            lvgl_stage = "popups";
            lv_loop_popup_screen();
            lv_loop_http_error_popup();
            lvgl_stage = "set_temp";
            lv_loop_set_temp_screen();

            if (!moonraker.unconnected && !moonraker.unready) {
                // moonraker_task publishes a full snapshot under data_lock;
                // if it is copying right now, skip this tick
                if (xSemaphoreTake(moonraker.data_lock, 0) == pdTRUE) {
                    lvgl_stage = "moonraker_screen";
                    lv_loop_moonraker_change_screen();
                    lvgl_stage = "moonraker_values";
                    lv_loop_moonraker_change_screen_value();
                    xSemaphoreGive(moonraker.data_lock);
                }
            }
        }

        lvgl_stage = "auto_idle";
        lv_loop_auto_idle(status);
        lvgl_stage = "button";
        lv_loop_btn_event();
        lvgl_stage = "theme";
        lv_loop_theme_color_sync();
        lvgl_stage = "idle_clock";
        lv_idle_clock_refresh(false);
        lvgl_stage = "printer_select";
        lv_loop_printer_select();
        lvgl_stage = "roller_fetch";
        lv_loop_roller_fetch();
        lvgl_stage = "screenshot";
        lv_loop_screenshot();

        gif_run_only_when_shown(ui_img_main_gif);
        gif_run_only_when_shown(img_welcome_gif);

        lvgl_stage = "delay";
        delay(5);
    }
}
