// MIPI-DSI panel + backlight for the Waveshare ESP32-P4 boards, written against ESP-IDF 5.5's esp_lcd DSI/DPI driver
// (the one inside arduino-esp32 3.3.x).
//
// Orb, ESP32-P4-WIFI6-Touch-LCD-3.4C (800x800 round JD9365). Sequence and values from Waveshare's ESP-IDF BSP
// waveshare/esp32_p4_wifi6_touch_lcd_xc 3.0.1 (bsp_display_new_with_handles, bsp_display_brightness_init) and the panel
// driver it uses, waveshare/esp_lcd_jd9365 2.0.0 (esp_lcd_new_panel_jd9365, panel_jd9365_reset, panel_jd9365_init):
//   DSI PHY power from LDO channel 3 at 2.5 V; 2 data lanes at 1500 Mbps; DPI clock 80 MHz, RGB565, one frame buffer;
//   800x800 with hsync 20/20/40 and vsync 4/12/24 (pulse/back/front porch); panel power IC at I2C 0x45 written before
//   the panel starts; reset GPIO27 high 5 ms, low 10 ms, high 120 ms; then ID read, page 0, MADCTL 0 (RGB), COLMOD
//   0x55 (RGB565), 0x80 = 0x01 (2 lanes), the 3.4C vendor table (jd9365_init.h), and the DPI video stream.
//
// Cube, ESP32-P4-WIFI6-Touch-LCD-4B (PANEL_4B: 720x720 square, a JD9365DA or an ST7703 module depending on the batch).
// From Waveshare's board definition waveshareteam/waveshare_boards v0.3.1 (boards/esp32_p4_wifi6_touch_lcd_4b:
// board_peripherals.yaml, board_devices.yaml, setup_device.c, lcd_panel_probe.c) and the drivers it selects:
//   same LDO; 2 lanes at 480 Mbps; reset as above, then the controller is identified the way lcd_panel_probe.c does it:
//   DCS 0x04 = 38 21 1F is an ST7703; otherwise unlock the JD9365 pages (E0 00, E1 93, E2 65, E3 F8, E0 01) and read
//   page 1 registers 8D/8E = 93 65. A second reset follows (Board Manager resets the panel after its probe hook).
//   ST7703: 38 MHz, hsync 20/50/50, vsync 4/20/20 (ST7703_720_720_PANEL_60HZ_DPI_CONFIG), then the esp_lcd_st7703 2.0.0
//   init (ID read, MADCTL 0, vendor table). JD9365DA: 240/7 MHz, hsync 24/30/30, vsync 2/16/12, then the espressif
//   esp_lcd_jd9365 2.0.2 init (ID read, page 0, MADCTL, COLMOD, lanes) with the 8904ANT 720x720 table. An unidentified
//   panel gets the ST7703 path, the 4B's documented default. No panel power IC on the 4B.
#include "config.h"
#if DISPLAY_JD9365_DSI   // this board uses it (config.h / board_*.h)
#include "display.h"
#ifndef PANEL_4B
#define PANEL_4B 0
#endif
#if PANEL_4B
#include "panel_4b_init.h"
#else
#include "jd9365_init.h"
#endif
#include <Arduino.h>
#include <Wire.h>
#include <string.h>
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "driver/gpio.h"
#include "driver/ppa.h"
#include "esp_cache.h"

static const int W = SCREEN_W, H = SCREEN_H;
static const size_t FB_BYTES = (size_t)W * H * 2;
static esp_lcd_dsi_bus_handle_t dsiBus;
static esp_lcd_panel_io_handle_t dbi;
static esp_lcd_panel_handle_t dpi;
static esp_ldo_channel_handle_t ldo;
static ppa_client_handle_t ppa;
static uint16_t* fb;                         // the DPI frame buffer (PSRAM, allocated by esp_lcd)

// Hardware reset, GPIO27 active low: high 5 ms, low 10 ms, high 120 ms (panel_jd9365_reset / panel_st7703_reset).
static void panel_reset() {
  gpio_config_t g; memset(&g, 0, sizeof g);
  g.pin_bit_mask = 1ULL << PIN_LCD_RST; g.mode = GPIO_MODE_OUTPUT;
  gpio_config(&g);
  gpio_set_level((gpio_num_t)PIN_LCD_RST, 1); delay(5);
  gpio_set_level((gpio_num_t)PIN_LCD_RST, 0); delay(10);
  gpio_set_level((gpio_num_t)PIN_LCD_RST, 1); delay(120);
}

#if !PANEL_4B
// Panel power IC at 0x45 (not named by Waveshare). The ESP-IDF panel driver writes it on every start; their Arduino
// examples (Arduino_GFX) do not. Doing it when the chip answers matches the factory firmware and is harmless otherwise.
static void panel_power_ic() {
  auto wr = [](uint8_t reg, uint8_t v) { Wire.beginTransmission(0x45); Wire.write(reg); Wire.write(v); return Wire.endTransmission() == 0; };
  Wire.beginTransmission(0x45);
  if (Wire.endTransmission() != 0) { Serial.println("[lcd] no panel power IC at 0x45, skipping its setup"); return; }
  bool ok = wr(0x95, 0x11) && wr(0x95, 0x17) && wr(0x96, 0x00);
  delay(100);
  ok = wr(0x96, 0xFF) && ok;
  Serial.printf("[lcd] panel power IC 0x45 %s\n", ok ? "set" : "write FAILED");
  delay(1000);                               // the driver waits 1 s before starting the panel
}
#endif

static bool tx(uint8_t cmd, uint8_t v) { return esp_lcd_panel_io_tx_param(dbi, cmd, &v, 1) == ESP_OK; }

bool display_init() {
  // Backlight first, at 0, so the panel's power-up garbage stays dark. AP3032 boost: the PWM drives its feedback node,
  // so a higher duty is dimmer; the LEDC output is inverted (as in the BSP) to make the duty mean brightness.
  ledcAttach(PIN_LCD_BL, 5000, 10);
  ledcOutputInvert(PIN_LCD_BL, true);
  ledcWrite(PIN_LCD_BL, 0);

  esp_ldo_channel_config_t lc; memset(&lc, 0, sizeof lc);
  lc.chan_id = 3; lc.voltage_mv = 2500;      // VDD_MIPI_DPHY
  if (esp_ldo_acquire_channel(&lc, &ldo) != ESP_OK) { Serial.println("[lcd] DSI PHY LDO failed"); return false; }

  esp_lcd_dsi_bus_config_t bc; memset(&bc, 0, sizeof bc);
  bc.bus_id = 0; bc.num_data_lanes = 2; bc.lane_bit_rate_mbps = PANEL_4B ? 480 : 1500;
  bc.phy_clk_src = (mipi_dsi_phy_pllref_clock_source_t)0;   // 0 = IDF picks the PHY reference for the chip revision
  if (esp_lcd_new_dsi_bus(&bc, &dsiBus) != ESP_OK) { Serial.println("[lcd] DSI bus failed"); return false; }
  esp_lcd_dbi_io_config_t ic; memset(&ic, 0, sizeof ic);
  ic.virtual_channel = 0; ic.lcd_cmd_bits = 8; ic.lcd_param_bits = 8;
  if (esp_lcd_new_panel_io_dbi(dsiBus, &ic, &dbi) != ESP_OK) { Serial.println("[lcd] DBI io failed"); return false; }

#if PANEL_4B
  // Which controller: needs the panel out of reset, and decides the timing, so it comes before the DPI panel.
  panel_reset();
  bool st7703 = true;
  uint8_t id[3] = {0};
  if (esp_lcd_panel_io_rx_param(dbi, 0x04, id, 3) != ESP_OK) Serial.println("[lcd] 4B panel ID read failed: assuming ST7703");
  else if (!(id[0] == 0x38 && id[1] == 0x21 && id[2] == 0x1F)) {
    uint8_t jd[2] = {0};
    bool unlocked = tx(0xE0, 0x00) && tx(0xE1, 0x93) && tx(0xE2, 0x65) && tx(0xE3, 0xF8) && tx(0xE0, 0x01);
    bool read = unlocked && esp_lcd_panel_io_rx_param(dbi, 0x8D, &jd[0], 1) == ESP_OK && esp_lcd_panel_io_rx_param(dbi, 0x8E, &jd[1], 1) == ESP_OK;
    st7703 = !(read && jd[0] == 0x93 && jd[1] == 0x65);
    Serial.printf("[lcd] JD9365 page 1 ID %02X %02X%s\n", jd[0], jd[1], st7703 ? " (no match: assuming ST7703)" : "");
  }
  Serial.printf("[lcd] 4B panel ID %02X %02X %02X: %s\n", id[0], id[1], id[2], st7703 ? "ST7703" : "JD9365DA");
  panel_reset();                              // clean controller state after the probe's page writes
#else
  panel_power_ic();
#endif

  esp_lcd_dpi_panel_config_t pc; memset(&pc, 0, sizeof pc);
  pc.virtual_channel = 0;
  pc.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
  pc.pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565;
  pc.num_fbs = 1;
  pc.video_timing.h_size = W; pc.video_timing.v_size = H;
  auto timing = [&](float mhz, int hp, int hb, int hf, int vp, int vb, int vf) {   // sync pulse, back porch, front porch
    pc.dpi_clock_freq_mhz = mhz;
    pc.video_timing.hsync_pulse_width = hp; pc.video_timing.hsync_back_porch = hb; pc.video_timing.hsync_front_porch = hf;
    pc.video_timing.vsync_pulse_width = vp; pc.video_timing.vsync_back_porch = vb; pc.video_timing.vsync_front_porch = vf;
  };
#if PANEL_4B
  if (st7703) timing(38, 20, 50, 50, 4, 20, 20);
  else timing(240.0f / 7.0f, 24, 30, 30, 2, 16, 12);   // the P4 makes 240/7 MHz exactly (36 MHz breaks the porch maths)
#else
  timing(80, 20, 20, 40, 4, 12, 24);
#endif
  if (esp_lcd_new_panel_dpi(dsiBus, &pc, &dpi) != ESP_OK) { Serial.println("[lcd] DPI panel failed"); return false; }
  void* f = nullptr;
  if (esp_lcd_dpi_panel_get_frame_buffer(dpi, 1, &f) != ESP_OK || !f) { Serial.println("[lcd] no frame buffer"); return false; }
  fb = (uint16_t*)f;

  bool ok = true;
#if PANEL_4B
  uint8_t rid[3];
  esp_lcd_panel_io_rx_param(dbi, 0x04, rid, 3);                  // both drivers read the ID before their init
  if (st7703) {
    ok = tx(0x36, 0x00);                                          // MADCTL: RGB
    for (size_t i = 0; i + 3 <= sizeof ST7703_4B_INIT; ) {        // command, count, delay, parameters
      const uint8_t* c = ST7703_4B_INIT + i;
      ok = esp_lcd_panel_io_tx_param(dbi, c[0], c[1] ? c + 3 : nullptr, c[1]) == ESP_OK && ok;
      if (c[2]) delay(c[2]);
      i += 3 + c[1];
    }
  } else {
    ok = tx(0xE0, 0x00) && tx(0x36, 0x00) && tx(0x3A, 0x55) && tx(0x80, 0x01);   // page 0, MADCTL, COLMOD, 2 lanes
    for (auto& c : JD9365_4B_INIT) { ok = tx(c[0], c[1]) && ok; if (c[2]) delay(c[2]); }
  }
#else
  panel_reset();
  uint8_t id[3] = {0};
  if (esp_lcd_panel_io_rx_param(dbi, 0x04, id, 3) == ESP_OK) Serial.printf("[lcd] JD9365 ID %02X %02X %02X\n", id[0], id[1], id[2]);
  else Serial.println("[lcd] panel ID read failed (continuing)");
  ok = tx(0xE0, 0x00) && tx(0x36, 0x00) && tx(0x3A, 0x55) && tx(0x80, 0x01);   // page 0, MADCTL, COLMOD, 2 lanes
  for (auto& c : JD9365_3IN4_INIT) { ok = tx(c[0], c[1]) && ok; if (c[2]) delay(c[2]); }
#endif
  if (!ok) Serial.println("[lcd] some panel init commands failed");

  memset(fb, 0, FB_BYTES);                    // black before the stream starts
  esp_cache_msync(fb, FB_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
  if (esp_lcd_panel_init(dpi) != ESP_OK) { Serial.println("[lcd] DPI start failed"); return false; }

  ppa_client_config_t pcc; memset(&pcc, 0, sizeof pcc);
  pcc.oper_type = PPA_OPERATION_SRM; pcc.max_pending_trans_num = 1;
  if (ppa_register_client(&pcc, &ppa) != ESP_OK) { ppa = nullptr; Serial.println("[lcd] PPA unavailable: CPU copies"); }
  else {
    ppa_event_callbacks_t cbs; memset(&cbs, 0, sizeof cbs);
    cbs.on_trans_done = [](ppa_client_handle_t, ppa_event_data_t*, void* u) -> bool {
      auto* job = (void**)u; ((void (*)(void*))job[0])(job[1]); return false; };
    ppa_client_register_event_callbacks(ppa, &cbs);
  }
  Serial.printf("[lcd] %dx%d MIPI-DSI up, rotation %d\n", W, H, DISPLAY_ROTATION);
  return true;
}

void display_backlight(int percent) {
  percent = constrain(percent, 0, 100);
  ledcWrite(PIN_LCD_BL, (uint32_t)(1023 * percent / 100));
}

void display_blit(int x1, int y1, int x2, int y2, const void* px, int rot, void (*done)(void*), void* arg) {
  int w = x2 - x1 + 1, h = y2 - y1 + 1;              // the target block on the panel
  if (!fb || w <= 0 || h <= 0) { done(arg); return; }
  bool quarter = rot == 90 || rot == 270;
  int sw = quarter ? h : w, sh = quarter ? w : h;     // the source block as LVGL rendered it
  if (ppa) {
    static void* job[2];                     // one transaction at a time (LVGL waits for done before the next flush)
    job[0] = (void*)done; job[1] = arg;
    ppa_srm_oper_config_t o; memset(&o, 0, sizeof o);
    o.in.buffer = px; o.in.pic_w = sw; o.in.pic_h = sh; o.in.block_w = sw; o.in.block_h = sh;
    o.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    o.out.buffer = fb; o.out.buffer_size = FB_BYTES; o.out.pic_w = W; o.out.pic_h = H;
    o.out.block_offset_x = x1; o.out.block_offset_y = y1; o.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    o.rotation_angle = rot == 90  ? PPA_SRM_ROTATION_ANGLE_90                  // counter-clockwise, as LVGL's
                     : rot == 180 ? PPA_SRM_ROTATION_ANGLE_180
                     : rot == 270 ? PPA_SRM_ROTATION_ANGLE_270 : PPA_SRM_ROTATION_ANGLE_0;
    o.scale_x = 1.0f; o.scale_y = 1.0f;
    o.mode = PPA_TRANS_MODE_NON_BLOCKING; o.user_data = job;
    if (ppa_do_scale_rotate_mirror(ppa, &o) == ESP_OK) return;
    static uint32_t fails = 0;
    if (fails++ % 100 == 0) Serial.printf("[lcd] PPA copy failed (%lu), CPU fallback\n", (unsigned long)fails);
  }
  // CPU copy. The frame buffer is cache-line aligned, but a row is not always whole cache lines (1600 bytes on the
  // 3.4C, 1440 on the 4B), so the synced range is widened to 64-byte boundaries (the buffer size is a multiple of 64).
  const uint16_t* s = (const uint16_t*)px;
  if (rot == 0) {
    for (int r = 0; r < h; r++) memcpy(fb + (size_t)(y1 + r) * W + x1, s + (size_t)r * w, w * 2);
  } else if (rot == 180) {
    for (int r = 0; r < h; r++) {
      uint16_t* d = fb + (size_t)(y1 + r) * W + x1;
      const uint16_t* sr = s + (size_t)(h - 1 - r) * w + (w - 1);
      for (int c = 0; c < w; c++) d[c] = *sr--;
    }
  } else {                                           // source pixel (c, r) of the sw x sh block
    for (int r = 0; r < sh; r++)
      for (int c = 0; c < sw; c++) {
        int dx = rot == 90 ? r : sh - 1 - r, dy = rot == 90 ? sw - 1 - c : c;
        fb[(size_t)(y1 + dy) * W + x1 + dx] = s[(size_t)r * sw + c];
      }
  }
  uintptr_t a = (uintptr_t)(fb + (size_t)y1 * W) & ~(uintptr_t)63;
  uintptr_t e = ((uintptr_t)(fb + (size_t)(y1 + h) * W) + 63) & ~(uintptr_t)63;
  esp_cache_msync((void*)a, e - a, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
  done(arg);
}

#endif  // DISPLAY_JD9365_DSI
