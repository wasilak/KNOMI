#include <ESPAsyncWebServer.h>
#include <AsyncElegantOTA.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <esp_ota_ops.h>

#include "knomi.h"
#include "moonraker.h"

static AsyncWebServer server(SERVER_PORT);
static constexpr uint32_t W = 240, H = 240, HDR = 54, LEN = HDR + W * H * 3; // /api/screenshot BMP

const char captive_html[] PROGMEM = R"rawliteral(<html>
<head>
<meta http-equiv="refresh" content="2;url=/" />
<title>For makers! By makers!</title>
</head>
<body>
You've successfully connected to the BTT KNOMI Screen. Click <a href="/">here</a> to go to the homepage.
</body>
</html>)rawliteral";

// This is a wrapper for a normal Async handler that allows the captive portal to intercept
// all requests regardless of their destination.
class CaptiveRequestHandler : public AsyncWebHandler {
public:
  CaptiveRequestHandler() {}
  virtual ~CaptiveRequestHandler() {}

  bool canHandle(AsyncWebServerRequest *request) const override {
    return true;
  }

  void handleRequest(AsyncWebServerRequest *request) override {
    request->send(200, "text/html", captive_html);
  }
};

// text placed into the page must be escaped: scanned SSIDs are chosen by
// whoever runs a network nearby, and stored names end up in attributes
static String html_escape(const char * s) {
    String out;
    for (; *s; s++) {
        switch (*s) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += *s;
        }
    }
    return out;
}

static String attr_value(const char * s) {
    return String("value=\"") + html_escape(s) + "\"";
}

static bool web_auth_ok(AsyncWebServerRequest *request) {
    return !knomi_config.web_password[0] || request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password);
}

// CSRF guard for state-changing requests: a browser always sends Origin
// (or at least Referer) on cross-site POSTs. Tools like curl send neither.
static bool same_origin(AsyncWebServerRequest *request) {
    String self = "http://" + request->host();
    if (request->hasHeader("Origin") && request->header("Origin") != "null") {
        return request->header("Origin") == self;
    }
    if (request->hasHeader("Referer")) {
        String ref = request->header("Referer");
        return ref == self || ref.startsWith(self + "/");
    }
    return true;
}

static bool ota_auth_check(AsyncWebServerRequest *request) {
    if (request->method() == HTTP_POST && !same_origin(request)) return false;
    return web_auth_ok(request);
}

// Short result pages after a form POST, in the same style as the main page.
// `text` is HTML; escape any user value before putting it in.
static void send_message(AsyncWebServerRequest *request, const String & text, int reload_s) {
    String html = "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">";
    if (reload_s > 0) html += "<meta http-equiv=\"refresh\" content=\"" + String(reload_s) + ";url=/\">";
    html += "<title>KNOMI</title><style>"
        "body{margin:0;min-height:100vh;display:grid;place-items:center;font-family:system-ui,sans-serif;"
        "color:#ece8f6;background:#0e0a18 radial-gradient(60rem 30rem at 10% -10%,rgba(124,58,237,.3),transparent 60%)}"
        ".box{max-width:420px;margin:20px;padding:24px;border-radius:16px;background:#211938;border:1px solid #31264f;line-height:1.5}"
        "a{display:inline-block;margin-top:14px;padding:10px 18px;border-radius:10px;color:#fff;text-decoration:none;"
        "background:linear-gradient(135deg,#7c3aed,#c026d3)}"
        "</style></head><body><div class=\"box\">";
    html += text;
    html += "<br><a href=\"/\">Back to KNOMI</a></div></body></html>";
    request->send(200, "text/html", html);
}

// This function will populate variables on the main html index page.
// Variables include WiFi SSIDs/RSSIs and the current mode.
String knomi_html_processor(const String& var){
    String value = "";
    if (var == "wifi_list") {
        for (uint8_t i = 0; i < wifi_scan.count; i++) {
            value += R"rawliteral(<tr class="showpop" data-modal="modalOne"> <td class="ssid" >)rawliteral";
            value += html_escape(wifi_scan.ssid[i]);
            value += "</td> <td>";
            value += wifi_scan.rssi[i];
            value += "</td> <td>";
            value += wifi_scan.connected[i] ? "connected" : "";
            value += "</td> </tr>";
        }
    } else if (var.startsWith("printer") && var.length() > 9 && var.charAt(8) == '_') {
        // "printerN_field", N in [0, MAX_PRINTERS); field length varies
        // (name/ip/port/tool/active), so only the fixed "printerN_" prefix
        // (9 chars) can be length-checked here, not the whole placeholder.
        uint8_t idx = var.charAt(7) - '0';
        String field = var.substring(9);
        if (idx < MAX_PRINTERS) {
            printer_profile_t * p = &knomi_config.printers[idx];
            if (field == "name") {
                value = attr_value(p->name);
            } else if (field == "ip") {
                value = attr_value(p->ip);
            } else if (field == "port") {
                value = attr_value(p->port);
            } else if (field == "tool") {
                value = attr_value(p->tool);
            } else if (field == "active") {
                value = (knomi_config.active_printer == idx) ? "checked" : "";
            }
        }
    } else if (var == "screensaver_checked") {
        value = knomi_config.screensaver_enabled ? "checked" : "";
    } else if (var == "theme_color_hex") {
        // theme_color is lv_color_t at LV_COLOR_DEPTH 16 (RGB565) - read the
        // 5/6/5-bit channels directly and scale up to 8 bits each, rather
        // than relying on a to-RGB888 helper whose signature varies across
        // LVGL versions (returns uint32_t here, not a struct)
        lv_color_t c = knomi_config.theme_color;
        uint8_t r8 = (c.ch.red   * 255 + 15) / 31;
        uint8_t g8 = (c.ch.green * 255 + 31) / 63;
        uint8_t b8 = (c.ch.blue  * 255 + 15) / 31;
        char buf[8];
        snprintf(buf, sizeof(buf), "#%02X%02X%02X", r8, g8, b8);
        value = attr_value(buf);
    } else if (var == "info_sta_ip") {
        value = WiFi.localIP().toString();
    } else if (var == "info_ap_ip") {
        value = WiFi.softAPIP().toString();
    } else if (var == "info_local") {
        value = html_escape(knomi_config.hostname) + ".local";
    } else if (var == "info_host") {
        printer_profile_t * active = &knomi_config.printers[knomi_config.active_printer];
        value = html_escape(active->ip) + ":" + html_escape(active->port);
    } else if (var == "info_fw_version") {
        value = FW_VERSION;
    } else if (var == "info_heap") {
        // free vs largest contiguous block - a big gap between these two
        // (free stays roughly stable, largest block shrinks) is the
        // fragmentation signature; free itself trending down over uptime
        // with no recovery would point to an actual leak instead
        char buf[48];
        snprintf(buf, sizeof(buf), "%u KB free / %u KB largest block",
            (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMaxAllocHeap() / 1024));
        value = buf;
    } else if (var == "tz_offset") {
        // show as hours (e.g. "5.5"), not the stored minutes
        float hours = knomi_config.tz_offset_minutes / 60.0f;
        char buf[8];
        if (hours == (int)hours) {
            snprintf(buf, sizeof(buf), "%d", (int)hours);
        } else {
            snprintf(buf, sizeof(buf), "%.2f", hours);
        }
        value = attr_value(buf);
    } else if (var == "tz_posix") {
        value = attr_value(knomi_config.tz_posix);
    } else if (var == "ap_ssid") {
        value = attr_value(knomi_config.ap_ssid);
    } else if (var == "ap_password") {
        value = attr_value(knomi_config.ap_pwd);
    } else if (var == "hostname") {
        value = attr_value(knomi_config.hostname);
    } else if (var == "web_password_status") {
        // never echo the actual password back - only whether one is set
        value = knomi_config.web_password[0]
            ? "Password is set - leave blank to keep it unchanged"
            : "No password set - set one to protect this page";
    } else  if (var == knomi_config.mode) {
        value = "selected";
    }
    return value;    // Could just be something between two normal $ signs in the HTML...
}

/*
 * mDNS
 * OTA
 */
#include "favicon.h"
#include "index_html.h"
typedef struct {
    const char * name;
    char * value;
    uint8_t v_len;
    uint8_t require;
} web_post_info_t;

web_post_info_t web_post_info[] = {
    {
        .name = "ssid",
        .value = knomi_config.sta_ssid,
        .v_len = sizeof(knomi_config.sta_ssid),
        .require = WEB_POST_WIFI_CONFIG_STA,
    },
    {
        .name = "password",
        .value = knomi_config.sta_pwd,
        .v_len = sizeof(knomi_config.sta_pwd),
        .require = WEB_POST_WIFI_CONFIG_STA,
    },
    {
        .name = "mode",
        .value = knomi_config.mode,
        .v_len = sizeof(knomi_config.mode),
        .require = WEB_POST_WIFI_CONFIG_MODE,
    },
    {
        .name = "ap_ssid",
        .value = knomi_config.ap_ssid,
        .v_len = sizeof(knomi_config.ap_ssid),
        .require = WEB_POST_WIFI_CONFIG_AP,
    },
    {
        .name = "ap_password",
        .value = knomi_config.ap_pwd,
        .v_len = sizeof(knomi_config.ap_pwd),
        .require = WEB_POST_WIFI_CONFIG_AP,
    },
    {
        .name = "hostname",
        .value = knomi_config.hostname,
        .v_len = sizeof(knomi_config.hostname),
        .require = WEB_POST_LOCAL_HOSTNAME,
    },
    {
        .name = "refresh",
        .value = NULL,
        .v_len = 0,
        .require = WEB_POST_WIFI_REFRESH,
    },
    {
        .name = "restart",
        .value = NULL,
        .v_len = 0,
        .require = WEB_POST_RESTART,
    },
};

void webserver_setup(void) {

    if(!MDNS.begin(knomi_config.hostname)) {
        Serial.println("Error starting mDNS");
    } else {
        Serial.println("mDNS start ok!");
    }
    AsyncElegantOTA.setAuthCheck(ota_auth_check);
    AsyncElegantOTA.begin(&server);

    server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest *request){
        AsyncWebServerResponse *response = request->beginResponse(200, "image/x-icon", btt_logo_only_ico, sizeof(btt_logo_only_ico));
        request->send(response);
    });

    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!web_auth_ok(request))
            return request->requestAuthentication();
        request->send(200, "text/html", index_html, knomi_html_processor);
    });

    server.on("/", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!web_auth_ok(request))
            return request->requestAuthentication();
        if (!same_origin(request))
            return request->send(403, "text/plain", "Cross-site request refused");

        // widened from uint8_t: all 8 low bits are already taken by the existing
        // WEB_POST_* flags, so a uint8_t here would silently truncate any flag
        // at BIT(8) or above (e.g. WEB_POST_WEB_PASSWORD) before it ever reaches
        // knomi_config_require_change(), meaning the change would never persist.
        uint16_t post_require = WEB_POST_NULL;
        int paramsNr = request->params();
        for (int i = 0; i < paramsNr; i++) {
            const AsyncWebParameter* p = request->getParam(i);
            // names only: values include Wi-Fi and web passwords
            Serial.printf("param: %s\r\n", p->name().c_str());

            // reject values the Wi-Fi stack can't use: an unknown mode
            // turned Wi-Fi off completely, a 1-7 char AP password made
            // softAP() fail so even the fallback AP was gone
            if (p->name() == "mode" && p->value() != "ap" && p->value() != "sta" && p->value() != "apsta") continue;
            if (p->name() == "ap_password" && p->value().length() > 0 && p->value().length() < 8) continue;

            for (uint8_t i = 0; i < ACOUNT(web_post_info); i++) {
                if (strcmp(web_post_info[i].name, p->name().c_str()) == 0) {
                    if (web_post_info[i].value == NULL) {
                        post_require |= web_post_info[i].require;
                        break;
                    }
                    if (strcmp(web_post_info[i].value, p->value().c_str()) != 0) {
                        post_require |= web_post_info[i].require;
                        strlcpy(web_post_info[i].value, p->value().c_str(), web_post_info[i].v_len);
                    }
                    break;
                }
            }
        }
        // handled separately from web_post_info: an empty submission must mean
        // "leave the current password unchanged", not "clear it to empty" -
        // the generic diff-and-overwrite loop above can't express that.
        const AsyncWebParameter * p_web_pwd = request->getParam("web_password", true);
        if (p_web_pwd && p_web_pwd->value().length() > 0) {
            strlcpy(knomi_config.web_password, p_web_pwd->value().c_str(), sizeof(knomi_config.web_password));
            post_require |= WEB_POST_WEB_PASSWORD;
        }

        // checkboxes only appear in the submitted params when checked, so their
        // absence has to be interpreted relative to which form was submitted -
        // ap_ssid is a required field unique to the device-settings form, so its
        // presence tells us this submission is the one that owns the checkbox.
        if (request->getParam("ap_ssid", true)) {
            bool new_screensaver_enabled = (request->getParam("screensaver", true) != nullptr);
            if (new_screensaver_enabled != knomi_config.screensaver_enabled) {
                knomi_config.screensaver_enabled = new_screensaver_enabled;
                post_require |= WEB_POST_SCREENSAVER;
            }

            const AsyncWebParameter * p_tz = request->getParam("tz_offset", true);
            if (p_tz && p_tz->value().length() > 0) {
                float tz_h = p_tz->value().toFloat();
                if (tz_h < -12.0f) tz_h = -12.0f;
                if (tz_h > 14.0f) tz_h = 14.0f;
                int16_t new_tz_minutes = (int16_t)lroundf(tz_h * 60.0f);
                if (new_tz_minutes != knomi_config.tz_offset_minutes) {
                    knomi_config.tz_offset_minutes = new_tz_minutes;
                    post_require |= WEB_POST_TIMEZONE;
                }
            }

            // POSIX TZ rule (with DST); empty = fixed offset above
            const AsyncWebParameter * p_tz_posix = request->getParam("tz_posix", true);
            if (p_tz_posix && p_tz_posix->value().length() < sizeof(knomi_config.tz_posix)
                && strcmp(p_tz_posix->value().c_str(), knomi_config.tz_posix) != 0) {
                strlcpy(knomi_config.tz_posix, p_tz_posix->value().c_str(), sizeof(knomi_config.tz_posix));
                post_require |= WEB_POST_TIMEZONE;
            }

            // <input type="color"> always submits "#rrggbb" - only the data
            // write happens here; the actual lv_obj_* restyle has to run on
            // the LVGL task (lv_loop_theme_color_sync() in lv_theme_color.cpp
            // polls knomi_config.theme_color for this), not this web task.
            const AsyncWebParameter * p_color = request->getParam("theme_color", true);
            if (p_color && p_color->value().length() == 7 && p_color->value().charAt(0) == '#') {
                uint32_t hex = strtoul(p_color->value().c_str() + 1, NULL, 16);
                lv_color_t new_color = lv_color_hex(hex);
                if (new_color.full != knomi_config.theme_color.full) {
                    knomi_config.theme_color = new_color;
                    post_require |= LOCAL_POST_LV_THEME_COLOR;
                }
            }
        }

        // printer profiles + active selection: text inputs always submit (even
        // empty), so presence of "active_printer" tells us this submission is
        // the printer-profiles form.
        const AsyncWebParameter * p_active = request->getParam("active_printer", true);
        if (p_active) {
            for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
                char param_name[16];
                printer_profile_t * p = &knomi_config.printers[i];
                const AsyncWebParameter * pp;

                snprintf(param_name, sizeof(param_name), "printer%d_name", i);
                pp = request->getParam(param_name, true);
                if (pp && strcmp(p->name, pp->value().c_str()) != 0) {
                    strlcpy(p->name, pp->value().c_str(), sizeof(p->name));
                    post_require |= WEB_POST_MOONRAKER;
                }
                snprintf(param_name, sizeof(param_name), "printer%d_ip", i);
                pp = request->getParam(param_name, true);
                if (pp && strcmp(p->ip, pp->value().c_str()) != 0) {
                    strlcpy(p->ip, pp->value().c_str(), sizeof(p->ip));
                    post_require |= WEB_POST_MOONRAKER;
                }
                snprintf(param_name, sizeof(param_name), "printer%d_port", i);
                pp = request->getParam(param_name, true);
                if (pp && strcmp(p->port, pp->value().c_str()) != 0) {
                    strlcpy(p->port, pp->value().c_str(), sizeof(p->port));
                    post_require |= WEB_POST_MOONRAKER;
                }
                snprintf(param_name, sizeof(param_name), "printer%d_tool", i);
                pp = request->getParam(param_name, true);
                if (pp && strcmp(p->tool, pp->value().c_str()) != 0) {
                    strlcpy(p->tool, pp->value().c_str(), sizeof(p->tool));
                    post_require |= WEB_POST_MOONRAKER;
                }
            }
            uint8_t new_active = (uint8_t)p_active->value().toInt();
            if (new_active < MAX_PRINTERS && new_active != knomi_config.active_printer) {
                knomi_config.active_printer = new_active;
                post_require |= WEB_POST_MOONRAKER;
                moonraker.request_reset();
            }
        }

        if ((post_require & WEB_POST_WIFI_CONFIG_STA)) {
            if (strcmp(knomi_config.mode, "ap") == 0) {
                strlcpy(knomi_config.mode, "sta", sizeof(knomi_config.mode));
                post_require |= WEB_POST_WIFI_CONFIG_MODE;
            }
            knomi_config.sta_auth = wifi_get_ahth_mode_from_scanned_list();
        }

        knomi_config_require_change(post_require);

        if (post_require & WEB_POST_WIFI_CONFIG_STA) {
            String sta_ssid = html_escape(knomi_config.sta_ssid);
            // password intentionally not echoed back in the response
            send_message(request, "SSID: " + sta_ssid +
                    "<br>KNOMI is now connecting to this network. If that fails within 15 s, its own access point comes back so you can try again.", 0);
        } else if (post_require & WEB_POST_LOCAL_HOSTNAME){
            send_message(request, "Saved. The new hostname takes effect after a restart.", 0);
        } else if (post_require & WEB_POST_RESTART){
            send_message(request, "KNOMI is restarting. This page reloads in 15 s.", 15);
        } else if (post_require & WEB_POST_WIFI_REFRESH) {
            // the scan runs on the wifi task; answer now and let the page
            // reload once it is done (holding the request pointer until
            // then crashed if the browser had gone away)
            send_message(request, "Scanning for networks...", 5);
        } else if (post_require & (WEB_POST_MOONRAKER | WEB_POST_SCREENSAVER | WEB_POST_WEB_PASSWORD | WEB_POST_TIMEZONE | LOCAL_POST_LV_THEME_COLOR)) {
            // unlike WiFi/hostname changes, these are read straight out of
            // knomi_config on every poll/request - no restart needed, so say
            // so explicitly instead of leaving it unclear whether Submit did
            // anything (this used to just silently redisplay the page).
            send_message(request, "Saved. This takes effect immediately, no restart needed.", 2);
        } else {
            request->send(200, "text/html", index_html, knomi_html_processor);
        }
    });

    // Live state for the status card on the page (read-only, polled every
    // few seconds). Copies moonraker.data under data_lock like the LVGL task.
    server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!web_auth_ok(request))
            return request->requestAuthentication();
        moonraker_data_t d;
        if (xSemaphoreTake(moonraker.data_lock, pdMS_TO_TICKS(100)) != pdTRUE)
            return request->send(503, "text/plain", "busy");
        d = moonraker.data;
        xSemaphoreGive(moonraker.data_lock);

        JsonDocument doc;
        doc["printer"] = knomi_config.printers[knomi_config.active_printer].name;
        doc["connected"] = !moonraker.unconnected;
        doc["ready"] = !moonraker.unready;
        doc["printing"] = d.printing;
        doc["paused"] = d.pause;
        doc["nozzle"] = d.nozzle_actual;
        doc["nozzle_target"] = d.nozzle_target;
        doc["bed"] = d.bed_actual;
        doc["bed_target"] = d.bed_target;
        doc["progress"] = d.progress;
        doc["file"] = d.file_path;
        doc["layer"] = d.current_layer;
        doc["layers"] = d.total_layer;
        doc["duration"] = d.print_duration;
        uint32_t left_s, finish_s;
        if (d.printing && moonraker_eta(d, &left_s, &finish_s)) {
            doc["left"] = left_s;
            doc["finish_in"] = finish_s;
        }
        doc["rssi"] = WiFi.isConnected() ? WiFi.RSSI() : 0;
        doc["uptime"] = (uint32_t)(millis() / 1000);
        doc["heap_kb"] = ESP.getFreeHeap() / 1024;
        // "pending" right after an OTA until main.cpp's probation confirms it
        esp_ota_img_states_t ota_state;
        if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &ota_state) == ESP_OK)
            doc["app_state"] = ota_state == ESP_OTA_IMG_PENDING_VERIFY ? "pending" : "valid";
        doc["app_partition"] = esp_ota_get_running_partition()->label;
        // screen task health: ms since its last loop, the step it is in, and
        // the step of a freeze that made the guard restart the device
        doc["lvgl_age_ms"] = lvgl_heartbeat_ms ? millis() - lvgl_heartbeat_ms : 0;
        doc["lvgl_stage"] = (const char *)lvgl_stage;
        doc["last_freeze"] = lvgl_last_freeze();
        doc["reset_reason"] = (int)esp_reset_reason();
        doc["usj_conf0"] = usj_conf0_at_boot;
        // perf since the previous /api/status call: share of wall time in
        // lv_timer_handler (render + flush) and in the flush alone, flushed
        // frames (in full-screen equivalents) per second
        static int64_t prev_t = 0;
        static uint64_t prev_h = 0, prev_f = 0, prev_px = 0;
        int64_t now = esp_timer_get_time();
        uint64_t h = lvgl_handler_us, f = lvgl_flush_us, px = lvgl_flush_px;
        if (prev_t && now > prev_t) {
            double dt = (double)(now - prev_t);
            doc["lvgl_busy_pct"] = (int)(100.0 * (h - prev_h) / dt);
            doc["flush_busy_pct"] = (int)(100.0 * (f - prev_f) / dt);
            doc["fps"] = (int)((px - prev_px) / (240.0 * 240.0) / (dt / 1e6) * 10) / 10.0;
        }
        prev_t = now; prev_h = h; prev_f = f; prev_px = px;
        doc["heap_min_kb"] = ESP.getMinFreeHeap() / 1024;
        doc["heap_int_largest_kb"] = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
        JsonObject stack = doc["stack_free"].to<JsonObject>();
        for (const char * n : {"lvgl ui", "wifi", "moonraker", "moonraker post", "lis2dw12", "async_tcp"}) {
            TaskHandle_t t = xTaskGetHandle(n);
            if (t) stack[n] = uxTaskGetStackHighWaterMark(t);
        }
        String json;
        serializeJson(doc, json);
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Cache-Control", "no-store");
        request->send(response);
    });

    // Current screen as a 24-bit top-down BMP (GC9A01 is 240x240), for docs and bug reports.
    // Blocks this async_tcp callback until the lvgl task has rendered (< 1 frame
    // loop normally, 2 s cap).
    // shortcut: one shared pixel buffer, a second request during a download
    // overwrites it mid-transfer; add a busy flag if anyone polls this.
    server.on("/api/screenshot", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!web_auth_ok(request))
            return request->requestAuthentication();
        const uint16_t * px = lvgl_screenshot(2000);
        if (!px)
            return request->send(503, "text/plain", "screenshot failed");
        AsyncWebServerResponse *response = request->beginResponse("image/bmp", LEN,
            [px](uint8_t *buf, size_t maxLen, size_t index) -> size_t {
                const int32_t neg_h = -(int32_t)H; // negative height = rows top-down
                const uint32_t hdr32[] = {LEN, 0, HDR, 40, W, (uint32_t)neg_h, 0x00180001 /*planes 1, 24 bpp*/,
                                          0, W * H * 3, 2835, 2835, 0, 0};
                size_t n = 0;
                for (size_t i = index; i < LEN && n < maxLen; i++, n++) {
                    if (i < 2) buf[n] = "BM"[i];
                    else if (i < HDR) buf[n] = ((const uint8_t *)hdr32)[i - 2]; // little-endian
                    else {
                        uint16_t c = px[(i - HDR) / 3];
                        switch ((i - HDR) % 3) { // BMP stores B, G, R
                            case 0: buf[n] = (c & 0x1F) << 3 | (c & 0x1F) >> 2; break;
                            case 1: buf[n] = (c >> 5 & 0x3F) << 2 | (c >> 5 & 0x3F) >> 4; break;
                            default: buf[n] = (c >> 11) << 3 | (c >> 11) >> 2; break;
                        }
                    }
                }
                return n;
            });
        response->addHeader("Cache-Control", "no-store");
        request->send(response);
    });

    // Full config backup/restore as JSON - includes WiFi/printer passwords in
    // plaintext, since a restore needs to reproduce a fully working device.
    // That's an accepted tradeoff here because it's a file the user explicitly
    // chooses to download to their own machine, not something sent or logged
    // without asking - unlike the earlier plaintext-password issues this
    // isn't an inadvertent leak. Still: treat the exported file like a
    // password manager export, don't share it.
    server.on("/config/export", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!web_auth_ok(request))
            return request->requestAuthentication();

        JsonDocument doc;
        // every field is read with a default on import, so old backups load
        // on newer firmware; bump this only if a field changes meaning
        doc["schema_version"] = 1;
        doc["sta_ssid"] = knomi_config.sta_ssid;
        doc["sta_pwd"] = knomi_config.sta_pwd;
        doc["sta_auth"] = (int)knomi_config.sta_auth;
        doc["ap_ssid"] = knomi_config.ap_ssid;
        doc["ap_pwd"] = knomi_config.ap_pwd;
        doc["hostname"] = knomi_config.hostname;
        JsonArray printers = doc["printers"].to<JsonArray>();
        for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
            JsonObject p = printers.add<JsonObject>();
            p["name"] = knomi_config.printers[i].name;
            p["ip"] = knomi_config.printers[i].ip;
            p["port"] = knomi_config.printers[i].port;
            p["tool"] = knomi_config.printers[i].tool;
        }
        doc["active_printer"] = knomi_config.active_printer;
        doc["mode"] = knomi_config.mode;
        doc["theme_color"] = knomi_config.theme_color.full;
        doc["web_password"] = knomi_config.web_password;
        doc["screensaver_enabled"] = knomi_config.screensaver_enabled;
        doc["tz_offset_minutes"] = knomi_config.tz_offset_minutes;
        doc["tz_posix"] = knomi_config.tz_posix;
        if (doc.overflowed())
            return request->send(500, "text/plain", "Config too large to export");

        String json;
        serializeJson(doc, json);
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Content-Disposition", "attachment; filename=knomi-config.json");
        request->send(response);
    });

    // Restore: the page sends the JSON file as the raw request body
    // (Content-Type: application/json). The body is buffered per request in
    // request->_tempObject (freed by the request), auth is checked before
    // buffering, and the response says whether the import worked.
    server.on("/config/import", HTTP_POST,
        [](AsyncWebServerRequest *request){
            if (!web_auth_ok(request))
                return request->requestAuthentication();
            if (!same_origin(request))
                return request->send(403, "text/plain", "Cross-site request refused");
            char * body = (char *)request->_tempObject;
            if (body == NULL)
                return request->send(400, "text/plain", "No config received (send the JSON file as the request body, max 4 KB)");

            JsonDocument doc;
            DeserializationError err = deserializeJson(doc, body);
            if (err) {
                Serial.printf("config import: parse error: %s\r\n", err.c_str());
                return request->send(400, "text/plain", String("Invalid config file: ") + err.c_str());
            }
            const char * mode = doc["mode"] | "sta";
            if (strcmp(mode, "ap") && strcmp(mode, "sta") && strcmp(mode, "apsta"))
                return request->send(400, "text/plain", "Invalid config file: bad mode");
            const char * ap_pwd = doc["ap_pwd"] | "";
            if (strlen(ap_pwd) > 0 && strlen(ap_pwd) < 8)
                return request->send(400, "text/plain", "Invalid config file: AP password must be empty or 8+ characters");

            strlcpy(knomi_config.sta_ssid, doc["sta_ssid"] | "", sizeof(knomi_config.sta_ssid));
            strlcpy(knomi_config.sta_pwd, doc["sta_pwd"] | "", sizeof(knomi_config.sta_pwd));
            knomi_config.sta_auth = (wifi_auth_mode_t)(int)(doc["sta_auth"] | (int)WIFI_AUTH_WPA2_PSK);
            if (knomi_config.sta_auth >= WIFI_AUTH_MAX) knomi_config.sta_auth = WIFI_AUTH_WPA2_PSK;
            strlcpy(knomi_config.ap_ssid, doc["ap_ssid"] | AP_SSID, sizeof(knomi_config.ap_ssid));
            strlcpy(knomi_config.ap_pwd, ap_pwd, sizeof(knomi_config.ap_pwd));
            strlcpy(knomi_config.hostname, doc["hostname"] | HOSTNAME, sizeof(knomi_config.hostname));
            JsonArray printers = doc["printers"].as<JsonArray>();
            for (uint8_t i = 0; i < MAX_PRINTERS && i < printers.size(); i++) {
                strlcpy(knomi_config.printers[i].name, printers[i]["name"] | "", sizeof(knomi_config.printers[i].name));
                strlcpy(knomi_config.printers[i].ip, printers[i]["ip"] | "", sizeof(knomi_config.printers[i].ip));
                strlcpy(knomi_config.printers[i].port, printers[i]["port"] | "7125", sizeof(knomi_config.printers[i].port));
                strlcpy(knomi_config.printers[i].tool, printers[i]["tool"] | "tool0", sizeof(knomi_config.printers[i].tool));
            }
            knomi_config.active_printer = doc["active_printer"] | 0;
            if (knomi_config.active_printer >= MAX_PRINTERS) knomi_config.active_printer = 0;
            strlcpy(knomi_config.mode, mode, sizeof(knomi_config.mode));
            knomi_config.theme_color.full = doc["theme_color"] | lv_color_hex(LV_DEFAULT_COLOR).full;
            strlcpy(knomi_config.web_password, doc["web_password"] | "", sizeof(knomi_config.web_password));
            knomi_config.screensaver_enabled = doc["screensaver_enabled"] | true;
            int tz = doc["tz_offset_minutes"] | 0;
            knomi_config.tz_offset_minutes = (int16_t)constrain(tz, -720, 840);
            strlcpy(knomi_config.tz_posix, doc["tz_posix"] | "", sizeof(knomi_config.tz_posix));

            request->send(200, "text/html",
                    "Config restored. KNOMI is restarting. <br><a href=\"/\">Return to Home Page</a>");
            // SCREENSAVER: any EEPROM bit whose handler only saves - the Wi-Fi
            // bits would reconfigure the radio (and drop this response)
            // before the restart
            knomi_config_require_change(WEB_POST_SCREENSAVER | WEB_POST_RESTART);
        },
        NULL,
        [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
            if (index == 0) {
                // no buffering for unauthenticated or oversized requests
                if (!web_auth_ok(request) || total > 4096) return;
                request->_tempObject = calloc(total + 1, 1);
            }
            char * body = (char *)request->_tempObject;
            if (body == NULL || index + len > total) return;
            memcpy(body + index, data, len);
        }
    );

    server.addHandler(new CaptiveRequestHandler()).setFilter(ON_AP_FILTER);
    server.begin();
}
