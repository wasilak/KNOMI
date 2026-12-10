#ifndef KNOMI_H
#define KNOMI_H

#include "pinout.h"
#include "config.h"
#include <WiFi.h>
#include "lvgl.h"

typedef void (*p_function_t)(void);

#define MAX_PRINTERS 4
typedef struct {
    char name[16];
    char ip[65]; // "192.168.255.255" or "<hostname>.local"
    char port[6]; // "65536", max_len=6
    char tool[7]; // "tool0"
} printer_profile_t;

typedef struct {
    char sta_ssid[33];
    char sta_pwd[65];
    wifi_auth_mode_t sta_auth;
    char ap_ssid[33];
    char ap_pwd[65];
    char hostname[16];
    printer_profile_t printers[MAX_PRINTERS];
    uint8_t active_printer; // index into printers[], only one is connected to at a time
    char mode[6]; // "ap":WIFI_MODE_AP, "sta":WIFI_MODE_STA, "apsta":WIFI_MODE_APSTA
    lv_color_t theme_color;
    char web_password[65]; // HTTP Basic Auth password for the config web UI; empty = no auth required
    bool screensaver_enabled; // true = idle GIF after 60s (default); false = live status screen instead
    int16_t tz_offset_minutes; // UTC offset for NTP time / ETA finish-time display, e.g. +330 for IST
    // ---- fields above: EEPROM layout 0x20261009; add new fields below only ----
    char tz_posix[48]; // POSIX TZ rule with DST, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"; empty = use tz_offset_minutes
} knomi_config_t;

// size of the 0x20261009 layout, for migrating older EEPROM contents
#define KNOMI_CONFIG_V1_SIZE offsetof(knomi_config_t, tz_posix)

typedef struct {
    int32_t rssi[SCAN_SSIDS_NUM]; // RSSI returned RSSI values
    char ssid[SCAN_SSIDS_NUM][65]; // SSIDs returned by the wifi scan.
    wifi_auth_mode_t authmode[SCAN_SSIDS_NUM]; // encryptionType
    uint8_t connected[SCAN_SSIDS_NUM];
    uint8_t count; // Number of WiFi Scanned
} knomi_wifi_scan_t;

extern knomi_config_t knomi_config;
extern knomi_wifi_scan_t wifi_scan;

#define WEB_POST_NULL                 (0)
#define WEB_POST_LOCAL_HOSTNAME       BIT(0)
#define WEB_POST_WIFI_CONFIG_MODE     BIT(1)
#define WEB_POST_WIFI_CONFIG_AP       BIT(2)
#define WEB_POST_WIFI_CONFIG_STA      BIT(3)
#define WEB_POST_MOONRAKER            BIT(4)
#define WEB_POST_WIFI_REFRESH         BIT(5)
#define WEB_POST_RESTART              BIT(6)

#define LOCAL_POST_LV_THEME_COLOR     BIT(7)
#define WEB_POST_WEB_PASSWORD         BIT(8)
#define WEB_POST_SCREENSAVER          BIT(9)
#define WEB_POST_TIMEZONE             BIT(10)
#define EEPROM_PARA_CHANGED     (WEB_POST_WIFI_CONFIG_AP   | \
                                 WEB_POST_WIFI_CONFIG_STA  | \
                                 WEB_POST_WIFI_CONFIG_MODE | \
                                 WEB_POST_LOCAL_HOSTNAME   | \
                                 WEB_POST_MOONRAKER        | \
                                 WEB_POST_WEB_PASSWORD     | \
                                 WEB_POST_SCREENSAVER      | \
                                 WEB_POST_TIMEZONE         | \
                                 LOCAL_POST_LV_THEME_COLOR)


void knomi_config_require_change(uint16_t require);
// bumped by the wifi task each time a scan finishes
uint32_t wifi_scan_generation(void);
// apply knomi_config's timezone (POSIX rule or fixed offset) and start NTP
void wifi_apply_time(void);
wifi_auth_mode_t wifi_get_ahth_mode_from_scanned_list(void);

void knomi_factory_reset(void);

// LVGL task watchdog: the lvgl ui task stamps lvgl_heartbeat_ms every loop
// and names its current step in lvgl_stage; main.cpp's guard restarts the
// device when the loop stops and keeps the step across the restart
extern volatile const char * lvgl_stage;
extern volatile uint32_t lvgl_heartbeat_ms;
// perf counters (cumulative, read by /api/status): time inside
// lv_timer_handler(), time and pixels in the display flush
extern volatile uint64_t lvgl_handler_us, lvgl_flush_us, lvgl_flush_px;
extern uint32_t usj_conf0_at_boot; // USB_SERIAL_JTAG_CONF0 before the display init (bit 14 = USB pad enable)
const char * lvgl_last_freeze(void); // step of the freeze behind the last restart, "" if none
// /api/screenshot: asks the lvgl ui task to render the shown screen and waits
// for it; returns TFT_WIDTH x TFT_HEIGHT native RGB565 pixels or NULL
const uint16_t * lvgl_screenshot(uint32_t timeout_ms);

typedef enum {
    WIFI_STATUS_ERROR, // no station ssid or connect failed
    WIFI_STATUS_CONNECTING,
    WIFI_STATUS_CONNECTED,
    WIFI_STATUS_DISCONNECT,
    WIFI_STATUS_INIT,
}wifi_status_t;

wifi_status_t wifi_get_connect_status(void);

extern int32_t lis2dw12_acc[3];

// Macros for array numbers
#define ACOUNT(n) (sizeof(n) / sizeof(n[0]))
// Macros to make a string from a macro
#define STRINGIFY_(M) #M
#define STRINGIFY(M) STRINGIFY_(M)

// Preheat
#define PREHEAT_0_NOZZLE 0
#define PREHEAT_0_BED    0
#define PREHEAT_0_LABEL "CoolDown"
#define PREHEAT_1_NOZZLE 200
#define PREHEAT_1_BED    60
#define PREHEAT_1_LABEL "PLA:" STRINGIFY(PREHEAT_1_NOZZLE) "/" STRINGIFY(PREHEAT_1_BED) "℃"
#define PREHEAT_2_NOZZLE 240
#define PREHEAT_2_BED    70
#define PREHEAT_2_LABEL "PETG:" STRINGIFY(PREHEAT_2_NOZZLE) "/" STRINGIFY(PREHEAT_2_BED) "℃"
#define PREHEAT_3_NOZZLE 230
#define PREHEAT_3_BED    90
#define PREHEAT_3_LABEL "ABS:" STRINGIFY(PREHEAT_3_NOZZLE) "/" STRINGIFY(PREHEAT_3_BED) "℃"
#define PREHEAT_4_NOZZLE 170
#define PREHEAT_4_BED    50
#define PREHEAT_4_LABEL "WOOD:" STRINGIFY(PREHEAT_4_NOZZLE) "/" STRINGIFY(PREHEAT_4_BED) "℃"
#define PREHEAT_5_NOZZLE 220
#define PREHEAT_5_BED    50
#define PREHEAT_5_LABEL "TPU:" STRINGIFY(PREHEAT_5_NOZZLE) "/" STRINGIFY(PREHEAT_5_BED) "℃"
#define PREHEAT_6_NOZZLE 250
#define PREHEAT_6_BED    90
#define PREHEAT_6_LABEL "NYLON:" STRINGIFY(PREHEAT_6_NOZZLE) "/" STRINGIFY(PREHEAT_6_BED) "℃"

// Extrude length, mm
#define EXTRUDE_MM_0 1
#define EXTRUDE_MM_0_LABEL STRINGIFY(EXTRUDE_MM_0)"mm"
#define EXTRUDE_MM_1 5
#define EXTRUDE_MM_1_LABEL STRINGIFY(EXTRUDE_MM_1)"mm"
#define EXTRUDE_MM_2 10
#define EXTRUDE_MM_2_LABEL STRINGIFY(EXTRUDE_MM_2)"mm"
#define EXTRUDE_MM_3 50
#define EXTRUDE_MM_3_LABEL STRINGIFY(EXTRUDE_MM_3)"mm"
#define EXTRUDE_MM_4 100
#define EXTRUDE_MM_4_LABEL STRINGIFY(EXTRUDE_MM_4)"mm"
// mm/s to mm/min
#define MMS_TO_MMM(n) ((n) * 60)
// Extrude speed, mm/s
#define EXTRUDE_MM_S_0 1
#define EXTRUDE_MM_S_0_LABEL STRINGIFY(EXTRUDE_MM_S_0)"mm/s"
#define EXTRUDE_MM_S_1 5
#define EXTRUDE_MM_S_1_LABEL STRINGIFY(EXTRUDE_MM_S_1)"mm/s"
#define EXTRUDE_MM_S_2 10
#define EXTRUDE_MM_S_2_LABEL STRINGIFY(EXTRUDE_MM_S_2)"mm/s"
#define EXTRUDE_MM_S_3 50
#define EXTRUDE_MM_S_3_LABEL STRINGIFY(EXTRUDE_MM_S_3)"mm/s"
#define EXTRUDE_MM_S_4 100
#define EXTRUDE_MM_S_4_LABEL STRINGIFY(EXTRUDE_MM_S_4)"mm/s"

#endif
