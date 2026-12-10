# Third-party components

This firmware builds in the components below, and each keeps its own
license. PlatformIO downloads the libraries in `platformio.ini` at
build time, so their source and license text are in each project's
repository. The copies in `lib/` are in this repository.

| Component | Version | License | Source | In this repository |
|---|---|---|---|---|
| BTT KNOMI firmware: source, SquareLine UI, images, GIF animations, `lib/Button`, `lib/CST816S` | V1.0.2 (`0c0cda2`) | **none published, all rights reserved** | [bigtreetech/KNOMI](https://github.com/bigtreetech/KNOMI) | yes, modified |
| Inter font (`src/ui/fonts/ui_font_Inter*.c`, converted to LVGL bitmaps by BTT) | SemiBold | SIL OFL 1.1 | [rsms/inter](https://github.com/rsms/inter) | yes |
| AsyncElegantOTA (`lib/AsyncElegantOTA`) | 2.2.7, patched | MIT | [ayushsharma82/AsyncElegantOTA](https://github.com/ayushsharma82/AsyncElegantOTA) | yes, modified, see the `Update.abort()` comments |
| LVGL | 8.4.0, patched at build time by `patch_lvgl.py` | MIT | [lvgl/lvgl](https://github.com/lvgl/lvgl) | no |
| LovyanGFX | ^1.3.1 | FreeBSD (BSD-2-Clause). Parts derived from Adafruit GFX and TFT_eSPI are under BSD and MIT, see its `license.txt` | [lovyan03/LovyanGFX](https://github.com/lovyan03/LovyanGFX) | no |
| ArduinoJson | ^7.4.3 | MIT | [bblanchon/ArduinoJson](https://github.com/bblanchon/ArduinoJson) | no |
| ESPAsyncWebServer | ^3.12.1 | LGPL-3.0 | [ESP32Async/ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) | no |
| AsyncTCP | ^3.6.1 | LGPL-3.0 | [ESP32Async/AsyncTCP](https://github.com/ESP32Async/AsyncTCP) | no |
| LIS2DW12 | 2.1.1 | BSD-3-Clause (in the source headers) | [stm32duino/LIS2DW12](https://github.com/stm32duino/LIS2DW12) | no |
| Adafruit SHT4x | 1.0.5 | BSD | [adafruit/Adafruit_SHT4X](https://github.com/adafruit/Adafruit_SHT4X) | no |
| Adafruit BusIO (SHT4x dependency) | latest | MIT | [adafruit/Adafruit_BusIO](https://github.com/adafruit/Adafruit_BusIO) | no |
| Adafruit Unified Sensor (SHT4x dependency) | latest | Apache-2.0 | [adafruit/Adafruit_Sensor](https://github.com/adafruit/Adafruit_Sensor) | no |
| Arduino core for ESP32 | 4.0.0 via espressif32 9.0.0 | LGPL-2.1 | [espressif/arduino-esp32](https://github.com/espressif/arduino-esp32) | no |
| ESP-IDF | 5.x via espressif32 9.0.0 | Apache-2.0 | [espressif/esp-idf](https://github.com/espressif/esp-idf) | no |

## Obligations

- **LGPL libraries** (ESPAsyncWebServer, AsyncTCP, Arduino core): the
  firmware links them statically. This repository publishes the full source
  and the build setup, so you can rebuild the firmware with a modified
  version of any of them. If you distribute a binary, ship or link the
  matching source too.
- **MIT, BSD and Apache-2.0 components:** keep their copyright and license
  notices in source and binary distributions.
- **Inter (OFL 1.1):** the converted font files are a Modified Version
  under the OFL. They may not be sold on their own, and a redistribution
  must include the OFL text and Inter's copyright notice, both in [`licenses/Inter-OFL.txt`](licenses/Inter-OFL.txt).
- **BTT components:** no license grants you any rights to them. See the
  License section of the [README](README.md#license).
