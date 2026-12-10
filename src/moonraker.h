#ifndef MOONRAKER_H
#define MOONRAKER_H

#include <WString.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

typedef struct {
    int16_t bed_actual;
    int16_t bed_target;
    int16_t nozzle_actual;
    int16_t nozzle_target;
    uint8_t progress;  // 0-100 shown: slicer M73 if the file has it, else file-relative
    float progress_f;  // 0.0-1.0 file-relative (Mainsail's default), for the ETA math
    char file_path[128]; // name without the path; the web card ellipsizes it
    int16_t current_layer; // -1 when the slicer/macro never reported layer info for this print
    int16_t total_layer;
    uint32_t print_duration; // seconds elapsed (Klipper: excludes pre-extrusion time and pauses)
    uint32_t slicer_estimated_time; // seconds, from gcode metadata; 0 = not available for this file
    float filament_used;  // mm, print_stats
    float filament_total; // mm, gcode metadata; 0 = unknown
    float layer_height; // from gcode metadata; 0 = unknown -> can't derive current_layer from Z
    float first_layer_height;

    bool pause;
    bool printing;    // is klipper in a printing task (including printing, pausing, paused, cancelling)
    bool print_failed; // print_stats.state is cancelled or error: the last print did not finish
    bool homing;
    bool probing;
    bool qgling;
    bool heating_nozzle;
    bool heating_bed;
} moonraker_data_t;

#define QUEUE_LEN 5
typedef struct {
    String queue[QUEUE_LEN];
    uint8_t index_r;  // Ring buffer read position
    uint8_t index_w;  // Ring buffer write position
    uint8_t count;    // Count of commands in the queue
} post_queue_t;

// consecutive failed status polls before the "Moonraker Connect failed"
// popup shows; a single dropped request mid-print is not a lost printer
#define MOONRAKER_FAIL_THRESHOLD 3
#define MOONRAKER_GET_TIMEOUT_MS 5000
// some gcode (G28, QGL) only answers when it has finished
#define MOONRAKER_POST_TIMEOUT_MS 60000

class MOONRAKER {
    public:
        volatile bool unconnected;   // is KNOMI connected to moonraker
        volatile bool unready; // is moonraker connected to klipper
        // published snapshot for the LVGL task; read it only while holding
        // data_lock (moonraker_task fills `work` and copies it in one go)
        moonraker_data_t data;
        SemaphoreHandle_t data_lock;
        // set by send_request() when a request 400s; picked up and shown by
        // lv_loop_http_error_popup() on the LVGL task (LVGL must not be
        // called from moonraker_task); both written and read under data_lock
        char http_error_msg[160];
        volatile bool http_error_pending;
        void begin(void);
        void http_get_loop(void);
        void http_post_loop(void);
        bool post_to_queue(String path);
        bool post_gcode_to_queue(String gcode);
        String send_request(const char * type, String path, bool show_errors = true);
        // active printer changed: clears the published data now and makes
        // moonraker_task drop whatever it was fetching from the old printer
        void request_reset(void);

    private:
        post_queue_t post_queue;
        SemaphoreHandle_t queue_lock;
        moonraker_data_t work;  // only touched by moonraker_task
        String metadata_file;   // file whose metadata is in `work`; set only after a successful fetch
        String print_filename;  // print_stats.filename of the current print
        uint32_t gcode_start_byte, gcode_end_byte;
        int16_t z_layer_candidate;
        // layer count matching the Z-derived current layer: from the object
        // height, since the slicer's layer_count also counts support layers
        // printed at their own height (979 vs 646 on a real print)
        int16_t z_total_layer;
        uint32_t last_metadata_try_ms;
        bool m73_seen;          // this print's file sends M73 (display_status != virtual_sdcard)
        float m73_progress;     // last M73 value, 0.0-1.0
        // keep-alive connection for the status poll (moonraker_task only)
        HTTPClient poll_http;
        WiFiClient poll_conn;
        String poll_host;       // ip:port poll_conn is connected to
        int last_code;          // HTTP code of the last status-poll request (<= 0: transport error)
        uint8_t fail_count;
        volatile bool reset_requested;
        String request(const char * type, String path, bool show_errors, bool track_connection);
        void clear_work(void);
        void get_status(void);
        void update_progress(JsonObject status);
        bool get_file_metadata(const String & filename);
};

extern MOONRAKER moonraker;

// Time left, shared by the screen and /api/status:
//   file     = print_duration / progress - print_duration (file-relative progress)
//   filament = print_duration / (filament_used / filament_total) - print_duration
//   slicer   = estimated_time - print_duration
// Methods giving <= 0 are dropped. measured = mean(file, filament);
// left = (1 - w) * slicer + w * measured when both exist, with
// w = max(progress, (print_duration / slicer_total)^2),
// else whichever exists. finish_s = left_s ("Done" = now + left).
// Capped at 99 h. Returns false when nothing is known yet.
bool moonraker_eta(const moonraker_data_t & d, uint32_t * left_s, uint32_t * finish_s);

// percent-encode a file path for a Moonraker query string (keeps '/')
String url_encode_path(const String & s);

#endif
