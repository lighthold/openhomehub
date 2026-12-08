// CH32V003 I/O expander of the Waveshare ESP32-S3-CAM board, on Arduino Wire (the bus board_init() starts).
// Own code. The register use is what Waveshare publishes for the chip's firmware: its ESP-IDF component
// waveshare/custom_io_expander_ch32v003 2.0.0 and io_extension.cpp of the board's Arduino examples
// (https://github.com/waveshareteam/ESP32-S3-CAM-OVxxxx): one register byte, then the value.
//   0x02 direction, one bit per pin, 1 = output      0x03 output levels
//   0x04 input levels (read)                         0x05 PWM duty, 0..255
//   0x06 ADC, two bytes, low first (read)
// The firmware keeps its own copy of the output byte: the chip is written whole and never read back.
#include "config.h"
#if IO_EXPANDER_CH32V003
#include "io_expander.h"
#include <Arduino.h>
#include <Wire.h>

static const uint8_t ADDR = 0x24;
static const uint8_t REG_DIRECTION = 0x02, REG_OUTPUT = 0x03, REG_PWM = 0x05;
static const uint8_t OUTPUTS = (1 << EXIO_TP_RST) | (1 << EXIO_LCD_RST) | (1 << EXIO_CAM_PWDN) | (1 << EXIO_PA_EN);
static uint8_t levels = 0;
static bool found = false;

static bool wr(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool expander_init() {
  levels = 0;                                    // resets held, amplifier off, camera on
  found = wr(REG_OUTPUT, levels) && wr(REG_DIRECTION, OUTPUTS);
  if (!found) Serial.println("[board] no I/O expander at 0x24: no display reset, backlight or amplifier");
  return found;
}

bool expander_found() { return found; }

bool expander_write(uint8_t pin, bool high) {
  if (!found || pin > 7) return false;
  uint8_t next = high ? levels | (1 << pin) : levels & ~(1 << pin);
  if (!wr(REG_OUTPUT, next)) return false;
  levels = next;
  return true;
}

bool expander_pwm(uint8_t duty) { return found && wr(REG_PWM, duty); }

#endif  // IO_EXPANDER_CH32V003
