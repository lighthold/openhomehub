#pragma once
// The Waveshare ESP32-S3-CAM board's I/O expander: a CH32V003 microcontroller on the I2C bus (address 0x24) that
// drives eight pins, one PWM output (the display's backlight) and reads the battery voltage. Only on boards that
// define IO_EXPANDER_CH32V003 (board_s3_cam.h).
#include <stdint.h>
#include <stdbool.h>

bool expander_init();                          // finds the chip; the driven pins become outputs: resets held, amplifier
                                               // off, camera powered down
bool expander_reassert();                      // writes direction, outputs and PWM again from the firmware's copy
bool expander_write(uint8_t pin, bool high);   // one of EXIO0..EXIO7
bool expander_pwm(uint8_t value);              // 0..255 on the PWM output
bool expander_found();
