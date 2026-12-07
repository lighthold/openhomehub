// GT9271 touch over the GT911 register protocol, on Arduino Wire (shared with the codecs and the panel power IC).
// Like Waveshare's own Arduino driver for this board (examples/arduino/libraries/displays/gt911.cpp, README "Touch
// behavior"): probe 0x5D then 0x14, poll the status register, no interrupt and no reset-time address strapping (INT
// only reaches test point TP2). Only if neither address answers is the reset line (GPIO23 via R62) pulsed once.
// Status 0x814E: bit 7 = new report, bits 0-3 = points; point 1 at 0x814F (track id, x lo/hi, y lo/hi); the host
// writes 0 to 0x814E after each report. Panel resolution from the config block (0x8048: x max, 0x804A: y max).
#include "config.h"
#if TOUCH_GT911   // this board uses it (config.h / board_*.h)
#include "touch.h"
#include "config.h"
#include <Arduino.h>
#include <Wire.h>

static uint8_t addr = 0;
static uint16_t xMax = SCREEN_W, yMax = SCREEN_H;
static bool down = false;
static uint16_t lastX, lastY;
static uint32_t lastReport;

static bool rd(uint16_t reg, uint8_t* b, size_t n) {
  Wire.beginTransmission(addr); Wire.write(reg >> 8); Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;           // repeated start
  if (Wire.requestFrom(addr, (size_t)n) != n) return false;
  for (size_t i = 0; i < n; i++) b[i] = Wire.read();
  return true;
}
static bool wr(uint16_t reg, uint8_t v) {
  Wire.beginTransmission(addr); Wire.write(reg >> 8); Wire.write(reg & 0xFF); Wire.write(v);
  return Wire.endTransmission() == 0;
}
static uint8_t probe() {
  for (uint8_t a : {0x5D, 0x14}) { Wire.beginTransmission(a); if (Wire.endTransmission() == 0) return a; }
  return 0;
}

bool touch_init() {
  addr = probe();
  if (!addr) {                                // controller asleep or stuck: one hardware reset, INT left alone
    pinMode(PIN_TP_RST, OUTPUT); digitalWrite(PIN_TP_RST, LOW); delay(10);
    digitalWrite(PIN_TP_RST, HIGH); delay(80);   // stays driven high (reset released) from here on
    addr = probe();
  }
  if (!addr) { Serial.println("[touch] GT9271 not found at 0x5D/0x14"); return false; }
  uint8_t id[4] = {0}, cfg[4] = {0};
  rd(0x8140, id, 4);
  if (rd(0x8048, cfg, 4)) {
    uint16_t xm = cfg[0] | cfg[1] << 8, ym = cfg[2] | cfg[3] << 8;
    if (xm >= 100 && xm <= 4096 && ym >= 100 && ym <= 4096) { xMax = xm; yMax = ym; }
  }
  wr(0x814E, 0);
  Serial.printf("[touch] GT%c%c%c%c at 0x%02X, %ux%u\n", id[0] ? id[0] : '?', id[1] ? id[1] : '?', id[2] ? id[2] : '?',
                id[3] ? id[3] : ' ', addr, xMax, yMax);
  return true;
}

bool touch_read(uint16_t& x, uint16_t& y) {
  if (!addr) return false;
  uint8_t b[6];
  if (!rd(0x814E, b, sizeof b)) { down = false; return false; }   // bus error: report no touch
  if (!(b[0] & 0x80)) {
    // No new report yet. The controller reports at ~100 Hz while a finger is down, so keep a press alive briefly
    // between reports instead of flickering press/release (which would read as extra taps).
    if (down && millis() - lastReport < 60) { x = lastX; y = lastY; return true; }
    down = false; return false;
  }
  uint8_t n = b[0] & 0x0F;
  wr(0x814E, 0);
  if (n == 0 || n > 10) { down = false; return false; }
  uint32_t rx = b[2] | b[3] << 8, ry = b[4] | b[5] << 8;
  if (xMax != SCREEN_W) rx = rx * SCREEN_W / xMax;
  if (yMax != SCREEN_H) ry = ry * SCREEN_H / yMax;
  if (rx >= SCREEN_W) rx = SCREEN_W - 1;
  if (ry >= SCREEN_H) ry = SCREEN_H - 1;
  lastX = x = rx; lastY = y = ry; lastReport = millis(); down = true;
  return true;
}

#endif  // TOUCH_GT911
