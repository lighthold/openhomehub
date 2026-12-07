#pragma once
// Hardware bring-up shared by every board: the I2C bus, the panel, touch and the LVGL port.
#include <Arduino.h>
#include "lvgl_port.h"     // lvgl_port_lock() / lvgl_port_unlock() and ui_font()

// Starts I2C (pins and clock from the board header), lists the devices that answer, then the panel, touch and LVGL.
// The backlight comes on last, over a black frame.
void board_init();
