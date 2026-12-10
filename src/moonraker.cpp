#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include "moonraker.h"
#include "knomi.h"

// #define MOONRAKER_DEBUG

// Percent-encode everything except RFC 3986 unreserved chars and '/', so
// filenames with spaces, '+', '#', '&', '%' or UTF-8 (Polish letters) reach
// Moonraker intact.
String url_encode_path(const String & s) {
    static const char hex[] = "0123456789ABCDEF";
    String out;
    out.reserve(s.length() * 3);
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = (uint8_t)s[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

void MOONRAKER::begin(void) {
    data_lock = xSemaphoreCreateMutex();
    queue_lock = xSemaphoreCreateMutex();
    memset(&data, 0, sizeof(data));
    data.current_layer = -1;
    data.total_layer = -1;
    clear_work();
}

void MOONRAKER::clear_work(void) {
    memset(&work, 0, sizeof(work));
    work.current_layer = -1;
    work.total_layer = -1;
    metadata_file = "";
    print_filename = "";
    gcode_start_byte = gcode_end_byte = 0;
    z_layer_candidate = -1;
    z_total_layer = -1;
    last_metadata_try_ms = 0;
    m73_seen = false;
    m73_progress = 0;
}

void MOONRAKER::request_reset(void) {
    xSemaphoreTake(data_lock, portMAX_DELAY);
    memset(&data, 0, sizeof(data));
    data.current_layer = -1;
    data.total_layer = -1;
    reset_requested = true;
    xSemaphoreGive(data_lock);
}

String MOONRAKER::request(const char * type, String path, bool show_errors, bool track_connection) {
    String ip = knomi_config.printers[knomi_config.active_printer].ip;
    String port = knomi_config.printers[knomi_config.active_printer].port;
    String url = "http://" + ip + ":" + port + path;
    String response = "";
    // status polls (moonraker_task only) keep one keep-alive connection
    // instead of a new TCP connection per request; POSTs and the settings
    // roller run in other tasks and use their own
    HTTPClient local_client;
    HTTPClient & client = track_connection ? poll_http : local_client;
    // replace all " " space to "%20" for http (gcode scripts in POST paths)
    url.replace(" ", "%20");
    if (track_connection) {
        String host = ip + ":" + port;
        if (host != poll_host) { // printer switched: never reuse the old socket
            poll_conn.stop();
            poll_host = host;
        }
        client.setReuse(true);
        client.begin(poll_conn, url);
    } else {
        client.begin(url);
    }
    bool is_get = (strcmp(type, "GET") == 0);
    client.setConnectTimeout(3000);
    client.setTimeout(is_get ? MOONRAKER_GET_TIMEOUT_MS : MOONRAKER_POST_TIMEOUT_MS);
    int code = client.sendRequest(type, "");
    if (track_connection) last_code = code;
    if (code > 0) {
        if (track_connection) {
            fail_count = 0;
            unconnected = false;
        }
        response = client.getString();
        if (code == 400 && show_errors && !response.isEmpty()) {
            JsonDocument json_parse;
            DeserializationError json_err = deserializeJson(json_parse, response);
            if (json_err) {
                Serial.printf("moonraker: failed to parse error response: %s\r\n", json_err.c_str());
            } else {
                // json_parse["error"]["message"] is already the plain message text
                String msg = json_parse["error"]["message"].as<String>();
                msg.replace("\\n", "\n");
                // shown by lv_loop_http_error_popup() on the LVGL task
                // data_lock: the LVGL task copies the text out under it
                xSemaphoreTake(data_lock, portMAX_DELAY);
                strlcpy(http_error_msg, msg.c_str(), sizeof(http_error_msg));
                http_error_pending = true;
                xSemaphoreGive(data_lock);
            }
        }
    } else {
        // only status polls decide "connected"; a slow POST (G28) timing out
        // or a single dropped poll must not raise the connection popup
        if (track_connection && ++fail_count >= MOONRAKER_FAIL_THRESHOLD) {
            fail_count = MOONRAKER_FAIL_THRESHOLD;
            unconnected = true;
        }
        Serial.printf("moonraker http %s error %d.\r\n", type, code);
        if (track_connection) poll_conn.stop(); // reconnect on the next poll
    }
    client.end(); //Free the resources (keeps poll_conn open for reuse)

#ifdef MOONRAKER_DEBUG
    Serial.printf("\r\n\r\n %s code:%d************ %s *******************\r\n\r\n", type, code, url.c_str());
    Serial.println(response.c_str());
    Serial.println("\r\n*******************************\r\n\r\n");
#endif

    return response;
}

// for callers outside moonraker_task (settings roller): never touches the
// connection state, which belongs to the status poll
String MOONRAKER::send_request(const char * type, String path, bool show_errors) {
    return request(type, path, show_errors, false);
}

void MOONRAKER::http_post_loop(void) {
    String path;
    xSemaphoreTake(queue_lock, portMAX_DELAY);
    if (post_queue.count == 0) {
        xSemaphoreGive(queue_lock);
        return;
    }
    path = post_queue.queue[post_queue.index_r];
    post_queue.queue[post_queue.index_r] = "";
    post_queue.index_r = (post_queue.index_r + 1) % QUEUE_LEN;
    post_queue.count--;
    xSemaphoreGive(queue_lock);
    request("POST", path, true, false);
}

bool MOONRAKER::post_to_queue(String path) {
    xSemaphoreTake(queue_lock, portMAX_DELAY);
    if (post_queue.count >= QUEUE_LEN) {
        xSemaphoreGive(queue_lock);
        Serial.println("moonraker post queue overflow!");
        // tell the user instead of dropping the tap silently; timeout 0: a
        // caller that already holds data_lock must not deadlock here
        if (xSemaphoreTake(data_lock, 0) == pdTRUE) {
            strlcpy(http_error_msg, "Printer busy:\ncommand not sent", sizeof(http_error_msg));
            http_error_pending = true;
            xSemaphoreGive(data_lock);
        }
        return false;
    }
    post_queue.queue[post_queue.index_w] = path;
    post_queue.index_w = (post_queue.index_w + 1) % QUEUE_LEN;
    post_queue.count++;
    xSemaphoreGive(queue_lock);
    return true;
}

bool MOONRAKER::post_gcode_to_queue(String gcode) {
    String path = "/printer/gcode/script?script=" + gcode;
    return post_to_queue(path);
}

// Klipper heater object for the OctoPrint-style tool name in the config:
// tool0 -> extruder, toolN -> extruderN, anything else is used as given
static String tool_object(const char * tool) {
    if (strncmp(tool, "tool", 4) == 0) {
        int n = atoi(tool + 4);
        return n > 0 ? "extruder" + String(n) : String("extruder");
    }
    return String(tool);
}

// One objects query per poll: Klipper state, _KNOMI_STATUS flags, print
// state, temperatures and progress come from the same snapshot. Objects the
// printer lacks (no knomi.cfg macro) come back as {}, so their flags read
// false. Same mapping as Moonraker's /api/printer (octoprint_compat), which
// is no longer needed: printing = printing or paused, pause = paused.
void MOONRAKER::get_status(void) {
    String path = "/printer/objects/query?webhooks=state"
        "&gcode_macro _KNOMI_STATUS"
        "&print_stats=state,filename,print_duration,filament_used,info"
        "&virtual_sdcard=progress,file_position"
        "&display_status=progress"
        "&toolhead=position"
        "&heater_bed=temperature,target"
        "&" + tool_object(knomi_config.printers[knomi_config.active_printer].tool) + "=temperature,target";
    String body = request("GET", path, false, true);
    // a failed request says nothing about Klipper's state: keep the last
    // values, the fail counter decides when the printer counts as gone
    if (last_code <= 0) return;
    if (last_code != 200 || body.isEmpty()) {
        unready = true; // Moonraker answers, Klippy is not connected
        return;
    }
    JsonDocument json_parse;
    DeserializationError json_err = deserializeJson(json_parse, body);
    if (json_err) {
        Serial.printf("moonraker: get_status parse error: %s\r\n", json_err.c_str());
        return;
    }
    JsonObject status = json_parse["result"]["status"];
    unready = strcmp(status["webhooks"]["state"] | "", "ready") != 0;
    if (unready) return;

    JsonObject m = status["gcode_macro _KNOMI_STATUS"];
    work.homing = m["homing"].as<bool>();
    work.probing = m["probing"].as<bool>();
    work.qgling = m["qgling"].as<bool>();
    work.heating_nozzle = m["heating_nozzle"].as<bool>();
    work.heating_bed = m["heating_bed"].as<bool>();

    String state = status["print_stats"]["state"] | "";
    work.pause = (state == "paused");
    work.printing = (state == "printing") || work.pause;
    work.print_failed = (state == "cancelled") || (state == "error");

    work.bed_actual = int16_t(lround(status["heater_bed"]["temperature"].as<double>()));
    work.bed_target = int16_t(lround(status["heater_bed"]["target"].as<double>()));
    JsonObject tool = status[tool_object(knomi_config.printers[knomi_config.active_printer].tool)];
    work.nozzle_actual = int16_t(lround(tool["temperature"].as<double>()));
    work.nozzle_target = int16_t(lround(tool["target"].as<double>()));

    if (work.printing) update_progress(status);
}

// only return gcode file name except path
// for example:"SD:/test/123.gcode"
// only return "123.gcode"
const char * path_only_gcode(const char * path)
{
  const char * name = strrchr(path, '/');

  if (name != NULL)
    return (name + 1);
  else
    return path;
}

// progress, layers and file metadata from the status poll's snapshot
void MOONRAKER::update_progress(JsonObject status) {
    String filename = status["print_stats"]["filename"] | "";
    if (filename != print_filename) {
        // a different print: nothing from the old file's metadata applies
        print_filename = filename;
        metadata_file = "";
        gcode_start_byte = gcode_end_byte = 0;
        work.slicer_estimated_time = 0;
        work.filament_total = 0;
        work.layer_height = work.first_layer_height = 0;
        work.total_layer = -1;
        work.current_layer = -1;
        z_layer_candidate = -1;
        z_total_layer = -1;
        last_metadata_try_ms = 0;
        m73_seen = false;
        m73_progress = 0;
    }
    strlcpy(work.file_path, path_only_gcode(filename.c_str()), sizeof(work.file_path));

    // metadata once per print; on failure retry at most every 10 s
    if (!print_filename.isEmpty() && metadata_file != print_filename &&
        (last_metadata_try_ms == 0 || millis() - last_metadata_try_ms > 10000)) {
        last_metadata_try_ms = millis();
        if (get_file_metadata(print_filename)) {
            metadata_file = print_filename;
        }
    }

    // progress: file-relative (Mainsail's default) when the metadata gives
    // the gcode byte range, otherwise virtual_sdcard's whole-file progress
    float progress = status["virtual_sdcard"]["progress"].as<float>();
    uint32_t pos = status["virtual_sdcard"]["file_position"].as<uint32_t>();
    if (metadata_file == print_filename && gcode_end_byte > gcode_start_byte) {
        if (pos <= gcode_start_byte) progress = 0;
        else if (pos >= gcode_end_byte) progress = 1;
        else progress = (float)(pos - gcode_start_byte) / (float)(gcode_end_byte - gcode_start_byte);
    }
    if (progress < 0) progress = 0;
    if (progress > 1) progress = 1;
    work.progress_f = progress; // the ETA model was tuned on this one
    work.progress = (uint8_t)lroundf(progress * 100);

    // shown %: the slicer's time-based M73 when the file has it (Orca does),
    // since bytes run ahead of time on slow first layers. Klipper reports M73
    // in display_status, but falls back to virtual_sdcard's progress when
    // there is none (or after a pause), so a value that differs once marks
    // this print as M73; then the last M73 value is kept through fallbacks.
    float sd = status["virtual_sdcard"]["progress"].as<float>();
    float ds = status["display_status"]["progress"].as<float>();
    if (fabsf(ds - sd) > 0.0005f) {
        m73_seen = true;
        m73_progress = ds;
    }
    if (m73_seen) work.progress = (uint8_t)lroundf(constrain(m73_progress, 0.0f, 1.0f) * 100);

    work.print_duration = (uint32_t)status["print_stats"]["print_duration"].as<double>();
    work.filament_used = status["print_stats"]["filament_used"].as<float>();

    JsonVariant tot_layer = status["print_stats"]["info"]["total_layer"];
    if (!tot_layer.isNull()) work.total_layer = tot_layer.as<int16_t>();

    // current_layer: prefer the slicer macro's live value; else derive it
    // from Z. A z-hop travel lifts Z for a moment, so a new value is only
    // taken once two polls in a row agree.
    JsonVariant cur_layer = status["print_stats"]["info"]["current_layer"];
    if (!cur_layer.isNull()) {
        work.current_layer = cur_layer.as<int16_t>();
    } else if (work.layer_height > 0) {
        if (z_total_layer > 0) work.total_layer = z_total_layer;
        if (work.filament_used <= 0) {
            // PRINT_START (homing, probing, mesh) moves Z but is no layer yet
            work.current_layer = -1;
            z_layer_candidate = -1;
            return;
        }
        double z = status["toolhead"]["position"][2].as<double>();
        int16_t computed = (int16_t)(1 + floor((z - work.first_layer_height) / work.layer_height + 0.001));
        if (computed < 1) computed = 1;
        if (work.total_layer > 0 && computed > work.total_layer) computed = work.total_layer;
        if (computed == z_layer_candidate || work.current_layer < 0) work.current_layer = computed;
        z_layer_candidate = computed;
    } else {
        work.current_layer = -1;
    }
}

bool MOONRAKER::get_file_metadata(const String & filename) {
    String meta = request("GET", "/server/files/metadata?filename=" + url_encode_path(filename), false, true);
    if (meta.isEmpty() || last_code != 200) {
        Serial.printf("moonraker: get_file_metadata failed (%d)\r\n", last_code);
        return false;
    }
    // the response carries thumbnail lists etc.; keep only what we use
    JsonDocument filter;
    JsonObject f = filter["result"].to<JsonObject>();
    f["estimated_time"] = true;
    f["layer_height"] = true;
    f["first_layer_height"] = true;
    f["layer_count"] = true;
    f["filament_total"] = true;
    f["gcode_start_byte"] = true;
    f["gcode_end_byte"] = true;
    f["object_height"] = true;
    JsonDocument json_parse;
    DeserializationError json_err = deserializeJson(json_parse, meta, DeserializationOption::Filter(filter));
    if (json_err) {
        Serial.printf("moonraker: get_file_metadata parse error: %s\r\n", json_err.c_str());
        return false;
    }
    JsonObject r = json_parse["result"];
    JsonVariant est = r["estimated_time"];
    work.slicer_estimated_time = est.isNull() ? 0 : (uint32_t)est.as<double>();
    work.layer_height = r["layer_height"] | 0.0f;
    work.first_layer_height = r["first_layer_height"] | 0.0f;
    work.filament_total = r["filament_total"] | 0.0f;
    gcode_start_byte = r["gcode_start_byte"] | 0u;
    gcode_end_byte = r["gcode_end_byte"] | 0u;
    JsonVariant lc = r["layer_count"];
    if (!lc.isNull()) work.total_layer = lc.as<int16_t>();
    float object_height = r["object_height"] | 0.0f;
    z_total_layer = -1;
    if (work.layer_height > 0 && object_height > work.first_layer_height)
        z_total_layer = (int16_t)lroundf((object_height - work.first_layer_height) / work.layer_height) + 1;
    return true;
}

void MOONRAKER::http_get_loop(void) {
    if (reset_requested) {
        xSemaphoreTake(data_lock, portMAX_DELAY);
        reset_requested = false;
        xSemaphoreGive(data_lock);
        clear_work();
        fail_count = 0;
        unconnected = false;
        unready = false;
    }

    get_status();
    if (last_code > 0 && !unready && !unconnected) {
        if (!work.printing && !print_filename.isEmpty()) {
            // print over: drop its file data so the next one starts clean
            moonraker_data_t keep = work;
            clear_work();
            work.bed_actual = keep.bed_actual;
            work.bed_target = keep.bed_target;
            work.nozzle_actual = keep.nozzle_actual;
            work.nozzle_target = keep.nozzle_target;
            work.homing = keep.homing;
            work.probing = keep.probing;
            work.qgling = keep.qgling;
            work.heating_nozzle = keep.heating_nozzle;
            work.heating_bed = keep.heating_bed;
            work.print_failed = keep.print_failed;
        }
    }

    // publish in one step; a printer switch during this cycle means the
    // data came (partly) from the old printer, so it is dropped
    xSemaphoreTake(data_lock, portMAX_DELAY);
    if (!reset_requested) data = work;
    xSemaphoreGive(data_lock);
}

MOONRAKER moonraker;

void moonraker_post_task(void * parameter) {
    for(;;) {
        moonraker.http_post_loop();
        delay(500);
    }
}

void moonraker_task(void * parameter) {

    xTaskCreate(moonraker_post_task, "moonraker post",
        8192,  // Stack size (bytes)
        NULL,  // Parameter to pass
        8,     // Task priority
        NULL   // Task handle
        );

    for(;;) {
        if (wifi_get_connect_status() == WIFI_STATUS_CONNECTED) {
            moonraker.http_get_loop();
        }
        delay(200);
    }
}

// Klipper Control: Restart Firmware Restart. /printer/restart, /printer/firmware_restart
// Service Control: stop start restart. POST /machine/services/stop|restart|start?service={name}
// Host Control: Reboot, Shutdown. POST /machine/shutdown, POST /machine/reboot

bool moonraker_eta(const moonraker_data_t & data, uint32_t * left_s, uint32_t * finish_s) {
    double d = data.print_duration;
    double p = data.progress_f;
    double est_file = (p > 0) ? d / p - d : 0;
    double est_fil = 0;
    if (data.filament_total > 0 && data.filament_used > 0)
        est_fil = d / (data.filament_used / data.filament_total) - d;
    double est_slicer = (data.slicer_estimated_time > 0) ? (double)data.slicer_estimated_time - d : 0;

    double measured_sum = 0;
    int measured_n = 0;
    if (d > 0 && est_file > 0) { measured_sum += est_file; measured_n++; }
    if (d > 0 && est_fil > 0) { measured_sum += est_fil; measured_n++; }
    double measured = measured_n ? measured_sum / measured_n : 0;

    double left;
    if (est_slicer > 0 && measured > 0) {
        // early on, d / p overshoots badly (slow, byte-heavy first layers:
        // 22 h instead of 6.6 h at 3 %), so trust the slicer by (1 - w).
        // w grows with progress, and faster once the elapsed time eats into
        // the slicer's total: a print slower than sliced has moved fully to
        // the measured value by the time the slicer estimate runs out.
        // shortcut: (d / S)^2 is a heuristic, tuned on two cases (see the
        // commit); revisit if ETAs look off on real prints
        double s = d / data.slicer_estimated_time;
        double w = p < 0 ? 0 : (p > 1 ? 1 : p);
        if (s * s > w) w = s * s > 1 ? 1 : s * s;
        left = (1 - w) * est_slicer + w * measured;
    } else if (measured > 0) {
        left = measured;
    } else if (est_slicer > 0) {
        left = est_slicer;
    } else {
        return false;
    }

    // cap at 99 h
    const double cap_s = 99.0 * 3600;
    *left_s = (uint32_t)(left > cap_s ? cap_s : left);
    *finish_s = *left_s;
    return true;
}
