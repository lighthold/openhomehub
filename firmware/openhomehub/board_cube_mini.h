#pragma once
// Cube mini: a small wedge around the Waveshare 1.54inch Touch LCD Module (SKU 34370): square 240x240 IPS, ST7789 over
// SPI, CST816D touch over I2C, on the display port of a Waveshare ESP32-S3-CAM board. Parts and connections: MINIS.md.
#define BOARD_NAME     "cube-mini"
#define DISPLAY_SPI_ST7789 1  // display_s3.cpp
#define SCREEN_ROUND   0
#define SCREEN_W 240
#define SCREEN_H 240
// MADCTL 0x00 = RGB order, top-left origin, as the esp_lcd ST7789 driver in Waveshare's ESP-IDF demo for this module.
#define LCD_MADCTL     0x00
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 180  // the module sits upside down in the case (its connector at the top): case/cube-mini
#endif
#ifndef LCD_SPI_HZ
#define LCD_SPI_HZ   40000000
#endif
// UI font sizes (FONT_SMALL, FONT_MEDIUM, FONT_CLOCK) are 14 / 16 / 40 px (ui_fonts.c, tools/make_ui_fonts.sh).
// Proportional to the 800 px orb would be 12/14/36; the small ones are raised so the date and the setup password stay
// readable on a 28 mm screen.
#include "board_s3_cam.h"
