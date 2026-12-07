#pragma once
// Cube mini: a small cube around the Waveshare 1.54inch Touch LCD Module (SKU 34370): square 240x240 IPS, ST7789S over
// SPI, CST816D touch over I2C. Brain: Seeed XIAO ESP32-S3 Sense. Parts, dimensions and wiring: MINIS.md.
#define BOARD_NAME     "cube-mini"
#define DISPLAY_SPI_ST7789 1  // display_s3.cpp
#define SCREEN_ROUND   0
// MADCTL 0x00 = RGB order, top-left origin, as the esp_lcd ST7789 driver in Waveshare's ESP-IDF demo for this module.
#define LCD_MADCTL     0x00
#include "board_xiao_s3.h"
