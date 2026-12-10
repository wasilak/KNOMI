#include <Arduino.h>
#include "lvgl_hal.h"
#include "pinout.h"

#include "ui/ui.h"
#include "moonraker.h"
#include "knomi.h"
#include <esp_ota_ops.h>

// OTA probation: the Arduino core would mark a freshly flashed app valid as
// soon as it boots. Returning true keeps it pending, so the bootloader falls
// back to the previous app if this one crashes or reboots before
// ota_probation_task() confirms it.
extern "C" bool verifyRollbackLater() { return true; }

#define OTA_PROBATION_STABLE_MS  30000   // reachable and running this long = good
#define OTA_PROBATION_TIMEOUT_MS 180000  // never reachable by then = roll back

// reachable: joined the configured network, or someone is on KNOMI's own
// AP (AP-only mode, or STA fallback while the router is down)
static bool ota_probation_reachable(void) {
    return wifi_get_connect_status() == WIFI_STATUS_CONNECTED || WiFi.softAPgetStationNum() > 0;
}

// LVGL guard: a stuck lvgl ui task also kills touch (read in that task).
// Restart instead, and keep the step it was stuck in across the restart.
#define LVGL_STUCK_MS 15000
#define LVGL_FREEZE_MAGIC 0x4B4E4F4D
RTC_NOINIT_ATTR static uint32_t lvgl_freeze_magic;
RTC_NOINIT_ATTR static char lvgl_freeze_stage[24];
static char lvgl_freeze_seen[24] = "";

const char * lvgl_last_freeze(void) { return lvgl_freeze_seen; }

static void lvgl_guard_task(void * parameter) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        uint32_t beat = lvgl_heartbeat_ms;
        if (beat != 0 && millis() - beat > LVGL_STUCK_MS) {
            strlcpy(lvgl_freeze_stage, (const char *)lvgl_stage, sizeof(lvgl_freeze_stage));
            lvgl_freeze_magic = LVGL_FREEZE_MAGIC;
            Serial.printf("lvgl task stuck in %s, restarting\r\n", lvgl_freeze_stage);
            esp_restart();
        }
    }
}

static void ota_probation_task(void * parameter) {
    uint32_t connected_since = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (ota_probation_reachable()) {
            if (connected_since == 0) connected_since = millis();
            if (millis() - connected_since >= OTA_PROBATION_STABLE_MS) {
                esp_ota_mark_app_valid_cancel_rollback();
                Serial.println("OTA probation passed, app marked valid");
                vTaskDelete(NULL);
            }
        } else {
            connected_since = 0;
        }
        // only while unreachable: a link that came up late still gets its
        // full stable period
        if (connected_since == 0 && millis() >= OTA_PROBATION_TIMEOUT_MS) {
            Serial.println("OTA probation failed (unreachable), rolling back");
            esp_ota_mark_app_invalid_rollback_and_reboot(); // reboots if a previous app exists
            esp_ota_mark_app_valid_cancel_rollback();       // none to go back to: keep this one
            vTaskDelete(NULL);
        }
    }
}


// Hardware init
#ifdef I2C0_SUPPORT
TwoWire i2c0 = TwoWire(0);
// TwoWire i2c1 = TwoWire(1);
#endif

void lvgl_ui_task(void * parameter);
void lis2dw12_task(void * parameter);
void wifi_task(void * parameter);
void moonraker_task(void * parameter);
void setup() {
    Serial.begin(115200);
    while (!Serial)
        delay(10);
    Serial.println("\r\n\r\n------------- Knomi startup -----------\r\n");
    Serial.println("SPI Flash: ");
    Serial.print("  Size: ");
    Serial.println(ESP.getFlashChipSize());
    Serial.print("  Speed: ");
    Serial.println(ESP.getFlashChipSpeed());
    Serial.print("  Mode: ");
    Serial.println(ESP.getFlashChipMode());
    Serial.println("SPI PSRAM: ");
    Serial.print("  Found: ");
    Serial.println(psramFound());
    Serial.print("  Size: ");
    Serial.println(ESP.getPsramSize());
    Serial.println("\r\n\r\n------------------------------------------\r\n");

#ifdef I2C0_SUPPORT
    i2c0.begin(I2C0_SDA_PIN, I2C0_SCL_PIN, I2C0_SPEED);
    // i2c1.begin(I2C1_SDA_PIN, I2C1_SCL_PIN, I2C1_SPEED);
#endif

    moonraker.begin(); // mutexes must exist before the tasks use them

    if (lvgl_freeze_magic == LVGL_FREEZE_MAGIC) {
        lvgl_freeze_stage[sizeof(lvgl_freeze_stage) - 1] = 0;
        strlcpy(lvgl_freeze_seen, lvgl_freeze_stage, sizeof(lvgl_freeze_seen));
    }
    lvgl_freeze_magic = 0;
    xTaskCreate(lvgl_guard_task, "lvgl guard", 2560, NULL, 2, NULL);

    esp_ota_img_states_t ota_state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &ota_state) == ESP_OK
        && ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        xTaskCreate(ota_probation_task, "ota probation", 3072, NULL, 1, NULL);
    }

    xTaskCreate(lvgl_ui_task, "lvgl ui",
        8192,  // Stack size (bytes); 4096 left no headroom for HTTP/JSON/printf/GIF decode
        NULL,  // Parameter to pass
        10,     // Task priority
        NULL   // Task handle
        );

#ifdef LIS2DW_SUPPORT
    xTaskCreate(lis2dw12_task, "lis2dw12",
        4096,  // Stack size (bytes)
        NULL,  // Parameter to pass
        9,     // Task priority
        NULL   // Task handle
        );
#endif

    xTaskCreate(wifi_task, "wifi",
        8192,  // Stack size (bytes); 4096 left no headroom for HTTP/JSON/printf/GIF decode
        NULL,  // Parameter to pass
        8,     // Task priority
        NULL   // Task handle
        );

    xTaskCreate(moonraker_task, "moonraker",
        8192,  // Stack size (bytes); 4096 left no headroom for HTTP/JSON/printf/GIF decode
        NULL,  // Parameter to pass
        7,     // Task priority
        NULL   // Task handle
        );
}

void loop() {
    // everything runs in the tasks above; an empty loop() would just spin
    vTaskDelete(NULL);
}
