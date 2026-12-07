#pragma once
// Small helpers shared by the UI files (ui.cpp, ui_agent.cpp).
#include <math.h>
#include <stdint.h>
#include "config.h"
#include "lvgl_port.h"

// Holds the LVGL lock for one scope; every public UI call that touches objects takes it.
class UiLock {
 public:
  UiLock() { lvgl_port_lock(0); }
  ~UiLock() { lvgl_port_unlock(); }
  UiLock(const UiLock&) = delete;
  UiLock& operator=(const UiLock&) = delete;
};

// Layouts are written for a 360-unit screen; this gives the panel pixels for a length in those units.
static inline int32_t ui_px(float units) { return (int32_t)lroundf(units * UI_SCALE); }

// true once `deadline` has passed; correct across the 49.7-day millis() wrap.
static inline bool ui_after(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) > 0; }
