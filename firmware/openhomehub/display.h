#pragma once
// MIPI-DSI panel of the Waveshare ESP32-P4 boards on 2 lanes (esp_lcd DPI), and its PWM backlight: the 800x800 round
// JD9365 of the ESP32-P4-WIFI6-Touch-LCD-3.4C (orb) or the 720x720 JD9365DA / ST7703 of the -4B (cube, PANEL_4B).
// One RGB565 frame buffer in PSRAM that the DSI host scans out continuously; display_blit() copies a rendered block
// into it with the P4's PPA (2D DMA), turned on the way when asked.
#include <stdint.h>
#include <stdbool.h>

bool display_init();                       // LDO, panel power, DSI bus, panel init + video stream; backlight stays off
void display_backlight(int percent);       // 0-100
// Copy an RGB565 block (rows packed) to the panel at x1,y1..x2,y2 (panel coordinates, inclusive), turned rot degrees
// counter-clockwise on the way (0, 90, 180 or 270, as LVGL's display rotation; the caller passes the already-rotated
// target area, so for 90 and 270 the source block is (y2-y1+1) wide and (x2-x1+1) tall). The SPI panels of the minis
// take 0 and 180 only. done(arg) runs when the source buffer may be reused, possibly from an interrupt; it always runs,
// also when the copy fails.
void display_blit(int x1, int y1, int x2, int y2, const void* px, int rot, void (*done)(void*), void* arg);
