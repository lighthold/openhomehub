#pragma once
// Orb mini: a small ball around the Waveshare 1.28inch Touch LCD (SKU 24155): round 240x240 IPS, GC9A01 over SPI,
// CST816S touch over I2C. Brain: Seeed XIAO ESP32-S3 Sense. Parts, dimensions and wiring: MINIS.md.
#define BOARD_NAME     "orb-mini"
#define DISPLAY_SPI_GC9A01 1  // display_s3.cpp
#define SCREEN_ROUND   1
// MADCTL 0x08 = BGR order, as in Waveshare's LCD_1in28 driver for this module (LCD_1IN28_SetAttributes).
#define LCD_MADCTL     0x08
#include "board_xiao_s3.h"
