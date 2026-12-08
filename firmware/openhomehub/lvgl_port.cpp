// LVGL 9.3 port for the 3.4C: PARTIAL rendering into two 800x40 strip buffers in PSRAM (LVGL_STRIPS_INTERNAL 1 puts
// them in internal RAM instead: faster to render into, but that RAM is what Wi-Fi, TLS and esp-sr need later); each strip goes to the panel's frame buffer through display_blit() (PPA 2D DMA, rotated there for
// DISPLAY_ROTATION 90, 180 or 270, so the CPU never rotates pixels). LVGL maps touch points for the rotation itself
// (lv_indev.c indev_pointer_proc). The handler task runs on core 0 every 10 ms under a recursive mutex.
// The minis (ESP32-S3, 360 or 240 px SPI panel) set LVGL_STRIP_LINES 20 and LVGL_STRIPS_INTERNAL 1 in board_s3_cam.h:
// SPI DMA reads internal RAM directly, and two strips cost 29 KB at 360 px. display_s3.cpp swaps (and turns) the strip.
#include "lvgl_port.h"
#include "display.h"
#include "touch.h"
#include "config.h"
#include "lv_conf.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "indev/lv_indev_private.h"       // gesture thresholds have no setter in LVGL 9.3

#ifdef LVGL_STRIP_LINES
static const int STRIP_LINES = LVGL_STRIP_LINES;
#else
static const int STRIP_LINES = 40;
#endif
static StaticSemaphore_t mutexBuf;
static SemaphoreHandle_t mutex;
static lv_display_t* disp;
// OpenMono bitmap fonts for this board (ui_fonts.c), in UiFont order.
static const lv_font_t* const fonts[FONT_COUNT] = { &ui_font_small, &ui_font_medium, &ui_font_clock };

bool lvgl_port_lock(uint32_t timeout_ms) {
  if (!mutex) return false;
  if (xSemaphoreTakeRecursive(mutex, timeout_ms ? pdMS_TO_TICKS(timeout_ms) : portMAX_DELAY) == pdTRUE) return true;
  Serial.println("[lvgl] lock timeout");
  return false;
}
void lvgl_port_unlock(void) { if (mutex) xSemaphoreGiveRecursive(mutex); }

static void flush_done(void* d) { lv_display_flush_ready((lv_display_t*)d); }   // may run in the PPA interrupt
static void flush_cb(lv_display_t* d, const lv_area_t* area, uint8_t* px) {
  lv_area_t a = *area;
  lv_display_rotation_t r = lv_display_get_rotation(d);
  int deg = r == LV_DISPLAY_ROTATION_90 ? 90 : r == LV_DISPLAY_ROTATION_180 ? 180 : r == LV_DISPLAY_ROTATION_270 ? 270 : 0;
  if (deg) lv_display_rotate_area(d, &a);     // logical strip -> where it lands on the panel; the PPA turns the pixels
  display_blit(a.x1, a.y1, a.x2, a.y2, px, deg, flush_done, d);
}

static void touch_cb(lv_indev_t*, lv_indev_data_t* data) {
  uint16_t x, y;
  if (touch_read(x, y)) { data->point.x = x; data->point.y = y; data->state = LV_INDEV_STATE_PRESSED; }
  else data->state = LV_INDEV_STATE_RELEASED; // includes a failed read: never a stale press
}

static uint32_t tick_cb(void) { return millis(); }

static void lvgl_task(void*) {
  for (;;) {
    lvgl_port_lock(0);
    lv_timer_handler();
    lvgl_port_unlock();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

const lv_font_t* ui_font(UiFont f) { return fonts[f]; }

void lvgl_port_init() {
  mutex = xSemaphoreCreateRecursiveMutexStatic(&mutexBuf);
  lv_init();
  lv_tick_set_cb(tick_cb);

  disp = lv_display_create(SCREEN_W, SCREEN_H);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  size_t bytes = (size_t)SCREEN_W * STRIP_LINES * 2;
#ifndef LVGL_STRIPS_INTERNAL
#define LVGL_STRIPS_INTERNAL 0
#endif
  void *b1 = nullptr, *b2 = nullptr;
#if LVGL_STRIPS_INTERNAL
  b1 = heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  b2 = heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
#endif
  bool internal = b1 && b2;
  if (!internal) {                           // the PPA reads PSRAM directly; the 64-byte alignment keeps cache sync clean
    if (b1) heap_caps_free(b1);
    if (b2) heap_caps_free(b2);
    b1 = heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    b2 = heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  lv_display_set_buffers(disp, b1, b2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush_cb);
  // LVGL turns the picture counter-clockwise on the panel by this much (90: the picture's top on the panel's left
  // edge, 270: on its right edge). 90 and 270 need the P4's PPA and a square panel (the logical size stays the same).
#if DISPLAY_ROTATION == 180
  lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_180);
#elif (DISPLAY_ROTATION == 90 || DISPLAY_ROTATION == 270) && CHIP_P4 && SCREEN_W == SCREEN_H
  lv_display_set_rotation(disp, DISPLAY_ROTATION == 90 ? LV_DISPLAY_ROTATION_90 : LV_DISPLAY_ROTATION_270);
#elif DISPLAY_ROTATION != 0
#error "DISPLAY_ROTATION must be 0 or 180 (90 and 270 only on the P4 boards with a square panel)"
#endif

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touch_cb);
  lv_indev_set_display(indev, disp);
  // LVGL's defaults (gesture 50 px travel, 3 px per read, scroll 10 px) were tuned for small screens; scale them to
  // the 800 px panel so a swipe needs the same finger travel as on the 360 px 1.85C.
  lv_indev_set_scroll_limit(indev, (uint8_t)(10 * UI_SCALE));
  indev->gesture_limit = (uint8_t)(50 * UI_SCALE);
  indev->gesture_min_velocity = (uint8_t)(3 * UI_SCALE);

  Serial.printf("[lvgl] %dx%d, strips %d lines in %s, fonts OpenMono %d/%d/%d px\n", SCREEN_W, SCREEN_H, STRIP_LINES,
                internal ? "internal RAM" : "PSRAM", (int)ui_font_small.line_height, (int)ui_font_medium.line_height,
                (int)ui_font_clock.line_height);

  xTaskCreatePinnedToCore(lvgl_task, "lvgl", 16384, nullptr, 4, nullptr, 0);
}
