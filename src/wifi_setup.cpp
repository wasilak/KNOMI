#include <WiFi.h>
#include <atomic>
#include "DNSServer.h"
#include "knomi.h"

#define DEFAULT_KLIPPER_PORT "7125" // Moonraker's default port, not 80 (that's Mainsail/Fluidd's web UI)
#define DEFAULT_KLIPPER_TOOL "tool0"

#define DNS_PORT 53
DNSServer dnsServer;

// access point info
static IPAddress ap_local_ip = AP_LOCAL_IP; // access point IP
static IPAddress ap_gateway = AP_GATEWAY;   // gateway IP
static IPAddress ap_subnet = AP_SUBNET;     // subnet mask

knomi_wifi_scan_t wifi_scan;
knomi_config_t knomi_config;

void webserver_setup(void);

// set from the web server (async_tcp) and LVGL tasks, consumed by the wifi
// task: plain |= / &= on two cores lost flags
static std::atomic<uint32_t> knomi_config_require(WEB_POST_NULL);

// ap info + sta info + wifi mode + wifi mode
void knomi_config_require_change(uint16_t require) {
    knomi_config_require |= require;
}

static std::atomic<uint32_t> scan_generation(0);
uint32_t wifi_scan_generation(void) {
    return scan_generation;
}

// STA failed and the AP was started as a fallback. knomi_config.mode is
// left alone (it used to be overwritten with "ap", which the next settings
// save then wrote to EEPROM, so the device booted as an AP for good).
static bool sta_fallback = false;
static uint32_t sta_retry_ms = 0;
#define STA_RETRY_MS 30000

// Never print WiFi credentials to Serial - only whether they're set, to avoid
// leaking the home network password to anyone with USB/serial access.
static const char * pwd_mask(const char * pwd) {
    return (pwd && pwd[0]) ? "****" : "(empty)";
}

wifi_mode_t wifi_get_mode_from_string(String mode) {
    if (mode == "ap") return WIFI_MODE_AP;
    if (mode == "sta") return WIFI_MODE_STA;
    if (mode == "apsta") return WIFI_MODE_APSTA;
    return WIFI_MODE_NULL;
}

void wifi_refresh_connected(void) {
    for (uint8_t i = 0; i < wifi_scan.count; i++) {
        if (WiFi.status() == WL_CONNECTED && (strcmp(wifi_scan.ssid[i], WiFi.SSID().c_str()) == 0)) {
            wifi_scan.connected[i] = 1;
        } else {
            wifi_scan.connected[i] = 0;
        }
    }
}

wifi_auth_mode_t wifi_get_ahth_mode_from_scanned_list(void) {
    wifi_auth_mode_t mode = WIFI_AUTH_WPA2_PSK; // default valuel;
    for (uint8_t i = 0; i < wifi_scan.count; i++) {
        if (strcmp(knomi_config.sta_ssid, wifi_scan.ssid[i]) == 0) {
            mode = wifi_scan.authmode[i];
            break;
        }
    }
    return mode;
}

void wifi_apply_time(void) {
    if (knomi_config.tz_posix[0]) {
        configTzTime(knomi_config.tz_posix, "pool.ntp.org", "time.nist.gov");
    } else {
        configTime(knomi_config.tz_offset_minutes * 60, 0, "pool.ntp.org", "time.nist.gov");
    }
}

#include <EEPROM.h>

// Bump this whenever knomi_config_t's layout changes (fields added/resized/
// reordered) and add a migration below: EEPROM.get<knomi_config_t>() copies
// sizeof(T) raw bytes, so new trailing fields would otherwise read garbage.
// 0x20261009: layout up to tz_offset_minutes (KNOMI_CONFIG_V1_SIZE)
// 0x20261209: + tz_posix
#define EEPROM_SIGN_V1 0x20261009
#define EEPROM_SIGN 0x20261209
#define EEPROM_SIGN_SIZE 4

static void knomi_config_print(void) {
    Serial.print("sta_ssid: ");
    Serial.println(knomi_config.sta_ssid);
    Serial.print("sta_pwd: ");
    Serial.println(pwd_mask(knomi_config.sta_pwd));
    Serial.print("sta_auth: ");
    Serial.println(knomi_config.sta_auth);
    Serial.print("ap_ssid: ");
    Serial.println(knomi_config.ap_ssid);
    Serial.print("ap_pwd: ");
    Serial.println(pwd_mask(knomi_config.ap_pwd));
    Serial.print("hostname: ");
    Serial.println(knomi_config.hostname);
    for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
        Serial.printf("printer[%d]: name=%s ip=%s port=%s tool=%s\r\n", i,
            knomi_config.printers[i].name, knomi_config.printers[i].ip,
            knomi_config.printers[i].port, knomi_config.printers[i].tool);
    }
    Serial.print("active_printer: ");
    Serial.println(knomi_config.active_printer);
    Serial.print("mode: ");
    Serial.println(knomi_config.mode);
    Serial.print("web_password: ");
    Serial.println(pwd_mask(knomi_config.web_password));
    Serial.print("screensaver_enabled: ");
    Serial.println(knomi_config.screensaver_enabled);
    Serial.printf("tz: %d min, posix \"%s\"\r\n", knomi_config.tz_offset_minutes, knomi_config.tz_posix);
}

// whatever EEPROM held, make every field safe to use
static void knomi_config_sanitize(void) {
    knomi_config.sta_ssid[sizeof(knomi_config.sta_ssid) - 1] = 0;
    knomi_config.sta_pwd[sizeof(knomi_config.sta_pwd) - 1] = 0;
    knomi_config.ap_ssid[sizeof(knomi_config.ap_ssid) - 1] = 0;
    knomi_config.ap_pwd[sizeof(knomi_config.ap_pwd) - 1] = 0;
    knomi_config.hostname[sizeof(knomi_config.hostname) - 1] = 0;
    for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
        printer_profile_t * p = &knomi_config.printers[i];
        p->name[sizeof(p->name) - 1] = 0;
        p->ip[sizeof(p->ip) - 1] = 0;
        p->port[sizeof(p->port) - 1] = 0;
        p->tool[sizeof(p->tool) - 1] = 0;
    }
    knomi_config.mode[sizeof(knomi_config.mode) - 1] = 0;
    knomi_config.web_password[sizeof(knomi_config.web_password) - 1] = 0;
    knomi_config.tz_posix[sizeof(knomi_config.tz_posix) - 1] = 0;
    if (knomi_config.active_printer >= MAX_PRINTERS) knomi_config.active_printer = 0;
    if (wifi_get_mode_from_string(knomi_config.mode) == WIFI_MODE_NULL)
        strlcpy(knomi_config.mode, knomi_config.sta_ssid[0] ? "sta" : "ap", sizeof(knomi_config.mode));
    if (knomi_config.ap_ssid[0] == 0) strlcpy(knomi_config.ap_ssid, AP_SSID, sizeof(knomi_config.ap_ssid));
    // softAP() rejects 1-7 character passwords, which left no AP at all
    if (strlen(knomi_config.ap_pwd) > 0 && strlen(knomi_config.ap_pwd) < 8) knomi_config.ap_pwd[0] = 0;
}

static void eeprom_write_config(void) {
    EEPROM.put<uint32_t>(0x00, EEPROM_SIGN);
    EEPROM.put<knomi_config_t>(0x00 + EEPROM_SIGN_SIZE, knomi_config);
    EEPROM.commit();
}

// Init the EEPROM and restore all NV vars.
void eeprom_init(void) {
    if (!EEPROM.begin(1024)) {
        Serial.println("failed to initialise EEPROM");
        return ;
    }
    // Get sign flag
    uint32_t eeprom_sign;
    EEPROM.get<uint32_t>(0x00, eeprom_sign);
    if (eeprom_sign == EEPROM_SIGN) {
        EEPROM.get<knomi_config_t>(0x00 + EEPROM_SIGN_SIZE, knomi_config);
        knomi_config_sanitize();
        Serial.println("knomi_config from EEPROM");
        knomi_config_print();
    } else if (eeprom_sign == EEPROM_SIGN_V1) {
        // older layout: same fields minus the trailing ones - keep them
        memset(&knomi_config, 0, sizeof(knomi_config));
        EEPROM.readBytes(0x00 + EEPROM_SIGN_SIZE, &knomi_config, KNOMI_CONFIG_V1_SIZE);
        knomi_config.tz_posix[0] = 0;
        knomi_config_sanitize();
        eeprom_write_config();
        Serial.println("knomi_config migrated from EEPROM layout 0x20261009");
        knomi_config_print();
    } else {
        // init struct
        memset(&knomi_config, 0, sizeof(knomi_config));
        knomi_config.sta_auth = WIFI_AUTH_WPA2_PSK;
        strlcpy(knomi_config.ap_ssid, AP_SSID, sizeof(knomi_config.ap_ssid));
        strlcpy(knomi_config.ap_pwd, AP_PWD, sizeof(knomi_config.ap_pwd));
        strlcpy(knomi_config.hostname, HOSTNAME, sizeof(knomi_config.hostname));
        for (uint8_t i = 0; i < MAX_PRINTERS; i++) {
            strlcpy(knomi_config.printers[i].port, DEFAULT_KLIPPER_PORT, sizeof(knomi_config.printers[i].port));
            strlcpy(knomi_config.printers[i].tool, DEFAULT_KLIPPER_TOOL, sizeof(knomi_config.printers[i].tool));
        }
        knomi_config.active_printer = 0;
        strlcpy(knomi_config.mode, "ap", sizeof(knomi_config.mode));
        knomi_config.theme_color = lv_color_hex(LV_DEFAULT_COLOR);
        knomi_config.screensaver_enabled = true; // keep today's behaviour unless the user opts out
        knomi_config.tz_offset_minutes = 0; // UTC until the user sets their own

        eeprom_write_config();
        Serial.println("knomi_config from default & INIT EEPROM");
    }
}

void knomi_factory_reset(void) {
    EEPROM.put<uint32_t>(0x00, EEPROM_SIGN + 1); // Any value other than a known sign
    EEPROM.commit();
    Serial.println("EEPROM reset factory");
    ESP.restart();
}


static volatile wifi_status_t wifi_status = WIFI_STATUS_INIT;

wifi_status_t wifi_get_connect_status(void) {
    return wifi_status;
}

void wifi_scan_refresh(void) {
    int16_t n = WiFi.scanComplete();
    if (n >= 0) {
        Serial.println("Scan ok!");
        wifi_scan.count = min(n, (int16_t)SCAN_SSIDS_NUM);
        for (int i = 0; i < wifi_scan.count; i++) {
            strlcpy(wifi_scan.ssid[i], WiFi.SSID(i).c_str(), sizeof(wifi_scan.ssid[i]));
            wifi_scan.rssi[i] = WiFi.RSSI(i);
            wifi_scan.authmode[i] = WiFi.encryptionType(i);
            if (WiFi.status() == WL_CONNECTED && (strcmp(wifi_scan.ssid[i], WiFi.SSID().c_str()) == 0)) {
                wifi_scan.connected[i] = 1;
            } else {
                wifi_scan.connected[i] = 0;
            }
        }
        WiFi.scanDelete();
        scan_generation++;
    } else if (n == WIFI_SCAN_RUNNING) {
        Serial.println("Scaning...");
    }
}


void eeprom_write_knomi_config(void) {
    Serial.println("knomi_config Save to EEPROM");
    knomi_config_print();
    eeprom_write_config();
}

static void wifi_start_ap(void) {
    Serial.print("ap ssid: ");
    Serial.println(knomi_config.ap_ssid);
    Serial.print("ap pwd: ");
    Serial.println(pwd_mask(knomi_config.ap_pwd));
    WiFi.softAPConfig(ap_local_ip, ap_gateway, ap_subnet);
    if (WiFi.softAP(knomi_config.ap_ssid, knomi_config.ap_pwd)) {
        Serial.print("ap ip: ");
        Serial.println(WiFi.softAPIP());
    } else {
        Serial.println("access point create failed!!!\r\n");
    }
    // dns for captive portal
    bool ret = dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
    Serial.print("dnsServer: ");
    Serial.println(ret);
}

void wifi_config_loop(bool first_setup) {
    if (knomi_config_require & EEPROM_PARA_CHANGED) {
        eeprom_write_knomi_config();
        // these two have no handler below that would clear them; left set,
        // they rewrote the whole EEPROM every 100 ms until the next reboot
        knomi_config_require &= ~(WEB_POST_WEB_PASSWORD | WEB_POST_SCREENSAVER);
    }
    if (knomi_config_require & LOCAL_POST_LV_THEME_COLOR) {
        knomi_config_require &= ~LOCAL_POST_LV_THEME_COLOR;
    }

    if (first_setup) {
        knomi_config_require = WEB_POST_LOCAL_HOSTNAME | \
                              WEB_POST_WIFI_CONFIG_AP | \
                              WEB_POST_WIFI_CONFIG_STA | \
                              WEB_POST_WIFI_CONFIG_MODE;
    }

    // hostname of ESP
    if (knomi_config_require & WEB_POST_LOCAL_HOSTNAME) {
        knomi_config_require &= ~WEB_POST_LOCAL_HOSTNAME;
        // must before WiFi.begin()
        WiFi.hostname(knomi_config.hostname);
        Serial.print("mdns hostname: ");
        Serial.println(knomi_config.hostname);
    }

    // WIFI mode
    wifi_mode_t wifi_mode = wifi_get_mode_from_string(knomi_config.mode);
    if (knomi_config_require & WEB_POST_WIFI_CONFIG_MODE) {
        knomi_config_require &= ~WEB_POST_WIFI_CONFIG_MODE;
        wifi_mode_t last_mode = WiFi.getMode();
        // no modem sleep: USB powered, and sleeping until the next DTIM beacon
        // made the web UI and OTA uploads lag (ping avg 36 ms, max 159 ms)
        WiFi.setSleep(false); // kept and applied when STA starts
        WiFi.mode(wifi_mode);  /*ESP32 Access point configured*/
        sta_fallback = false;
        wifi_refresh_connected();

        if (last_mode == WIFI_MODE_AP) {
            if (wifi_mode ==  WIFI_MODE_STA || wifi_mode == WIFI_MODE_APSTA) {
                knomi_config_require |= WEB_POST_WIFI_CONFIG_STA;
            }
        } else if (last_mode == WIFI_MODE_STA) {
            if (wifi_mode ==  WIFI_MODE_AP || wifi_mode == WIFI_MODE_APSTA) {
                knomi_config_require |= WEB_POST_WIFI_CONFIG_AP;
            }
        }
    }
    if (knomi_config.sta_ssid[0] == 0 || wifi_mode == WIFI_MODE_AP) {
        wifi_status = WIFI_STATUS_ERROR;
    }

    // access point setup
    if (knomi_config_require & WEB_POST_WIFI_CONFIG_AP) {
        knomi_config_require &= ~WEB_POST_WIFI_CONFIG_AP;
        if (wifi_mode == WIFI_MODE_AP || wifi_mode == WIFI_MODE_APSTA || sta_fallback) {
            Serial.println("knomi_config_require: AP");
            wifi_start_ap();
        }
    }

    // station connect
    if (knomi_config_require & WEB_POST_WIFI_CONFIG_STA) {
        knomi_config_require &= ~WEB_POST_WIFI_CONFIG_STA;
        Serial.println("knomi_config_require: STA");
        if (wifi_mode == WIFI_MODE_STA || wifi_mode == WIFI_MODE_APSTA) {
            Serial.print("sta ssid: ");
            Serial.println(knomi_config.sta_ssid);
            Serial.print("sta pwd: ");
            Serial.println(pwd_mask(knomi_config.sta_pwd));
            WiFi.setMinSecurity(knomi_config.sta_auth);
            WiFi.setAutoReconnect(true);
            WiFi.begin(knomi_config.sta_ssid, knomi_config.sta_pwd);  /*Connecting to Defined Access point*/
            wifi_status = WIFI_STATUS_CONNECTING;
            uint32_t start = millis();
            while (millis() - start < WIFI_STA_TIMEOUT) {
                if (WiFi.status() == WL_CONNECTED) {
                    wifi_status = WIFI_STATUS_CONNECTED;
                    break;
                }
                delay(100);
            }
            if (wifi_status != WIFI_STATUS_CONNECTED) {
                // Router not up yet (power cut: it boots slower than KNOMI)
                // or wrong credentials: open the AP for setup, but keep
                // retrying the station in the background (wifi_task).
                Serial.println("sta connect failed, starting AP fallback");
                wifi_status = WIFI_STATUS_ERROR;
                sta_fallback = true;
                sta_retry_ms = millis();
                // the driver would otherwise rescan nonstop (auto-reconnect
                // on NO_AP_FOUND etc.) and drop phones on the setup AP;
                // wifi_sta_fallback_loop() retries every STA_RETRY_MS instead
                WiFi.setAutoReconnect(false);
                WiFi.disconnect();
                WiFi.mode(WIFI_MODE_APSTA);
                wifi_start_ap();
            } else {
                wifi_refresh_connected();
                Serial.print("sta ip: ");
                Serial.println(WiFi.localIP());   /*Printing IP address of Connected network*/
                // NTP - needed for the printing-screen finish-time display
                wifi_apply_time();
            }
        }
    }

    //
    if (knomi_config_require & WEB_POST_MOONRAKER) {
        knomi_config_require &= ~WEB_POST_MOONRAKER;
        printer_profile_t * active = &knomi_config.printers[knomi_config.active_printer];
        Serial.printf("klipper active_printer=%d ip=%s port=%s tool=%s\r\n",
            knomi_config.active_printer, active->ip, active->port, active->tool);
    }

    // timezone - just re-apply NTP with the new rule, no reconnect needed
    if (knomi_config_require & WEB_POST_TIMEZONE) {
        knomi_config_require &= ~WEB_POST_TIMEZONE;
        if (WiFi.status() == WL_CONNECTED) {
            wifi_apply_time();
        }
    }

    // refresh wifi scan
    if (knomi_config_require & WEB_POST_WIFI_REFRESH) {
        knomi_config_require &= ~WEB_POST_WIFI_REFRESH;
        WiFi.scanNetworks(true, false, true, 75U);
    }

    // restart
    if (knomi_config_require & WEB_POST_RESTART) {
        delay(500); // let the web response go out first
        ESP.restart();
    }
}

// AP fallback: retry the station every STA_RETRY_MS, but not while someone
// is connected to the AP (a station scan hops channels and drops them)
static void wifi_sta_fallback_loop(void) {
    if (!sta_fallback) return;
    if (WiFi.status() == WL_CONNECTED) {
        Serial.print("sta reconnected, ip: ");
        Serial.println(WiFi.localIP());
        sta_fallback = false;
        wifi_status = WIFI_STATUS_CONNECTED;
        WiFi.setAutoReconnect(true);
        if (wifi_get_mode_from_string(knomi_config.mode) == WIFI_MODE_STA) {
            dnsServer.stop();
            WiFi.softAPdisconnect(true); // back to plain STA
        }
        wifi_refresh_connected();
        wifi_apply_time();
        return;
    }
    if (millis() - sta_retry_ms > STA_RETRY_MS && WiFi.softAPgetStationNum() == 0) {
        sta_retry_ms = millis();
        Serial.println("sta retry");
        WiFi.begin(knomi_config.sta_ssid, knomi_config.sta_pwd);
    }
}

void wifi_task(void * parameter) {

    eeprom_init();
    wifi_config_loop(true);
    WiFi.scanNetworks(true, false, true, 75U);
    webserver_setup();

    while (1) {
        wifi_scan_refresh();
        wifi_config_loop(false);
        wifi_sta_fallback_loop();

        if (!sta_fallback) {
            wl_status_t s = WiFi.status();
            if (s == WL_CONNECTED) {
                wifi_status = WIFI_STATUS_CONNECTED;
            } else if (wifi_status == WIFI_STATUS_CONNECTED) {
                // includes WL_CONNECTION_LOST / WL_IDLE_STATUS while the
                // driver reconnects; those used to keep showing "connected"
                wifi_status = WIFI_STATUS_DISCONNECT;
            }
        }

        wifi_mode_t m = WiFi.getMode();
        if (m == WIFI_MODE_AP || m == WIFI_MODE_APSTA) {
            dnsServer.processNextRequest();
        }

        delay(100);
    }
}
