// GC9A01 240x240 round panel of the KNOMI2 on LovyanGFX (replaces TFT_eSPI,
// which hung in begin() on Arduino core 4 / IDF 5). Same bus as before:
// SPI2 (FSPI), 80 MHz write, no MISO; the backlight stays on the AW9346
// pulse driver in lvgl_hal.cpp.
#ifndef LGFX_KNOMI_H
#define LGFX_KNOMI_H

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "pinout.h"

class LGFX_Knomi : public lgfx::LGFX_Device {
    lgfx::Panel_GC9A01 panel;
    lgfx::Bus_SPI bus;

public:
    LGFX_Knomi(void) {
        {
            auto cfg = bus.config();
            cfg.spi_host = SPI2_HOST;
            cfg.spi_mode = 0;
            cfg.freq_write = 80000000;
            cfg.freq_read = 5000000;
            cfg.spi_3wire = false;
            cfg.use_lock = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk = GC9A01_SCLK_PIN;
            cfg.pin_mosi = GC9A01_MOSI_PIN;
            cfg.pin_miso = -1;
            cfg.pin_dc = GC9A01_DC_PIN;
            bus.config(cfg);
            panel.setBus(&bus);
        }
        {
            auto cfg = panel.config();
            cfg.pin_cs = GC9A01_CS_PIN;
            // reset done in lvgl_hal_init() with TFT_eSPI's timing: LovyanGFX
            // waits only 64 ms after reset and a freshly powered panel stays dark
            cfg.pin_rst = -1;
            cfg.pin_busy = -1;
            cfg.panel_width = 240;
            cfg.panel_height = 240;
            cfg.offset_x = 0;
            cfg.offset_y = 0;
            cfg.offset_rotation = 0;
            cfg.readable = false;
            cfg.invert = true;       // TFT_eSPI setup ran invertDisplay(1)
            cfg.rgb_order = false;
            cfg.dlen_16bit = false;
            cfg.bus_shared = false;
            panel.config(cfg);
        }
        setPanel(&panel);
    }
};

#endif
