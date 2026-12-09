#include <AsyncElegantOTA.h>

AsyncElegantOtaClass AsyncElegantOTA;

void AsyncElegantOtaClass::setID(const char* id){
    _id = id;
}

void AsyncElegantOtaClass::setAuthCheck(bool (*check)(AsyncWebServerRequest *request)){
    _authCheck = check;
}

bool AsyncElegantOtaClass::authorized(AsyncWebServerRequest *request){
    if(_authCheck) return _authCheck(request);
    if(!_authRequired) return true;
    return request->authenticate(_username.c_str(), _password.c_str());
}

// per-upload state, kept in request->_tempObject (freed by the request)
typedef struct {
    bool failed;      // an error response was already sent, ignore the rest
} ota_upload_state_t;

static void ota_fail(AsyncWebServerRequest *request, ota_upload_state_t *st, int code, const char *msg){
    // abort, or the esp_ota handle stays open and every later
    // Update.begin() fails until a power cycle
    if(Update.isRunning()) Update.abort();
    if(st && !st->failed){
        st->failed = true;
        request->send(code, "text/plain", msg);
    }
}

static void ota_restart_task(void *){
    delay(1000); // let the response reach the client
    ESP.restart();
}

void AsyncElegantOtaClass::begin(AsyncWebServer *server, const char* username, const char* password){
    _server = server;

    if(strlen(username) > 0){
        _authRequired = true;
        _username = username;
        _password = password;
    }else{
        _authRequired = false;
        _username = "";
        _password = "";
    }

    _server->on("/update/identity", HTTP_GET, [&](AsyncWebServerRequest *request){
        if(!authorized(request)) return request->requestAuthentication();
        #if defined(ESP8266)
            request->send(200, "application/json", "{\"id\": \""+_id+"\", \"hardware\": \"ESP8266\"}");
        #elif defined(ESP32)
            request->send(200, "application/json", "{\"id\": \""+_id+"\", \"hardware\": \"ESP32\"}");
        #endif
    });

    _server->on("/update", HTTP_GET, [&](AsyncWebServerRequest *request){
        if(!authorized(request)) return request->requestAuthentication();
        AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", ELEGANT_HTML, ELEGANT_HTML_SIZE);
        response->addHeader("Content-Encoding", "gzip");
        request->send(response);
    });

    _server->on("/update", HTTP_POST, [&](AsyncWebServerRequest *request) {
        // runs after the whole upload went through the handler below
        ota_upload_state_t *st = (ota_upload_state_t *)request->_tempObject;
        if(st && st->failed) return; // error (or 401) already answered
        if(!authorized(request)) return request->requestAuthentication();
        if(st == nullptr) return request->send(400, "text/plain", "No firmware uploaded");
        bool ok = !Update.hasError() && !Update.isRunning();
        AsyncWebServerResponse *response = request->beginResponse(ok ? 200 : 500, "text/plain", ok ? "OK" : "FAIL");
        response->addHeader("Connection", "close");
        request->send(response);
        if(ok) restart();
    }, [&](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        //Upload handler chunks in data
        if (!index) {
            ota_upload_state_t *st = (ota_upload_state_t *)calloc(1, sizeof(ota_upload_state_t));
            request->_tempObject = st;
            if(st == nullptr) return;
            if(!authorized(request)){
                st->failed = true;
                return request->requestAuthentication();
            }
            // a dropped connection mid-upload must not leave OTA open
            request->onDisconnect([](){
                if(Update.isRunning()) Update.abort();
            });

            if(!request->hasParam("MD5", true)) {
                return ota_fail(request, st, 400, "MD5 parameter missing");
            }

            if(!Update.setMD5(request->getParam("MD5", true)->value().c_str())) {
                return ota_fail(request, st, 400, "MD5 parameter invalid");
            }

            #if defined(ESP8266)
                int cmd = (filename == "filesystem") ? U_FS : U_FLASH;
                Update.runAsync(true);
                size_t fsSize = ((size_t) &_FS_end - (size_t) &_FS_start);
                uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
                if (!Update.begin((cmd == U_FS)?fsSize:maxSketchSpace, cmd)){ // Start with max available size
            #elif defined(ESP32)
                int cmd = (filename == "filesystem") ? U_SPIFFS : U_FLASH;
                if (Update.isRunning()) Update.abort(); // leftover from an earlier failed upload
                if (!Update.begin(UPDATE_SIZE_UNKNOWN, cmd)) { // Start with max available size
            #endif
                Update.printError(Serial);
                return ota_fail(request, st, 400, "OTA could not begin");
            }
        }

        ota_upload_state_t *st = (ota_upload_state_t *)request->_tempObject;
        if(st == nullptr || st->failed) return;

        // Write chunked data to the free sketch space
        if(len){
            if (Update.write(data, len) != len) {
                Update.printError(Serial);
                return ota_fail(request, st, 400, "OTA write failed");
            }
        }

        if (final) { // if the final flag is set then this is the last frame of data
            if (!Update.end(true)) { //true to set the size to the current progress
                Update.printError(Serial);
                return ota_fail(request, st, 400, "Could not end OTA");
            }
        }
    });
}

// deprecated, keeping for backward compatibility
void AsyncElegantOtaClass::loop() {
}

// restart from a separate task: blocking here would stall async_tcp
void AsyncElegantOtaClass::restart() {
    xTaskCreate(ota_restart_task, "ota restart", 2048, NULL, 1, NULL);
}

#include "config.h"
String AsyncElegantOtaClass::getID(){
    return FW_VERSION;
}
