// SPI display of the two minis (XIAO ESP32-S3 Sense), through esp_lcd's SPI panel IO:
//   orb-mini:  Waveshare 1.28inch Touch LCD, GC9A01, round 240x240 (DISPLAY_SPI_GC9A01)
//   cube-mini: Waveshare 1.54inch Touch LCD Module, ST7789S, square 240x240 (DISPLAY_SPI_ST7789)
// No vendor panel driver: both panels take the same MIPI-DCS window commands (CASET 0x2A, RASET 0x2B, RAMWR 0x2C), so
// this file sends its own init table and windows. The GC9A01 table is Waveshare's LCD_Init() from the module's Arduino
// demo (1.28inch_Touch_LCD_Arduino.zip, LCD_Driver.cpp, MIT licence; see NOTICE). The ST7789 init is what esp_lcd's
// ST7789 driver sends plus colour inversion, as in Waveshare's ESP-IDF demo for the 1.54" (lcd_driver.c).
// display_blit() gets an LVGL strip in little-endian RGB565; SPI panels want big-endian, so the bytes are swapped in
// place, and for rot180 the strip is reversed in the same pass (a 180 degree turn of a packed w x h block is the
// reversed pixel order). The strip is then queued as one DMA transfer; done() runs from the SPI interrupt.
//
// GC9A01 init table: Copyright Waveshare team (LCD_Driver.cpp V1.0, 2020-12-09). Permission is hereby granted, free of
// charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished
// to do so, subject to the following conditions: The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY
// OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
// PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
// DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
// CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include "config.h"
#if DISPLAY_SPI_GC9A01 || DISPLAY_SPI_ST7789
#include "display.h"
#include <Arduino.h>
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"

static esp_lcd_panel_io_handle_t io = nullptr;
static void (*volatile pendDone)(void*) = nullptr;
static void* volatile pendArg = nullptr;

struct InitCmd { uint8_t cmd, len; uint16_t delayMs; uint8_t data[12]; };
#if DISPLAY_SPI_GC9A01
#define LCD_NAME "GC9A01"
static const InitCmd INIT[] = {
  {0xEF, 0, 0, {}}, {0xEB, 1, 0, {0x14}}, {0xFE, 0, 0, {}}, {0xEF, 0, 0, {}}, {0xEB, 1, 0, {0x14}},
  {0x84, 1, 0, {0x40}}, {0x85, 1, 0, {0xFF}}, {0x86, 1, 0, {0xFF}}, {0x87, 1, 0, {0xFF}}, {0x88, 1, 0, {0x0A}},
  {0x89, 1, 0, {0x21}}, {0x8A, 1, 0, {0x00}}, {0x8B, 1, 0, {0x80}}, {0x8C, 1, 0, {0x01}}, {0x8D, 1, 0, {0x01}},
  {0x8E, 1, 0, {0xFF}}, {0x8F, 1, 0, {0xFF}}, {0xB6, 2, 0, {0x00, 0x20}},
  {0x36, 1, 0, {LCD_MADCTL}}, {0x3A, 1, 0, {0x05}},          // MADCTL, COLMOD 16 bit/pixel
  {0x90, 4, 0, {0x08, 0x08, 0x08, 0x08}}, {0xBD, 1, 0, {0x06}}, {0xBC, 1, 0, {0x00}}, {0xFF, 3, 0, {0x60, 0x01, 0x04}},
  {0xC3, 1, 0, {0x13}}, {0xC4, 1, 0, {0x13}}, {0xC9, 1, 0, {0x22}}, {0xBE, 1, 0, {0x11}}, {0xE1, 2, 0, {0x10, 0x0E}},
  {0xDF, 3, 0, {0x21, 0x0C, 0x02}},
  {0xF0, 6, 0, {0x45, 0x09, 0x08, 0x08, 0x26, 0x2A}}, {0xF1, 6, 0, {0x43, 0x70, 0x72, 0x36, 0x37, 0x6F}},   // gamma
  {0xF2, 6, 0, {0x45, 0x09, 0x08, 0x08, 0x26, 0x2A}}, {0xF3, 6, 0, {0x43, 0x70, 0x72, 0x36, 0x37, 0x6F}},
  {0xED, 2, 0, {0x1B, 0x0B}}, {0xAE, 1, 0, {0x77}}, {0xCD, 1, 0, {0x63}},
  {0x70, 9, 0, {0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03}}, {0xE8, 1, 0, {0x34}},
  {0x62, 12, 0, {0x18, 0x0D, 0x71, 0xED, 0x70, 0x70, 0x18, 0x0F, 0x71, 0xEF, 0x70, 0x70}},
  {0x63, 12, 0, {0x18, 0x11, 0x71, 0xF1, 0x70, 0x70, 0x18, 0x13, 0x71, 0xF3, 0x70, 0x70}},
  {0x64, 7, 0, {0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07}},
  {0x66, 10, 0, {0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00}},
  {0x67, 10, 0, {0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98}},
  {0x74, 7, 0, {0x10, 0x85, 0x80, 0x00, 0x00, 0x4E, 0x00}}, {0x98, 2, 0, {0x3E, 0x07}},
  {0x35, 0, 0, {}},                                          // tearing effect line on (not wired; harmless)
  {0x21, 0, 0, {}},                                          // INVON: the IPS panel needs inverted data
  {0x11, 0, 120, {}},                                        // SLPOUT
  {0x29, 0, 20, {}},                                         // DISPON
};
#else   // ST7789
#define LCD_NAME "ST7789"
static const InitCmd INIT[] = {
  {0x11, 0, 120, {}},                                        // SLPOUT
  {0x36, 1, 0, {LCD_MADCTL}},                                // MADCTL
  {0x3A, 1, 0, {0x55}},                                      // COLMOD 16 bit/pixel
  {0x21, 0, 0, {}},                                          // INVON (Waveshare: esp_lcd_panel_invert_color(true))
  {0x13, 0, 0, {}},                                          // NORON
  {0x29, 0, 20, {}},                                         // DISPON
};
#endif

static bool color_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  void (*d)(void*) = pendDone; void* a = pendArg;
  pendDone = nullptr;
  if (d) d(a);
  return false;
}

static void fill_black() {   // the panel RAM holds noise after power-up: clear it before the backlight comes on
  const int LINES = 10;
  uint16_t* z = (uint16_t*)heap_caps_calloc(SCREEN_W * LINES, 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!z) return;
  for (int y = 0; y < SCREEN_H; y += LINES) {
    int y2 = min(SCREEN_H, y + LINES) - 1;
    uint8_t c[4] = {0, 0, (uint8_t)((SCREEN_W - 1) >> 8), (uint8_t)((SCREEN_W - 1) & 0xFF)};
    uint8_t r[4] = {(uint8_t)(y >> 8), (uint8_t)(y & 0xFF), (uint8_t)(y2 >> 8), (uint8_t)(y2 & 0xFF)};
    esp_lcd_panel_io_tx_param(io, 0x2A, c, 4);
    esp_lcd_panel_io_tx_param(io, 0x2B, r, 4);
    esp_lcd_panel_io_tx_color(io, 0x2C, z, (size_t)SCREEN_W * (y2 - y + 1) * 2);
  }
  esp_lcd_panel_io_tx_param(io, 0x00, nullptr, 0);   // NOP: waits until the queued fills are out before z is freed
  heap_caps_free(z);
}

bool display_init() {
  ledcAttach(PIN_LCD_BL, 5000, 10);                 // backlight off until display_backlight()
  ledcWrite(PIN_LCD_BL, 0);
  pinMode(PIN_LCD_RST, OUTPUT);                     // also resets the touch controller (TP_RST on the same pin)
  digitalWrite(PIN_LCD_RST, HIGH); delay(5);
  digitalWrite(PIN_LCD_RST, LOW); delay(20);
  digitalWrite(PIN_LCD_RST, HIGH); delay(120);

  spi_bus_config_t bus = {};
  bus.sclk_io_num = PIN_LCD_SCLK; bus.mosi_io_num = PIN_LCD_MOSI; bus.miso_io_num = -1;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1;
  bus.max_transfer_sz = SCREEN_W * SCREEN_H * 2;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) { Serial.println("[lcd] SPI bus init failed"); return false; }
  esp_lcd_panel_io_spi_config_t ioc = {};
  ioc.cs_gpio_num = PIN_LCD_CS; ioc.dc_gpio_num = PIN_LCD_DC;
  ioc.spi_mode = 0; ioc.pclk_hz = LCD_SPI_HZ; ioc.trans_queue_depth = 4;
  ioc.lcd_cmd_bits = 8; ioc.lcd_param_bits = 8;
  ioc.on_color_trans_done = color_done;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ioc, &io) != ESP_OK) { Serial.println("[lcd] panel IO failed"); return false; }
  for (const InitCmd& c : INIT) {
    if (esp_lcd_panel_io_tx_param(io, c.cmd, c.len ? c.data : nullptr, c.len) != ESP_OK) { Serial.println("[lcd] init command failed"); return false; }
    if (c.delayMs) delay(c.delayMs);
  }
  fill_black();
  Serial.printf("[lcd] %s %dx%d on SPI at %d MHz, rotation %d\n", LCD_NAME, SCREEN_W, SCREEN_H,
                LCD_SPI_HZ / 1000000, DISPLAY_ROTATION);
  return true;
}

void display_backlight(int percent) {
  percent = constrain(percent, 0, 100);
  ledcWrite(PIN_LCD_BL, (uint32_t)(1023 * percent / 100));   // MOSFET low-side switch on the module: higher = brighter
}

void display_blit(int x1, int y1, int x2, int y2, const void* px, int rot, void (*done)(void*), void* arg) {
  bool rot180 = rot == 180;                         // 0 or 180 only here (lvgl_port.cpp refuses 90 and 270 on the S3)
  // px is LVGL's draw buffer, which stays ours until done(): swap (and turn) it in place.
  uint16_t* p = (uint16_t*)px;
  size_t n = (size_t)(x2 - x1 + 1) * (y2 - y1 + 1);
  if (rot180) {
    for (size_t i = 0, j = n - 1; i < j; i++, j--) { uint16_t a = p[i]; p[i] = __builtin_bswap16(p[j]); p[j] = __builtin_bswap16(a); }
    if (n & 1) p[n / 2] = __builtin_bswap16(p[n / 2]);
  } else {
    for (size_t i = 0; i < n; i++) p[i] = __builtin_bswap16(p[i]);
  }
  uint8_t c[4] = {(uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF), (uint8_t)(x2 >> 8), (uint8_t)(x2 & 0xFF)};
  uint8_t r[4] = {(uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF), (uint8_t)(y2 >> 8), (uint8_t)(y2 & 0xFF)};
  // tx_param waits for the previous strip's DMA to finish, so the window commands never overtake its pixels.
  bool ok = esp_lcd_panel_io_tx_param(io, 0x2A, c, 4) == ESP_OK && esp_lcd_panel_io_tx_param(io, 0x2B, r, 4) == ESP_OK;
  if (ok) {
    pendArg = arg; pendDone = done;
    if (esp_lcd_panel_io_tx_color(io, 0x2C, p, n * 2) == ESP_OK) return;
    pendDone = nullptr;
  }
  static uint32_t fails = 0;
  if (fails++ % 100 == 0) Serial.printf("[lcd] SPI flush failed (%lu)\n", (unsigned long)fails);
  done(arg);                                        // always release the buffer
}

#endif  // DISPLAY_SPI_GC9A01 || DISPLAY_SPI_ST7789
