#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include "moonraker.h"
#include "knomi.h"

// #define MOONRAKER_DEBUG

String MOONRAKER::send_request(const char * type, String path, bool show_errors) {
    String ip = knomi_config.printers[knomi_config.active_printer].ip;
    String port = knomi_config.printers[knomi_config.active_printer].port;
    String url = "http://" + ip + ":" + port + path;
    String response = "";
    HTTPClient client;
    // replace all " " space to "%20" for http
    url.replace(" ", "%20");
    client.begin(url);
    // set timeout to 60 seconds since some gcode like G28 need long time to feedback
    client.setTimeout(60000);
    int code = client.sendRequest(type, "");
    // http request success
    if (code > 0) {
        unconnected = false;
        response = client.getString();
        if (code == 400 && show_errors) {
            if (!response.isEmpty()) {
                // Serial.println(response.c_str());
                DynamicJsonDocument json_parse(response.length() * 2);
                DeserializationError json_err = deserializeJson(json_parse, response);
                if (json_err) {
                    Serial.printf("moonraker: failed to parse error response: %s\r\n", json_err.c_str());
                    return response;
                }
                // json_parse["error"]["message"] is already the plain message text,
                // no further trimming needed (it used to be double-trimmed here
                // under the wrong assumption that it still held the raw envelope).
                String msg = json_parse["error"]["message"].as<String>();
#ifdef MOONRAKER_DEBUG
                Serial.println(msg.c_str());
#endif
                msg.replace("\\n", "\n");
                // don't call lv_popup_warning() (LVGL) directly here - this runs
                // on moonraker_task, not the LVGL task. lv_loop_http_error_popup()
                // (lvgl_usr.cpp main loop) picks this up and shows it from the
                // right task instead.
                strlcpy(http_error_msg, msg.c_str(), sizeof(http_error_msg) - 1);
                http_error_msg[sizeof(http_error_msg) - 1] = 0;
                http_error_pending = true;
            }
        }
    } else {
        /*
         * since some gcode need long time cause code=-11 error
         * so don't set status when POST gcode
         * only set when GET
         */
        if (strcmp(type, "GET") == 0)
            unconnected = true;
        Serial.printf("moonraker http %s error.\r\n", type);
    }
    client.end(); //Free the resources

#ifdef MOONRAKER_DEBUG
    Serial.printf("\r\n\r\n %s code:%d************ %s *******************\r\n\r\n", type, code, url.c_str());
    Serial.println(response.c_str());
    Serial.println("\r\n*******************************\r\n\r\n");
#endif

    return response;
}

void MOONRAKER::http_post_loop(void) {
    if (post_queue.count == 0) return;
    send_request("POST", post_queue.queue[post_queue.index_r]);
    post_queue.count--;
    post_queue.index_r = (post_queue.index_r + 1) % QUEUE_LEN;
}

bool MOONRAKER::post_to_queue(String path) {
    if (post_queue.count >= QUEUE_LEN) {
        Serial.println("moonraker post queue overflow!");
        return false;
    }
    post_queue.queue[post_queue.index_w] = path;
    post_queue.index_w = (post_queue.index_w + 1) % QUEUE_LEN;
    post_queue.count++;
#ifdef MOONRAKER_DEBUG
    Serial.printf("\r\n\r\n ************ post queue *******************\r\n\r\n");
    Serial.print("count: ");   Serial.println(post_queue.count);
    Serial.print("index_w: "); Serial.println(post_queue.index_w);
    Serial.print("queue: ");   Serial.println(path);
    Serial.println("\r\n*******************************\r\n\r\n");
#endif
    return true;
}

bool MOONRAKER::post_gcode_to_queue(String gcode) {
    String path = "/printer/gcode/script?script=" + gcode;
    return post_to_queue(path);
}

void MOONRAKER::get_printer_ready(void) {
    String webhooks = send_request("GET", "/printer/objects/query?webhooks");
    if (!webhooks.isEmpty()) {
        DynamicJsonDocument json_parse(webhooks.length() * 2);
        DeserializationError json_err = deserializeJson(json_parse, webhooks);
        if (json_err) {
            Serial.printf("moonraker: get_printer_ready parse error: %s\r\n", json_err.c_str());
            unready = true;
            return;
        }
        String state = json_parse["result"]["status"]["webhooks"]["state"].as<String>();
        unready = (state == "ready") ? false : true;
#ifdef MOONRAKER_DEBUG
        Serial.print("unready: ");
        Serial.println(unready);
#endif
    } else {
        unready = true;
        Serial.println("Empty: moonraker: get_printer_ready");
    }
}

void MOONRAKER::get_printer_info(void) {
    String printer_info = send_request("GET", "/api/printer");
    if (!printer_info.isEmpty()) {
        DynamicJsonDocument json_parse(printer_info.length() * 2);
        DeserializationError json_err = deserializeJson(json_parse, printer_info);
        if (json_err) {
            Serial.printf("moonraker: get_printer_info parse error: %s\r\n", json_err.c_str());
            return;
        }
        data.pause = json_parse["state"]["flags"]["pausing"].as<bool>(); // pausing
        data.pause |= json_parse["state"]["flags"]["paused"].as<bool>(); // paused
        data.printing = json_parse["state"]["flags"]["printing"].as<bool>(); // printing
        data.printing |= json_parse["state"]["flags"]["cancelling"].as<bool>(); // cancelling
        data.printing |= data.pause; // pause
        data.bed_actual = int16_t(json_parse["temperature"]["bed"]["actual"].as<double>() + 0.5f);
        data.bed_target = int16_t(json_parse["temperature"]["bed"]["target"].as<double>() + 0.5f);
        const char * tool = knomi_config.printers[knomi_config.active_printer].tool;
        data.nozzle_actual = int16_t(json_parse["temperature"][tool]["actual"].as<double>() + 0.5f);
        data.nozzle_target = int16_t(json_parse["temperature"][tool]["target"].as<double>() + 0.5f);
#ifdef MOONRAKER_DEBUG
        Serial.print("unconnected: ");
        Serial.println(unconnected);
        Serial.print("unready: ");
        Serial.println(unready);
        Serial.print("printing: ");
        Serial.println(data.printing);
        Serial.print("bed_actual: ");
        Serial.println(data.bed_actual);
        Serial.print("bed_target: ");
        Serial.println(data.bed_target);
        Serial.print("nozzle_actual: ");
        Serial.println(data.nozzle_actual);
        Serial.print("nozzle_target: ");
        Serial.println(data.nozzle_target);
#endif
    } else {
        Serial.println("Empty: moonraker: get_printer_info");
    }
}

// only return gcode file name except path
// for example:"SD:/test/123.gcode"
// only return "123.gcode"
const char * path_only_gcode(const char * path)
{
  char * name = strrchr(path, '/');

  if (name != NULL)
    return (name + 1);
  else
    return path;
}

void MOONRAKER::get_progress(void) {
    // print_stats tagged on here (not a separate request) - current_layer/
    // total_layer live there if the slicer calls SET_PRINT_STATS_INFO (most
    // don't by default). toolhead is tagged on too as a fallback: Z position
    // plus layer_height/first_layer_height from gcode metadata (fetched
    // below) lets us derive the current layer the same way slicer/phone
    // "live view" features do, without needing that macro at all.
    // toolhead=position (not the bare "toolhead") - the full object includes
    // axis_minimum/maximum, velocity limits, etc. which did nothing for us
    // but bloated every ~200ms poll during printing; that extra allocation
    // pressure is suspected of starving the webserver task's heap (users saw
    // the web UI time out / drop connections mid-print after this field was
    // added - the plain static page itself started taking 4-8s to serve).
    String display_status = send_request("GET", "/printer/objects/query?virtual_sdcard&print_stats&toolhead=position");
    if (!display_status.isEmpty()) {
        DynamicJsonDocument json_parse(display_status.length() * 2);
        DeserializationError json_err = deserializeJson(json_parse, display_status);
        if (json_err) {
            Serial.printf("moonraker: get_progress parse error: %s\r\n", json_err.c_str());
            return;
        }
        data.progress = (uint8_t)(json_parse["result"]["status"]["virtual_sdcard"]["progress"].as<double>() * 100 + 0.5f);
        String path = json_parse["result"]["status"]["virtual_sdcard"]["file_path"].as<String>();
        strlcpy(data.file_path, path_only_gcode(path.c_str()), sizeof(data.file_path) - 1);
        data.file_path[sizeof(data.file_path) - 1] = 0;

        // total_layer: keep whatever get_file_metadata() derived from the
        // gcode's layer_count below if print_stats.info never reports it -
        // don't let a null here stomp that back to -1 every poll.
        JsonVariant tot_layer = json_parse["result"]["status"]["print_stats"]["info"]["total_layer"];
        if (!tot_layer.isNull()) data.total_layer = tot_layer.as<int16_t>();

        // current_layer: prefer the slicer macro's live value; fall back to
        // deriving it from Z height once metadata has given us layer_height
        JsonVariant cur_layer = json_parse["result"]["status"]["print_stats"]["info"]["current_layer"];
        if (!cur_layer.isNull()) {
            data.current_layer = cur_layer.as<int16_t>();
        } else if (data.layer_height > 0) {
            double z = json_parse["result"]["status"]["toolhead"]["position"][2].as<double>();
            int16_t computed = (int16_t)(1 + floor((z - data.first_layer_height) / data.layer_height + 0.001));
            if (computed < 1) computed = 1;
            if (data.total_layer > 0 && computed > data.total_layer) computed = data.total_layer;
            data.current_layer = computed;
        } else {
            data.current_layer = -1;
        }
        data.print_duration = (uint32_t)json_parse["result"]["status"]["print_stats"]["print_duration"].as<double>();

        // fetch the slicer's own time estimate once per print (not every poll -
        // it's a separate request and the metadata doesn't change mid-print).
        // get_progress() is only ever called while data.printing is true (see
        // http_get_loop()), so re-fetching only on a changed path is enough -
        // a stale estimate from a finished print can't linger into the next
        // one under a different filename.
        static String last_metadata_path;
        if (!path.isEmpty() && path != last_metadata_path) {
            last_metadata_path = path;
            // Moonraker's metadata endpoint wants the filename relative to
            // the gcodes root, not virtual_sdcard's full filesystem path
            // (e.g. "/home/.../gcodes/foo.gcode") - the latter 404s outright,
            // which silently left slicer_estimated_time at 0 for every print.
            get_file_metadata(path_only_gcode(path.c_str()));
        }
#ifdef MOONRAKER_DEBUG
        Serial.print("progress: ");
        Serial.println(data.progress);
        Serial.print("path: ");
        Serial.println(data.file_path);
#endif
    } else {
        Serial.println("Empty: moonraker: get_progress");
    }
}

void MOONRAKER::get_file_metadata(String filename) {
    // '+' in a query string means literal space to Moonraker's (Tornado)
    // parser, so an un-escaped '+' in the filename itself (e.g. slicer
    // post-processing scripts that embed '+' directly, like this user's
    // "Sun+Earth+MoonKitcard...") makes Moonraker look up the wrong (space-
    // containing) filename and 404 - silently leaving slicer_estimated_time
    // at 0 and falling back to the less accurate progress-based ETA. send_
    // request()'s blanket " " -> "%20" replace doesn't help here since '+'
    // isn't a space in the source string, it just collides with the query
    // string convention once sent as-is.
    filename.replace("+", "%2B");
    String meta = send_request("GET", "/server/files/metadata?filename=" + filename);
    if (!meta.isEmpty()) {
        DynamicJsonDocument json_parse(meta.length() * 2);
        DeserializationError json_err = deserializeJson(json_parse, meta);
        if (json_err) {
            Serial.printf("moonraker: get_file_metadata parse error: %s\r\n", json_err.c_str());
            return;
        }
        // not every slicer embeds this - 0 means "fall back to the
        // progress-based estimate" on the display side
        JsonVariant est = json_parse["result"]["estimated_time"];
        data.slicer_estimated_time = est.isNull() ? 0 : (uint32_t)est.as<double>();

        // layer_height/first_layer_height let get_progress() derive the
        // current layer from live Z when the slicer never calls
        // SET_PRINT_STATS_INFO (the common case) - see get_progress().
        // layer_count is the total layer fallback for the same reason.
        JsonVariant lh = json_parse["result"]["layer_height"];
        JsonVariant flh = json_parse["result"]["first_layer_height"];
        JsonVariant lc = json_parse["result"]["layer_count"];
        data.layer_height = lh.isNull() ? 0 : lh.as<float>();
        data.first_layer_height = flh.isNull() ? 0 : flh.as<float>();
        if (!lc.isNull()) data.total_layer = lc.as<int16_t>();
    } else {
        Serial.println("Empty: moonraker: get_file_metadata");
    }
}

void MOONRAKER::get_knomi_status(void) {
    // not every printer this device connects to necessarily has knomi.cfg's
    // _KNOMI_STATUS macro (it's a custom addition, not standard Klipper) -
    // Moonraker 400s "Invalid object type" for printers without it, and that
    // shouldn't surface as a user-facing error popup on every single poll.
    String knomi_status = send_request("GET", "/printer/objects/query?gcode_macro%20_KNOMI_STATUS", false);
    if (!knomi_status.isEmpty()) {
        DynamicJsonDocument json_parse(knomi_status.length() * 2);
        DeserializationError json_err = deserializeJson(json_parse, knomi_status);
        if (json_err) {
            Serial.printf("moonraker: get_knomi_status parse error: %s\r\n", json_err.c_str());
            return;
        }
        data.homing = json_parse["result"]["status"]["gcode_macro _KNOMI_STATUS"]["homing"].as<bool>();
        data.probing = json_parse["result"]["status"]["gcode_macro _KNOMI_STATUS"]["probing"].as<bool>();
        data.qgling = json_parse["result"]["status"]["gcode_macro _KNOMI_STATUS"]["qgling"].as<bool>();
        data.heating_nozzle = json_parse["result"]["status"]["gcode_macro _KNOMI_STATUS"]["heating_nozzle"].as<bool>();
        data.heating_bed = json_parse["result"]["status"]["gcode_macro _KNOMI_STATUS"]["heating_bed"].as<bool>();
#ifdef MOONRAKER_DEBUG
        Serial.print("homing: ");
        Serial.println(data.homing);
        Serial.print("probing: ");
        Serial.println(data.probing);
        Serial.print("qgling: ");
        Serial.println(data.qgling);
        Serial.print("heating_nozzle: ");
        Serial.println(data.heating_nozzle);
        Serial.print("heating_bed: ");
        Serial.println(data.heating_bed);
#endif
    } else {
        Serial.println("Empty: moonraker: get_knomi_status");
    }
}

void MOONRAKER::http_get_loop(void) {
    data_unlock = false;
    get_printer_ready();
    if (!unready) {
        // get_knomi_status() must before get_printer_info()
        // avoid homing, qgling, etc action flag = 1
        // but printing flag has not refresh
        get_knomi_status();
        get_printer_info();
        if (data.printing) {
            get_progress();
        }
    }
    data_unlock = true;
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
        4096,  // Stack size (bytes)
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
