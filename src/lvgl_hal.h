#ifndef LVGL_HAL_H
#define LVGL_HAL_H

#include <Arduino.h>
#include "tft_setup.h"  // TFT_WIDTH / TFT_HEIGHT
#include "lgfx_knomi.h"
#include <SPI.h>
#include <CST816S.h>

#include "knomi.h"
#include "lvgl.h"

void lvgl_hal_init(void);
void tft_set_backlight(int8_t light);

#endif
