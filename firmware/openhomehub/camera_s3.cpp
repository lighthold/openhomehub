// Still camera of the minis: the OV5640 (or OV3660) on the XIAO ESP32-S3 Sense's DVP connector, through esp32-camera
// (esp_camera.h, shipped in the core's esp32s3 libraries). Pins from Seeed's wiki (xiao_esp32s3_camera_usage), in
// board_xiao_s3.h. The sensor's SCCB bus is I2C port 1 (CONFIG_SCCB_HARDWARE_I2C_PORT1, new I2C driver), so it does
// not collide with Arduino Wire (port 0, touch).
// The driver only runs for one capture: init, let auto exposure settle on a few frames, keep one JPEG (copied to
// PSRAM), deinit. Between pictures the sensor gets no clock, so it stays cool (Seeed warns the OV5640 runs hot when it
// streams) and the camera DMA buffers do not hold internal RAM that Wi-Fi, TLS and esp-sr need.
#include "config.h"
#if CHIP_S3 && HAS_CAMERA
#include "camera.h"
#include <Arduino.h>
#include "esp_camera.h"
#include "freertos/semphr.h"

static bool present = false;
static SemaphoreHandle_t lock = nullptr;
static const int SETTLE_FRAMES = 4;      // frames dropped after init so auto exposure / white balance can settle

static bool start() {
  camera_config_t c = {};
  c.pin_pwdn = -1; c.pin_reset = -1; c.pin_xclk = CAM_PIN_XCLK;
  c.pin_sccb_sda = CAM_PIN_SIOD; c.pin_sccb_scl = CAM_PIN_SIOC;
  c.pin_d7 = CAM_PIN_D7; c.pin_d6 = CAM_PIN_D6; c.pin_d5 = CAM_PIN_D5; c.pin_d4 = CAM_PIN_D4;
  c.pin_d3 = CAM_PIN_D3; c.pin_d2 = CAM_PIN_D2; c.pin_d1 = CAM_PIN_D1; c.pin_d0 = CAM_PIN_D0;
  c.pin_vsync = CAM_PIN_VSYNC; c.pin_href = CAM_PIN_HREF; c.pin_pclk = CAM_PIN_PCLK;
  c.xclk_freq_hz = 20000000;             // Seeed's examples for the Sense
  c.ledc_timer = LEDC_TIMER_3; c.ledc_channel = LEDC_CHANNEL_7;   // away from the backlight PWM (Arduino ledc starts at 0)
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_XGA;          // 1024 x 768: longest side about 1024 px
  c.jpeg_quality = 12;                   // 0-63, lower is better; ~12 is roughly quality 80
  c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  c.sccb_i2c_port = 1;
  return esp_camera_init(&c) == ESP_OK;
}

bool camera_init() {
  if (!lock) lock = xSemaphoreCreateMutex();
  if (!start()) { Serial.println("[camera] no camera on the DVP connector"); present = false; return false; }
  sensor_t* s = esp_camera_sensor_get();
  Serial.printf("[camera] sensor PID 0x%04X (OV5640 0x5640, OV3660 0x3660)\n", s ? s->id.PID : 0);
  esp_camera_deinit();
  present = true;
  return true;
}

bool camera_ready() { return present; }

bool camera_capture_jpeg(uint8_t** jpeg, size_t* len) {
  if (!jpeg || !len) return false;
  *jpeg = nullptr; *len = 0;
  if (!present || !lock || xSemaphoreTake(lock, pdMS_TO_TICKS(5000)) != pdTRUE) return false;
  bool ok = false;
  uint32_t t0 = millis();
  if (start()) {
    sensor_t* s = esp_camera_sensor_get();
    if (s && s->id.PID == 0x3660) s->set_vflip(s, 1);   // as the core's CameraWebServer example: the OV3660 is upside down
    for (int i = 0; i < SETTLE_FRAMES; i++) { camera_fb_t* f = esp_camera_fb_get(); if (f) esp_camera_fb_return(f); }
    camera_fb_t* fb = esp_camera_fb_get();
    if (fb && fb->format == PIXFORMAT_JPEG && fb->len) {
      uint8_t* copy = (uint8_t*)heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (copy) { memcpy(copy, fb->buf, fb->len); *jpeg = copy; *len = fb->len; ok = true; }
      Serial.printf("[camera] %ux%u JPEG, %u bytes in %lu ms\n", fb->width, fb->height, (unsigned)fb->len, (unsigned long)(millis() - t0));
    }
    if (fb) esp_camera_fb_return(fb);
    esp_camera_deinit();
  }
  if (!ok) Serial.println("[camera] capture failed");
  xSemaphoreGive(lock);
  return ok;
}

void camera_release(uint8_t* jpeg) { if (jpeg) heap_caps_free(jpeg); }

#endif  // CHIP_S3 && HAS_CAMERA
