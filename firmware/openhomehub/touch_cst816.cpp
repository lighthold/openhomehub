// CST816 capacitive touch (CST816S/T on the Waveshare 1.28inch Touch LCD, CST816D on the 1.54inch Touch LCD Module),
// I2C address 0x15, polled (TP_INT is not wired on the minis). Registers as in Waveshare's drivers for both modules
// (1.28: Touch_Driver.h of the Arduino demo; 1.54: cst816d.h): 0x02 finger count, 0x03-0x06 X high/low, Y high/low
// (12 bit, the top bits of 0x03 are the event), 0xA7 chip ID, 0xFE DisAutoSleep. Auto-sleep is switched off: asleep,
// the controller stops answering I2C until a finger wakes it, and without INT the first touch would be lost.
// Reset: TP_RST shares the GPIO with the panel reset, which display_init() has already pulsed.
#include "config.h"
#if TOUCH_CST816   // this board uses it (config.h / board_*.h)
#include "touch.h"
#include <Arduino.h>
#include <Wire.h>

static const uint8_t ADDR = 0x15;
static bool found = false;

static bool rd(uint8_t reg, uint8_t* b, size_t n) {
  Wire.beginTransmission(ADDR); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;           // repeated start
  if (Wire.requestFrom(ADDR, (size_t)n) != n) return false;
  for (size_t i = 0; i < n; i++) b[i] = Wire.read();
  return true;
}
static bool wr(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(ADDR); Wire.write(reg); Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool touch_init() {
#if PIN_TP_RST != PIN_LCD_RST
  pinMode(PIN_TP_RST, OUTPUT); digitalWrite(PIN_TP_RST, LOW); delay(10); digitalWrite(PIN_TP_RST, HIGH);
#endif
  delay(50);                                        // the controller answers ~50 ms after reset (Waveshare: 50-100 ms)
  uint8_t id[3] = {0};
  for (int i = 0; i < 5 && !found; i++) { found = rd(0xA7, id, 3); if (!found) delay(20); }
  if (!found) { Serial.println("[touch] CST816 not found at 0x15"); return false; }
  wr(0xFE, 0x01);                                   // DisAutoSleep
  Serial.printf("[touch] CST816 chip 0x%02X project 0x%02X fw 0x%02X\n", id[0], id[1], id[2]);
  return true;
}

bool touch_read(uint16_t& x, uint16_t& y) {
  if (!found) return false;
  uint8_t b[5];
  if (!rd(0x02, b, 5)) return false;
  if ((b[0] & 0x0F) == 0) return false;             // no finger
  if ((b[1] >> 6) == 1) return false;               // event "lift up": the finger is gone
  uint16_t rx = ((b[1] & 0x0F) << 8) | b[2], ry = ((b[3] & 0x0F) << 8) | b[4];
#if TOUCH_SWAP_XY
  { uint16_t t = rx; rx = ry; ry = t; }
#endif
#if TOUCH_MIRROR_X
  rx = SCREEN_W - 1 - min<uint16_t>(rx, SCREEN_W - 1);
#endif
#if TOUCH_MIRROR_Y
  ry = SCREEN_H - 1 - min<uint16_t>(ry, SCREEN_H - 1);
#endif
  x = min<uint16_t>(rx, SCREEN_W - 1); y = min<uint16_t>(ry, SCREEN_H - 1);
  return true;
}

#endif  // TOUCH_CST816
