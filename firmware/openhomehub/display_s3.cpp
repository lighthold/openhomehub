// Display of the two minis, on the 18-pin display port of the Waveshare ESP32-S3-CAM board, through esp_lcd's SPI
// panel IO:
//   orb-mini:  Waveshare 1.85inch Touch LCD Module, ST77916, round 360x360, four data lines (DISPLAY_QSPI_ST77916)
//   cube-mini: Waveshare 1.54inch Touch LCD Module, ST7789, square 240x240, plain SPI (DISPLAY_SPI_ST7789)
// No vendor panel driver: both panels take the same MIPI-DCS window commands (CASET 0x2A, RASET 0x2B, RAMWR 0x2C), so
// this file sends its own init table and windows. On four data lines every command travels in a 32-bit word, as
// Espressif's esp_lcd_st77916 driver frames it: opcode 0x02 (parameters on one line) or 0x32 (pixels on four), then
// the command in the second byte. The ST77916 tables are in st77916_init.h (two panel revisions, told apart by the ID
// register 0x04, as Waveshare's example for the module does). The ST7789 init is what esp_lcd's ST7789 driver sends
// plus colour inversion, as in Waveshare's ESP-IDF demo for the 1.54" (lcd_driver.c).
// The panel's reset and the backlight are on the board's I/O expander (io_expander.cpp); the backlight's PWM is
// inverted there (0 is full brightness, as in Waveshare's io_extension.cpp).
// display_blit() gets an LVGL strip in little-endian RGB565; the panels want big-endian, so the bytes are swapped in
// place, and for rot180 the strip is reversed in the same pass (a 180 degree turn of a packed w x h block is the
// reversed pixel order). The strip is then queued as one DMA transfer; done() runs from the SPI interrupt.
#include "config.h"
#if DISPLAY_QSPI_ST77916 || DISPLAY_SPI_ST7789
#include "display.h"
#include "io_expander.h"
#include <Arduino.h>
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"

static esp_lcd_panel_io_handle_t io = nullptr;
static void (*volatile pendDone)(void*) = nullptr;
static void* volatile pendArg = nullptr;

#if DISPLAY_QSPI_ST77916
#include "st77916_init.h"
#define LCD_NAME "ST77916"
static const uint32_t OP_WRITE = 0x02, OP_READ = 0x0B, OP_PIXELS = 0x32;
static int framed(uint32_t opcode, uint8_t cmd) { return (int)((opcode << 24) | ((uint32_t)cmd << 8)); }
static esp_err_t tx_cmd(uint8_t cmd, const void* data, size_t n) { return esp_lcd_panel_io_tx_param(io, framed(OP_WRITE, cmd), data, n); }
static esp_err_t tx_pixels(const void* px, size_t bytes) { return esp_lcd_panel_io_tx_color(io, framed(OP_PIXELS, 0x2C), px, bytes); }
#else   // ST7789
#define LCD_NAME "ST7789"
struct InitCmd { uint8_t cmd, len; uint16_t delayMs; uint8_t data[4]; };
static const InitCmd INIT[] = {
  {0x11, 0, 120, {}},                                        // SLPOUT
  {0x36, 1, 0, {LCD_MADCTL}},                                // MADCTL
  {0x3A, 1, 0, {0x55}},                                      // COLMOD 16 bit/pixel
  {0x21, 0, 0, {}},                                          // INVON (Waveshare: esp_lcd_panel_invert_color(true))
  {0x13, 0, 0, {}},                                          // NORON
  {0x29, 0, 20, {}},                                         // DISPON
};
static esp_err_t tx_cmd(uint8_t cmd, const void* data, size_t n) { return esp_lcd_panel_io_tx_param(io, cmd, data, n); }
static esp_err_t tx_pixels(const void* px, size_t bytes) { return esp_lcd_panel_io_tx_color(io, 0x2C, px, bytes); }
#endif

static bool color_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  void (*d)(void*) = pendDone; void* a = pendArg;
  pendDone = nullptr;
  if (d) d(a);
  return false;
}

static bool window(int x1, int y1, int x2, int y2) {
  uint8_t c[4] = {(uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF), (uint8_t)(x2 >> 8), (uint8_t)(x2 & 0xFF)};
  uint8_t r[4] = {(uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF), (uint8_t)(y2 >> 8), (uint8_t)(y2 & 0xFF)};
  return tx_cmd(0x2A, c, 4) == ESP_OK && tx_cmd(0x2B, r, 4) == ESP_OK;
}

static void fill_black() {   // the panel RAM holds noise after power-up: clear it before the backlight comes on
  const int LINES = 10;
  uint16_t* z = (uint16_t*)heap_caps_calloc(SCREEN_W * LINES, 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!z) return;
  for (int y = 0; y < SCREEN_H; y += LINES) {
    int y2 = min(SCREEN_H, y + LINES) - 1;
    window(0, y, SCREEN_W - 1, y2);
    tx_pixels(z, (size_t)SCREEN_W * (y2 - y + 1) * 2);
  }
  tx_cmd(0x00, nullptr, 0);   // NOP: waits until the queued fills are out before z is freed
  heap_caps_free(z);
}

static bool open_io(uint32_t hz) {
  esp_lcd_panel_io_spi_config_t ioc = {};
  ioc.cs_gpio_num = PIN_LCD_CS;
  ioc.spi_mode = 0; ioc.pclk_hz = hz; ioc.trans_queue_depth = 4;
  ioc.lcd_param_bits = 8;
  ioc.on_color_trans_done = color_done;
#if DISPLAY_QSPI_ST77916
  ioc.dc_gpio_num = -1; ioc.lcd_cmd_bits = 32; ioc.flags.quad_mode = 1;
#else
  ioc.dc_gpio_num = PIN_LCD_D2; ioc.lcd_cmd_bits = 8;
#endif
  return esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ioc, &io) == ESP_OK;
}

#if DISPLAY_QSPI_ST77916
// Sends one of the packed tables of st77916_init.h: {command, delay ms, count, parameters...}.
static bool send_table(const uint8_t* t, size_t bytes) {
  for (size_t i = 0; i + 3 <= bytes;) {
    uint8_t cmd = t[i], wait = t[i + 1], n = t[i + 2];
    if (i + 3 + n > bytes) return false;
    if (tx_cmd(cmd, n ? t + i + 3 : nullptr, n) != ESP_OK) return false;
    if (wait) delay(wait);
    i += 3 + n;
  }
  return true;
}

static bool panel_init() {
  // The ID read at 3 MHz, as in Waveshare's example; then the same IO again at full speed.
  uint8_t id[4] = {0};
  bool revB = false;
  if (open_io(3000000)) {
    if (esp_lcd_panel_io_rx_param(io, framed(OP_READ, 0x04), id, sizeof id) == ESP_OK)
      revB = id[0] == 0x00 && id[1] == 0x02 && id[2] == 0x7F && id[3] == 0x7F;
    esp_lcd_panel_io_del(io);
    io = nullptr;
  }
  if (!open_io(LCD_SPI_HZ)) return false;
  Serial.printf("[lcd] ST77916 ID %02X %02X %02X %02X: init table %c\n", id[0], id[1], id[2], id[3], revB ? 'B' : 'A');
  const uint8_t madctl = 0x00, colmod = 0x55;            // RGB order, 16 bit/pixel, as esp_lcd_st77916 sends first
  if (tx_cmd(0x36, &madctl, 1) != ESP_OK || tx_cmd(0x3A, &colmod, 1) != ESP_OK) return false;
  return revB ? send_table(ST77916_INIT_B, sizeof ST77916_INIT_B) : send_table(ST77916_INIT_A, sizeof ST77916_INIT_A);
}
#else
static bool panel_init() {
  if (!open_io(LCD_SPI_HZ)) return false;
  for (const InitCmd& c : INIT) {
    if (tx_cmd(c.cmd, c.len ? c.data : nullptr, c.len) != ESP_OK) return false;
    if (c.delayMs) delay(c.delayMs);
  }
  return true;
}
#endif

bool display_init() {
  expander_init();
  expander_pwm(255);                                // backlight off until display_backlight()
  expander_write(EXIO_LCD_RST, true); expander_write(EXIO_TP_RST, true); delay(10);
  expander_write(EXIO_LCD_RST, false); expander_write(EXIO_TP_RST, false); delay(20);
  expander_write(EXIO_LCD_RST, true); expander_write(EXIO_TP_RST, true); delay(120);

  spi_bus_config_t bus = {};
  bus.sclk_io_num = PIN_LCD_SCLK;
  bus.max_transfer_sz = SCREEN_W * LVGL_STRIP_LINES * 2;
#if DISPLAY_QSPI_ST77916
  bus.data0_io_num = PIN_LCD_D0; bus.data1_io_num = PIN_LCD_D1; bus.data2_io_num = PIN_LCD_D2; bus.data3_io_num = PIN_LCD_D3;
  bus.flags = SPICOMMON_BUSFLAG_QUAD;
#else
  bus.mosi_io_num = PIN_LCD_D0; bus.miso_io_num = -1; bus.quadwp_io_num = -1; bus.quadhd_io_num = -1;
#endif
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) { Serial.println("[lcd] SPI bus init failed"); return false; }
  if (!panel_init()) { Serial.println("[lcd] panel init failed"); return false; }
  fill_black();
  Serial.printf("[lcd] %s %dx%d at %d MHz, rotation %d\n", LCD_NAME, SCREEN_W, SCREEN_H, LCD_SPI_HZ / 1000000,
                DISPLAY_ROTATION);
  return true;
}

void display_backlight(int percent) {
  percent = constrain(percent, 0, 100);
  expander_pwm((uint8_t)(255 * (100 - percent) / 100));   // inverted: 0 is full brightness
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
  // tx_param waits for the previous strip's DMA to finish, so the window commands never overtake its pixels.
  if (io && window(x1, y1, x2, y2)) {
    pendArg = arg; pendDone = done;
    if (tx_pixels(p, n * 2) == ESP_OK) return;
    pendDone = nullptr;
  }
  static uint32_t fails = 0;
  if (fails++ % 100 == 0) Serial.printf("[lcd] SPI flush failed (%lu)\n", (unsigned long)fails);
  done(arg);                                        // always release the buffer
}

#endif  // DISPLAY_QSPI_ST77916 || DISPLAY_SPI_ST7789
