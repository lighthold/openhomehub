#pragma once
// GT9271 touch (GT911 register protocol) on the shared I2C bus, polled: the board routes INT only to a test point.
#include <stdint.h>
#include <stdbool.h>

bool touch_init();                                  // finds the controller at 0x5D or 0x14 (pulses reset once if neither)
// One poll. Returns true and the first point (panel coordinates, 0..SCREEN_W-1) while a finger is down. Any I2C
// failure, a bad report or a controller that was never found returns false (= no touch).
bool touch_read(uint16_t& x, uint16_t& y);
