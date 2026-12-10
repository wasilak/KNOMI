# KNOMI 2 firmware, community fork

Unofficial firmware for the BIGTREETECH KNOMI 2 round display (ESP32-S3,
GC9A01 240×240, CST816S touch) on Klipper printers.

This fork builds on [BTT's KNOMI firmware](https://github.com/bigtreetech/KNOMI)
and keeps its screens and animations. Most changes affect daily use. The
display shows more about the running print and restarts itself after a freeze,
and a failed Wi-Fi update rolls back to the previous build.

> Not affiliated with or endorsed by BIGTREETECH. "KNOMI" is their product
> name. Read the [license notes](#license) before you redistribute anything.

![Web UI](docs/images/webui.png)

## Highlights

- **More print information.** The big percentage comes from the slicer's M73
  progress. The ETA works like Mainsail's, and the finish time uses your time
  zone with DST. Layers, nozzle and bed temperatures and a Paused state are
  on the same screen.
- **Several printers.** Store up to 4 Moonraker hosts and switch on the
  display. When a printer is unreachable, a tap opens the picker.
- **Web UI with live status.** The page shows printer state, temperatures,
  progress and ETA. Settings need a password, and you can export or import
  the whole config as JSON.
- **Safe OTA.** Uploads need the web password. A new build stays on probation
  until it has run for 30 s on Wi-Fi. If it crashes or the device can't reach
  the network for 3 minutes, the bootloader rolls back to the previous build.
- **Self-healing screen.** A watchdog restarts the device when the LVGL task
  is stuck for 15 s and keeps the name of the step it hung in.
- **Less network and CPU load.** One Moonraker `objects/query` per poll on a keep-alive
  connection. Wi-Fi modem sleep is off, and animations run only while they
  are on screen.
- **Idle clock.** With the screensaver off, an idle printer shows the time,
  date, printer state and nozzle and bed temperatures instead of a looping
  animation. A tap opens the temperature menu.
- **Screenshots.** `GET /api/screenshot` returns the current screen as a BMP.

## Compared with the BTT firmware

Stock column: BTT firmware V1.0.2 (`firmware` branch at `0c0cda2`).

| | BTT firmware | This fork |
|---|---|---|
| Toolchain | espressif32 6.4.0 (Arduino core 2), LVGL 8.3.7, TFT_eSPI 2.5.0, ArduinoJson 6 | espressif32 9.0.0 (Arduino core 4, ESP-IDF 5), LVGL 8.4.0 with a screen-load fix, LovyanGFX 1.3, ArduinoJson 7 |
| Web server | ESPAsyncWebServer (esphome fork) | ESP32Async ESPAsyncWebServer 3 and AsyncTCP 3 |
| Printers | one Moonraker host | up to 4, picker on the display |
| Moonraker polling | 4 requests per poll | 1 `objects/query` per poll on a keep-alive connection |
| Print progress | file progress | slicer M73 progress as the big %, layers, duration |
| ETA / finish time | none | Mainsail-style ETA, finish time in the configured time zone |
| Idle screen | animation | animation, or clock with temperatures when the screensaver is off |
| Web UI | Wi-Fi and printer setup | live status card, printers, time zone, theme, screensaver, password, config export/import |
| Web password | none | HTTP Basic auth (user `admin`) for settings, API and OTA |
| OTA | ElegantOTA, no password | password, probation and automatic rollback |
| Freeze recovery | none | LVGL watchdog, restart after 15 s, last stuck step in `/api/status` |
| Wi-Fi failure | switches the saved mode to access point only | AP+STA, retries the network every 30 s |
| Serial log | prints the Wi-Fi password | no passwords in the log |
| Full command queue | command dropped, message on serial only | popup on the display |
| Diagnostics | none | `/api/status` (state, heap, stacks, fps, reset reason), `/api/screenshot` |

## Hardware

- **Tested:** BTT KNOMI 2 (ESP32-S3R8, 16 MB flash, 8 MB PSRAM).
- **Not tested:** the `knomiv1` environment for KNOMI 1 is still in
  `platformio.ini`. Nobody has tried this fork on a KNOMI 1.

## Build

You need [PlatformIO](https://platformio.org/) (CLI or the VS Code extension).

```sh
git clone <this repository>
cd knomi
pio run -e knomiv2
```

The output is `.pio/build/knomiv2/firmware.bin`. Before every build,
`patch_lvgl.py` patches the downloaded LVGL (`lv_disp.c` screen-load fix).

This repository does not publish prebuilt binaries. Build from source.

## Flash

### First time (USB)

1. Connect the KNOMI 2 to your computer with a USB-C cable.
2. Run `pio run -e knomiv2 -t upload`.
3. If the port is not found, install the WCH CH34x driver. On macOS, approve
   the driver in System Settings.

The settings layout differs from the stock firmware. After the first flash
the KNOMI starts with default settings and opens its own access point.

### Updates (Wi-Fi)

```sh
F=.pio/build/knomiv2/firmware.bin
curl -u admin:<web password> \
     --form-string "MD5=$(md5 -q "$F")" \
     -F "firmware=@$F;filename=firmware" \
     http://<knomi-host>/update
```

On Linux, use `md5sum "$F" | cut -d' ' -f1` instead of `md5 -q`. If the upload
drops halfway, the old build keeps running. Run the command again.

## Setup

1. Connect to the `BTT-KNOMI` Wi-Fi network (no password). Then open
   `http://192.168.20.1`.
2. Select your Wi-Fi network and enter the password.
3. Open the web UI at the KNOMI's new address.
4. Add your printers (name, Moonraker host, port, tool).
5. Set a web password, the time zone and the theme color.
6. Back up the config with **Export**.

The exported JSON contains your Wi-Fi and web passwords in plain text.
Store it like a password manager export.

### Klipper macros

The homing, heating, probing and QGL animations read flags from a
`_KNOMI_STATUS` macro. Add the macro to your Klipper config, for example
as `knomi.cfg`:

```ini
[gcode_macro _KNOMI_STATUS]
variable_homing: False
variable_probing: False
variable_qgling: False
variable_heating_nozzle: False
variable_heating_bed: False
gcode:

[gcode_macro G28]
rename_existing: G28.1
gcode:
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=homing VALUE=True
    G28.1 {rawparams}
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=homing VALUE=False

[gcode_macro M109]
rename_existing: M109.1
gcode:
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=heating_nozzle VALUE=True
    M109.1 {rawparams}
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=heating_nozzle VALUE=False

[gcode_macro M190]
rename_existing: M190.1
gcode:
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=heating_bed VALUE=True
    M190.1 {rawparams}
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=heating_bed VALUE=False

[gcode_macro BED_MESH_CALIBRATE]
rename_existing: BASE_BED_MESH_CALIBRATE
gcode:
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=probing VALUE=True
    BASE_BED_MESH_CALIBRATE {rawparams}
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=probing VALUE=False

[gcode_macro QUAD_GANTRY_LEVEL]
rename_existing: BTT_QUAD_GANTRY_LEVEL
gcode:
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=qgling VALUE=True
    BTT_QUAD_GANTRY_LEVEL {rawparams}
    SET_GCODE_VARIABLE MACRO=_KNOMI_STATUS VARIABLE=qgling VALUE=False
```

Without the macro the KNOMI still works. It only skips those animations.
If your config already overrides `G28`, `M109`, `M190`, `BED_MESH_CALIBRATE`
or `QUAD_GANTRY_LEVEL`, merge the `SET_GCODE_VARIABLE` lines into your own
macros. Do not add a second override.

For a progress percentage from the slicer, enable M73 output in the slicer.
Klipper then reports it in `display_status`.

### Button

- **Long press:** factory reset.
- **Triple press:** test screens.

## HTTP API

All endpoints need the web password (HTTP Basic, user `admin`) once you set one.

| Endpoint | Returns |
|---|---|
| `GET /api/status` | JSON: printer name, connection, printing or paused, temperatures and targets, progress, file, layers, duration, ETA, RSSI, uptime, heap, OTA state and partition, LVGL watchdog fields, reset reason, fps and CPU share of the screen task, task stack headroom |
| `GET /api/screenshot` | the current screen as a 240×240 24-bit BMP |
| `GET /config/export` | the full config as JSON, **passwords in plain text** |
| `POST /config/import` | restores the config from a raw JSON body (not multipart) |
| `POST /update` | OTA upload (see [Updates](#updates-wi-fi)) |

The values in `/api/status` from `lvgl_busy_pct` to `fps` cover the time since
the previous call.

## Known limitations

- Only one person has tested this fork, on a single Voron 2.4 with KNOMI 2.
- Two features have not been checked on a live print yet: the M73
  percentage and the "Printer busy" popup.
- `/api/screenshot` uses one shared buffer. Two downloads at the same time
  can mix frames.
- OTA updates only the app. The bootloader stays from the stock firmware.
- The UI design and animations are BTT's. This fork does not change them.

## License

- **BTT's code and assets have no license.** This covers the source, the
  SquareLine UI, the images and the GIF animations. BIGTREETECH has not
  published a license, so all rights stay with them. GitHub's Terms of
  Service let you fork and view this repository on GitHub. They do not let
  you redistribute BTT's work. An open issue asks BTT to clarify this:
  [bigtreetech/KNOMI#54](https://github.com/bigtreetech/KNOMI/issues/54).
- **My changes are GPL-3.0-or-later.** This covers every change made in
  this fork after upstream commit `0c0cda2`; see the git history. The
  license text is in [`COPYING`](COPYING).
- **Third-party libraries** keep their own licenses. See
  [`THIRD_PARTY.md`](THIRD_PARTY.md).

The software comes with no warranty. You use it at your own risk.

## Credits

- BIGTREETECH for the KNOMI hardware and the original firmware, UI and
  animations, with contributions from Mikhail Kryuchkov.
- LVGL, LovyanGFX, ArduinoJson, ESP32Async, AsyncElegantOTA, STM32duino,
  Adafruit and Espressif for the libraries and the platform.
