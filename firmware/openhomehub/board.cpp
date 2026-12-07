#include "board.h"
#include "config.h"
#include "display.h"
#include "touch.h"
#include <Wire.h>

static String g_i2c_found;   // " 0x18 0x40 ..." from the boot scan

// Probes every 7-bit address once. On the P4 boards expect the touch controller (0x14 or 0x5D), the ES8311 (0x18),
// the ES7210 (0x40) and the IO expander (0x45).
static void scan_i2c() {
  for (uint8_t addr = 0x01; addr < 0x7F; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) continue;
    char hex[8];
    snprintf(hex, sizeof hex, " 0x%02X", addr);
    g_i2c_found += hex;
  }
  Serial.printf("[board] I2C devices:%s\n", g_i2c_found.length() ? g_i2c_found.c_str() : " none");
}

void board_init() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);
  scan_i2c();
  if (!display_init()) Serial.println("[board] the display did not start");
  touch_init();
  lvgl_port_init();
  display_backlight(BACKLIGHT_PERCENT);
}
