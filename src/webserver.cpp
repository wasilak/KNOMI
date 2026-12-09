#include <ESPAsyncWebServer.h>
#include <AsyncElegantOTA.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

#include "knomi.h"
#include "moonraker.h"

static AsyncWebServer server(SERVER_PORT);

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

  bool canHandle(AsyncWebServerRequest *request){
    //request->addInterestingHeader("ANY");
    return true;
  }

  void handleRequest(AsyncWebServerRequest *request) {
    request->send_P(200, "text/html", captive_html);
  }
};

// This function will populate variables on the main html index page.
// Variables include WiFi SSIDs/RSSIs and the current mode.
String knomi_html_processor(const String& var){
    String value = "";
    if (var == "wifi_list") {
        for (uint8_t i = 0; i < wifi_scan.count; i++) {
            value += R"rawliteral(<tr class="showpop" data-modal="modalOne"> <td class="ssid" >)rawliteral";
            value += wifi_scan.ssid[i];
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
                String name = p->name;
                value = (name.isEmpty() ? "" : "value=") + name;
            } else if (field == "ip") {
                String ip = p->ip;
                value = (ip.isEmpty() ? "" : "value=") + ip;
            } else if (field == "port") {
                String port = p->port;
                value = (port.isEmpty() ? "" : "value=") + port;
            } else if (field == "tool") {
                String tool = p->tool;
                value = (tool.isEmpty() ? "" : "value=") + tool;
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
        value = String("value=") + buf;
    } else if (var == "info_sta_ip") {
        value = WiFi.localIP().toString();
    } else if (var == "info_ap_ip") {
        value = WiFi.softAPIP().toString();
    } else if (var == "info_local") {
        value = String(knomi_config.hostname) + ".local";
    } else if (var == "info_host") {
        printer_profile_t * active = &knomi_config.printers[knomi_config.active_printer];
        value = String(active->ip) + ":" + String(active->port);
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
        value = String("value=") + buf;
    } else if (var == "ap_ssid") {
        String ap_ssid = knomi_config.ap_ssid;
        value = (ap_ssid.isEmpty() ? "" : "value=") + ap_ssid;
    } else if (var == "ap_password") {
        String ap_pwd = knomi_config.ap_pwd;
        value = (ap_pwd.isEmpty() ? "" : "value=") + ap_pwd;
    } else if (var == "hostname") {
        String hostname = knomi_config.hostname;
        value = hostname.isEmpty() ? "" : "value=" + hostname;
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

static AsyncWebServerRequest * wifi_refresh_request = NULL;
void webserver_wifi_refresh_callback(void) {
    if (wifi_refresh_request == NULL) return;
    wifi_refresh_request->send_P(200, "text/html", index_html, knomi_html_processor);
    wifi_refresh_request = NULL;
}

void webserver_setup(void) {

    if(!MDNS.begin(knomi_config.hostname)) {
        Serial.println("Error starting mDNS");
    } else {
        Serial.println("mDNS start ok!");
    }
    AsyncElegantOTA.begin(&server);

    server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest *request){
        AsyncWebServerResponse *response = request->beginResponse_P(200, "image/x-icon", btt_logo_only_ico, sizeof(btt_logo_only_ico));
        request->send(response);
    });

    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
        if (knomi_config.web_password[0] && !request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password))
            return request->requestAuthentication();
        request->send_P(200, "text/html", index_html, knomi_html_processor);
    });

    server.on("/", HTTP_POST, [](AsyncWebServerRequest *request){
        if (knomi_config.web_password[0] && !request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password))
            return request->requestAuthentication();

        // widened from uint8_t: all 8 low bits are already taken by the existing
        // WEB_POST_* flags, so a uint8_t here would silently truncate any flag
        // at BIT(8) or above (e.g. WEB_POST_WEB_PASSWORD) before it ever reaches
        // knomi_config_require_change(), meaning the change would never persist.
        uint16_t post_require = WEB_POST_NULL;
        int paramsNr = request->params();
        for (int i = 0; i < paramsNr; i++) {
            AsyncWebParameter* p = request->getParam(i);
            Serial.printf("name: %s\r\n", p->name().c_str());
            Serial.printf("value: %s\r\n", p->value().c_str());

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
        AsyncWebParameter * p_web_pwd = request->getParam("web_password", true);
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

            AsyncWebParameter * p_tz = request->getParam("tz_offset", true);
            if (p_tz && p_tz->value().length() > 0) {
                int16_t new_tz_minutes = (int16_t)(p_tz->value().toFloat() * 60.0f);
                if (new_tz_minutes != knomi_config.tz_offset_minutes) {
                    knomi_config.tz_offset_minutes = new_tz_minutes;
                    post_require |= WEB_POST_TIMEZONE;
                }
            }

            // <input type="color"> always submits "#rrggbb" - only the data
            // write happens here; the actual lv_obj_* restyle has to run on
            // the LVGL task (lv_loop_theme_color_sync() in lv_theme_color.cpp
            // polls knomi_config.theme_color for this), not this web task.
            AsyncWebParameter * p_color = request->getParam("theme_color", true);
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
        AsyncWebParameter * p_active = request->getParam("active_printer", true);
        if (p_active) {
            for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
                char param_name[16];
                printer_profile_t * p = &knomi_config.printers[i];
                AsyncWebParameter * pp;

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
                // Only clear the stale temps/progress here - NOT unconnected/
                // unready. Those two also drive lv_loop_popup_screen()'s
                // full-screen "Printer is Unoperational" error, so forcing
                // them true turned an ordinary printer switch into a scary
                // false alarm for the ~1-2s until the next poll lands. The
                // next http_get_loop() cycle already targets the new active
                // printer on its own (send_request() reads it fresh every
                // call) - nothing here needs to force that.
                memset(&moonraker.data, 0, sizeof(moonraker.data));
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
            String sta_ssid = knomi_config.sta_ssid;
            // password intentionally not echoed back in the response
            request->send(200, "text/html", "SSID: " + sta_ssid + \
                    "<br>The BTT KNOMI will now attempt to connect to the specified network.<br>If it fails after 15s then this access point will be re-launched and you can connect to it to try again. <br><a href=\"/\">Return to Home Page</a>");
        } else if (post_require & WEB_POST_LOCAL_HOSTNAME){
            request->send(200, "text/html", "The hostname needs to be restarted before it takes effect.<br>Please return to the home page and manually restart. <br><a href=\"/\">Return to Home Page</a>");
        } else if (post_require & WEB_POST_RESTART){
            request->send(200, "text/html", "KNOMI is restarting, please wait for the restart to complete and re-establish the connection. <br><a href=\"/\">Return to Home Page</a>");
        } else if (post_require & WEB_POST_WIFI_REFRESH) {
            wifi_refresh_request = request;
            wifi_scan_refresh_set_callback(webserver_wifi_refresh_callback);
        } else if (post_require & (WEB_POST_MOONRAKER | WEB_POST_SCREENSAVER | WEB_POST_WEB_PASSWORD | WEB_POST_TIMEZONE | LOCAL_POST_LV_THEME_COLOR)) {
            // unlike WiFi/hostname changes, these are read straight out of
            // knomi_config on every poll/request - no restart needed, so say
            // so explicitly instead of leaving it unclear whether Submit did
            // anything (this used to just silently redisplay the page).
            request->send(200, "text/html",
                    "<html><head><meta http-equiv=\"refresh\" content=\"1.5;url=/\" /></head><body>"
                    "Saved - this takes effect immediately, no restart needed."
                    "<br><a href=\"/\">Return to Home Page</a></body></html>");
        } else {
            request->send_P(200, "text/html", index_html, knomi_html_processor);
        }
    });

    // Full config backup/restore as JSON - includes WiFi/printer passwords in
    // plaintext, since a restore needs to reproduce a fully working device.
    // That's an accepted tradeoff here because it's a file the user explicitly
    // chooses to download to their own machine, not something sent or logged
    // without asking - unlike the earlier plaintext-password issues this
    // isn't an inadvertent leak. Still: treat the exported file like a
    // password manager export, don't share it.
    server.on("/config/export", HTTP_GET, [](AsyncWebServerRequest *request){
        if (knomi_config.web_password[0] && !request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password))
            return request->requestAuthentication();

        DynamicJsonDocument doc(1024);
        // not load-bearing today (every field is read with a default on
        // import, so an old backup against newer firmware already degrades
        // gracefully) - here so a future breaking change to a field's
        // *meaning* (not just presence) has somewhere to branch on
        doc["schema_version"] = 1;
        doc["sta_ssid"] = knomi_config.sta_ssid;
        doc["sta_pwd"] = knomi_config.sta_pwd;
        doc["sta_auth"] = (int)knomi_config.sta_auth;
        doc["ap_ssid"] = knomi_config.ap_ssid;
        doc["ap_pwd"] = knomi_config.ap_pwd;
        doc["hostname"] = knomi_config.hostname;
        JsonArray printers = doc.createNestedArray("printers");
        for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
            JsonObject p = printers.createNestedObject();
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

        String json;
        serializeJson(doc, json);
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Content-Disposition", "attachment; filename=knomi-config.json");
        request->send(response);
    });

    server.on("/config/import", HTTP_POST,
        [](AsyncWebServerRequest *request){
            if (knomi_config.web_password[0] && !request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password))
                return request->requestAuthentication();
            request->send(200, "text/html",
                    "KNOMI is restarting to apply the restored config. <br><a href=\"/\">Return to Home Page</a>");
        },
        NULL,
        [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
            // whole file arrives in one shot in practice (config JSON is well
            // under a TCP segment), but buffer across calls to be safe
            static String body;
            if (index == 0) body = "";
            body += String((const char *)data, len);
            if (index + len != total) return; // more chunks still coming

            if (knomi_config.web_password[0] && !request->authenticate(WEB_AUTH_USERNAME, knomi_config.web_password))
                return; // response already rejected by the request handler above

            DynamicJsonDocument doc(1024);
            DeserializationError err = deserializeJson(doc, body);
            if (err) {
                Serial.printf("config import: parse error: %s\r\n", err.c_str());
                return;
            }
            strlcpy(knomi_config.sta_ssid, doc["sta_ssid"] | "", sizeof(knomi_config.sta_ssid));
            strlcpy(knomi_config.sta_pwd, doc["sta_pwd"] | "", sizeof(knomi_config.sta_pwd));
            knomi_config.sta_auth = (wifi_auth_mode_t)(int)(doc["sta_auth"] | (int)WIFI_AUTH_WPA2_PSK);
            strlcpy(knomi_config.ap_ssid, doc["ap_ssid"] | AP_SSID, sizeof(knomi_config.ap_ssid));
            strlcpy(knomi_config.ap_pwd, doc["ap_pwd"] | "", sizeof(knomi_config.ap_pwd));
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
            strlcpy(knomi_config.mode, doc["mode"] | "sta", sizeof(knomi_config.mode));
            knomi_config.theme_color.full = doc["theme_color"] | lv_color_hex(LV_DEFAULT_COLOR).full;
            strlcpy(knomi_config.web_password, doc["web_password"] | "", sizeof(knomi_config.web_password));
            knomi_config.screensaver_enabled = doc["screensaver_enabled"] | true;
            knomi_config.tz_offset_minutes = doc["tz_offset_minutes"] | 0;

            knomi_config_require_change(EEPROM_PARA_CHANGED | WEB_POST_RESTART);
        }
    );

    server.addHandler(new CaptiveRequestHandler()).setFilter(ON_AP_FILTER);
    server.begin();
}
