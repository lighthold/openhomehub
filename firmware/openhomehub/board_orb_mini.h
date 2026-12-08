#pragma once
// Orb mini: a small ball around the Waveshare 1.85inch Touch LCD Module (SKU 35079): round 360x360 IPS, ST77916 over
// QSPI, CST816S touch over I2C, on the display port of a Waveshare ESP32-S3-CAM board. Parts and connections: MINIS.md.
#define BOARD_NAME     "orb-mini"
#define DISPLAY_QSPI_ST77916 1  // display_s3.cpp
#define SCREEN_ROUND   1
#define SCREEN_W 360
#define SCREEN_H 360
#ifndef LCD_SPI_HZ
#define LCD_SPI_HZ   40000000   // Waveshare's example runs the panel at 80 MHz on its own board; 40 MHz over the 200 mm cable
#endif
// UI font sizes (FONT_SMALL, FONT_MEDIUM, FONT_CLOCK) are 18 / 21 / 54 px (ui_fonts.c, tools/make_ui_fonts.sh):
// the 800 px Orb's 40 / 46 / 120 px in proportion.
#include "board_s3_cam.h"
