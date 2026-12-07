// Still camera on the P4 boards (orb: ESP32-P4-WIFI6-Touch-LCD-3.4C, cube: -4B): a MIPI-CSI sensor (an SC2336 on both;
// an OV5647 such as the Arducam B0066 works too, CAMERA_SCCB_ADDR only sets the expected one)
// through Espressif's esp_video (V4L2 device /dev/video0, its ISP turning RAW Bayer into RGB565) and the P4's hardware
// JPEG encoder (driver/jpeg_encode.h). Both ship in arduino-esp32 3.3.13 (esp_video 2.6.0, esp_cam_sensor 2.7.0).
//
// One picture per request, nothing streamed or kept: the sensor streams only inside camera_capture_jpeg() (long enough
// for auto exposure and white balance to settle), the RGB565 frame is scaled by the PPA to a longest side of about
// 1024 px, encoded, and the JPEG is handed to the caller, who frees it with camera_release().
//
// Shared I2C: the sensor's SCCB sits on the same pins as touch, the codecs (and the 3.4C's panel power IC), GPIO7/8,
// which Arduino Wire (I2C port 0, ESP-IDF i2c_master driver in this core) already owns. esp_video therefore gets
// Wire's bus handle (init_sccb = false) instead of opening the port itself, which would detach Wire through the
// peripheral manager. The i2c_master driver serialises transactions per bus, so camera and Wire traffic cannot
// interleave. Before esp_video probes anything, the two sensor addresses are checked with a plain Wire probe: with no
// camera fitted camera_init() fails right there, and esp_video's auto-detection (which writes register addresses to
// every sensor address it knows) never runs on the bus.
// The MIPI PHY supply (LDO channel 3, 2.5 V) is shared with the display, which already holds it (dont_init_ldo).
//
// Sources: Waveshare ESP32-P4-WIFI6-Touch-LCD-4B examples/arduino/examples/06_Camera_Preview (OV5647, RGB565 from the
// ISP, SCCB on GPIO7/8), waveshare_boards v0.3.1 board_devices.yaml (camera: csi, dont_init_ldo, shared i2c_master),
// arduino-esp32 3.3.13 libraries/ESP_Video (esp_video_init_with_flags, V4L2 buffer handling).
#include "config.h"
#if HAS_CAMERA && defined(CHIP_P4)
#include "camera.h"
#ifndef CAMERA_ROTATE_180
#define CAMERA_ROTATE_180 0   // board_*.h sets 1 where the sensor is mounted upside down
#endif
#include <Arduino.h>
#include <Wire.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include "esp_video_init.h"
#include "esp_video_device.h"
#include "esp_video_ioctl.h"
#include "linux/videodev2.h"
#include "driver/jpeg_encode.h"
#include "driver/ppa.h"
#include "driver/i2c_master.h"

static const int BUFS = 2;
static const int LONG_SIDE = 1024;             // target longest side of the JPEG
static const uint32_t SETTLE_MS = 700;         // frames dropped while auto exposure / white balance settle
static const int SETTLE_MIN_FRAMES = 6;
static const int QUALITY = 80;
static const size_t JPEG_MAX = 900 * 1024;     // the relay takes WebSocket messages up to 2 MiB (relay/src/server.ts)

static bool ready = false;
static int fd = -1;
static uint8_t* bufPtr[BUFS];
static size_t bufLen[BUFS];
static uint32_t camW, camH;                    // ISP output (RGB565)
static uint32_t outW, outH, inBlkW, inBlkH;    // scaled picture and the centred input block that maps onto it exactly
static float scale = 1;
static jpeg_encoder_handle_t jpeg;
static ppa_client_handle_t ppa;
static uint8_t* rgb;                           // scaled RGB565 picture (JPEG input, DMA aligned)
static size_t rgbCap;

static bool probe(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }

// Picks the sensor mode whose longest side is closest to LONG_SIDE without going below it (else the largest), so the
// PPA only ever shrinks. Keeps the driver default if anything about the list looks odd.
static void pick_sensor_mode() {
  esp_cam_sensor_format_t best; bool have = false; int bestScore = 1 << 30;
  for (uint32_t i = 0; i < 32; i++) {
    struct v4l2_sensor_format_enum e; memset(&e, 0, sizeof e); e.index = i;
    if (ioctl(fd, VIDIOC_ENUM_SENSOR_FMT, &e) != 0) break;
    const esp_cam_sensor_format_t& f = e.format;
    if (f.port != ESP_CAM_SENSOR_MIPI_CSI || !f.width || !f.height) continue;
    if (f.format != ESP_CAM_SENSOR_PIXFORMAT_RAW8 && f.format != ESP_CAM_SENSOR_PIXFORMAT_RAW10) continue;   // the ISP's input
    int side = max(f.width, f.height);
    int score = side >= LONG_SIDE ? side - LONG_SIDE : 100000 - side;   // smallest mode >= 1024 wins, else the largest
    Serial.printf("[cam] mode %lu: %s %ux%u %u fps\n", (unsigned long)i, f.name ? f.name : "?", f.width, f.height, f.fps);
    if (score < bestScore) { bestScore = score; best = f; have = true; }
  }
  if (!have) return;
  if (ioctl(fd, VIDIOC_S_SENSOR_FMT, &best) == 0) Serial.printf("[cam] using %ux%u\n", best.width, best.height);
  else Serial.println("[cam] mode change refused, keeping the default");
}

// Scale factor in 1/16 steps (what the PPA does exactly) and an input block whose scaled size is a whole multiple of 16
// in both directions (whole JPEG MCUs, no padding).
static void plan_scale() {
  int k = 16;                                            // scale = k / 16
  uint32_t side = max(camW, camH);
  while (k > 4 && side * k / 16 > (uint32_t)LONG_SIDE + LONG_SIDE / 8) k--;
  scale = k / 16.0f;
  auto fit = [&](uint32_t in) { uint32_t b = in; while (b > 16 && (b * k) % 256) b--; return b; };   // b*k/16 % 16 == 0
  inBlkW = fit(camW); inBlkH = fit(camH);
  outW = inBlkW * k / 16; outH = inBlkH * k / 16;
}

bool camera_init() {
  if (ready) return true;
  // The board's expected sensor (CAMERA_SCCB_ADDR: SC2336 on both) first; the other one is accepted too.
  const uint8_t other = CAMERA_SCCB_ADDR == 0x30 ? 0x36 : 0x30;
  uint8_t addr = probe(CAMERA_SCCB_ADDR) ? CAMERA_SCCB_ADDR : probe(other) ? other : 0;
  if (!addr) { Serial.println("[cam] no camera sensor at 0x30 (SC2336) or 0x36 (OV5647)"); return false; }
  const char* sensor = addr == 0x30 ? "SC2336" : "OV5647";
  if (addr != CAMERA_SCCB_ADDR) Serial.printf("[cam] found an %s, not the %s this board expects; using it\n", sensor, CAMERA_SCCB_ADDR == 0x30 ? "SC2336" : "OV5647");
  void* bus = i2cBusHandle(0);                           // Wire = I2C port 0 (board_init)
  if (!bus) { Serial.println("[cam] Wire bus not started"); return false; }

  esp_video_init_csi_config_t csi; memset(&csi, 0, sizeof csi);
  csi.sccb_config.init_sccb = false;
  csi.sccb_config.i2c_handle = (i2c_master_bus_handle_t)bus;
  csi.sccb_config.freq = I2C_FREQ_HZ;
  csi.reset_pin = GPIO_NUM_NC; csi.pwdn_pin = GPIO_NUM_NC;
  csi.dont_init_ldo = true;                              // display_init() holds LDO 3 (VDD_MIPI_DPHY, shared with CSI)
  esp_video_init_config_t vc; memset(&vc, 0, sizeof vc);
  vc.csi = &csi;
  esp_err_t err = esp_video_init_with_flags(&vc, ESP_VIDEO_INIT_FLAGS_MIPI_CSI | ESP_VIDEO_INIT_FLAGS_ISP);
  if (err != ESP_OK) { Serial.printf("[cam] esp_video init failed: %s\n", esp_err_to_name(err)); return false; }

  fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDWR);
  if (fd < 0) { Serial.println("[cam] cannot open " ESP_VIDEO_MIPI_CSI_DEVICE_NAME); goto fail; }
  pick_sensor_mode();
  {
    struct v4l2_format f; memset(&f, 0, sizeof f);
    f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd, VIDIOC_G_FMT, &f) != 0) { Serial.println("[cam] G_FMT failed"); goto fail; }
    f.fmt.pix.pixelformat = V4L2_PIX_FMT_RGB565;
    if (ioctl(fd, VIDIOC_S_FMT, &f) != 0 || f.fmt.pix.pixelformat != V4L2_PIX_FMT_RGB565) { Serial.println("[cam] RGB565 refused"); goto fail; }
    camW = f.fmt.pix.width; camH = f.fmt.pix.height;
    struct timeval tv = { 2, 0 };                        // a stalled stream must never hang the caller
    ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &tv);

    struct v4l2_requestbuffers req; memset(&req, 0, sizeof req);
    req.count = BUFS; req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; req.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_REQBUFS, &req) != 0) { Serial.println("[cam] REQBUFS failed"); goto fail; }
    for (int i = 0; i < BUFS; i++) {
      struct v4l2_buffer b; memset(&b, 0, sizeof b);
      b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory = V4L2_MEMORY_MMAP; b.index = i;
      if (ioctl(fd, VIDIOC_QUERYBUF, &b) != 0) { Serial.println("[cam] QUERYBUF failed"); goto fail; }
      void* p = mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.offset);
      if (p == MAP_FAILED) { Serial.println("[cam] mmap failed"); goto fail; }
      bufPtr[i] = (uint8_t*)p; bufLen[i] = b.length;
    }
  }
  plan_scale();
  {
    jpeg_encode_engine_cfg_t ec; memset(&ec, 0, sizeof ec);
    ec.timeout_ms = 2000;
    if (jpeg_new_encoder_engine(&ec, &jpeg) != ESP_OK) { Serial.println("[cam] JPEG encoder unavailable"); jpeg = nullptr; goto fail; }
    ppa_client_config_t pc; memset(&pc, 0, sizeof pc);
    pc.oper_type = PPA_OPERATION_SRM; pc.max_pending_trans_num = 1;
    if (ppa_register_client(&pc, &ppa) != ESP_OK) { Serial.println("[cam] PPA unavailable"); ppa = nullptr; goto fail; }
    jpeg_encode_memory_alloc_cfg_t mc = { JPEG_ENC_ALLOC_INPUT_BUFFER };
    rgb = (uint8_t*)jpeg_alloc_encoder_mem((size_t)outW * outH * 2, &mc, &rgbCap);
    if (!rgb) { Serial.println("[cam] no memory for the picture"); goto fail; }
  }
  ready = true;
  Serial.printf("[cam] %s ready: %lux%lu RGB565, JPEG %lux%lu (scale %.3f)\n", sensor,
                (unsigned long)camW, (unsigned long)camH, (unsigned long)outW, (unsigned long)outH, scale);
  return true;

fail:
  for (int i = 0; i < BUFS; i++) if (bufPtr[i]) { munmap(bufPtr[i], bufLen[i]); bufPtr[i] = nullptr; }
  if (fd >= 0) { close(fd); fd = -1; }
  if (jpeg) { jpeg_del_encoder_engine(jpeg); jpeg = nullptr; }
  if (ppa) { ppa_unregister_client(ppa); ppa = nullptr; }
  if (rgb) { free(rgb); rgb = nullptr; }
  esp_video_deinit_with_flags(ESP_VIDEO_INIT_FLAGS_MIPI_CSI | ESP_VIDEO_INIT_FLAGS_ISP);
  return false;
}

bool camera_ready() { return ready; }

static bool queue(int i) {
  struct v4l2_buffer b; memset(&b, 0, sizeof b);
  b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory = V4L2_MEMORY_MMAP; b.index = i;
  return ioctl(fd, VIDIOC_QBUF, &b) == 0;
}

bool camera_capture_jpeg(uint8_t** out, size_t* len) {
  *out = nullptr; *len = 0;
  if (!ready) return false;
  uint32_t t0 = millis();
  for (int i = 0; i < BUFS; i++) if (!queue(i)) { Serial.println("[cam] QBUF failed"); return false; }
  int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
  if (ioctl(fd, VIDIOC_STREAMON, &type) != 0) { Serial.println("[cam] STREAMON failed"); return false; }

  bool got = false; int frames = 0;
  for (;;) {                                             // let 3A settle, then keep one frame
    struct v4l2_buffer b; memset(&b, 0, sizeof b);
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_DQBUF, &b) != 0 || b.index >= (uint32_t)BUFS) { Serial.println("[cam] no frame"); break; }
    frames++;
    if (frames < SETTLE_MIN_FRAMES || millis() - t0 < SETTLE_MS) { queue(b.index); continue; }
    ppa_srm_oper_config_t o; memset(&o, 0, sizeof o);
    o.in.buffer = bufPtr[b.index]; o.in.pic_w = camW; o.in.pic_h = camH;
    o.in.block_w = inBlkW; o.in.block_h = inBlkH;
    o.in.block_offset_x = (camW - inBlkW) / 2; o.in.block_offset_y = (camH - inBlkH) / 2;
    o.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    o.out.buffer = rgb; o.out.buffer_size = rgbCap; o.out.pic_w = outW; o.out.pic_h = outH;
    o.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    o.rotation_angle = CAMERA_ROTATE_180 ? PPA_SRM_ROTATION_ANGLE_180 : PPA_SRM_ROTATION_ANGLE_0; o.scale_x = scale; o.scale_y = scale;
    o.mode = PPA_TRANS_MODE_BLOCKING;
    got = ppa_do_scale_rotate_mirror(ppa, &o) == ESP_OK;
    if (!got) Serial.println("[cam] PPA scale failed");
    break;
  }
  ioctl(fd, VIDIOC_STREAMOFF, &type);                    // also hands back every queued buffer
  if (!got) return false;

  jpeg_encode_memory_alloc_cfg_t mc = { JPEG_ENC_ALLOC_OUTPUT_BUFFER };
  size_t cap = 0;
  uint8_t* j = (uint8_t*)jpeg_alloc_encoder_mem(JPEG_MAX, &mc, &cap);
  if (!j) { Serial.println("[cam] no memory for the JPEG"); return false; }
  jpeg_encode_cfg_t ec; memset(&ec, 0, sizeof ec);
  ec.width = outW; ec.height = outH;
  ec.src_type = JPEG_ENCODE_IN_FORMAT_RGB565; ec.sub_sample = JPEG_DOWN_SAMPLING_YUV420;
  uint32_t n = 0;
  for (int q : {QUALITY, 55}) {                          // a busy scene can exceed the cap at 80
    ec.image_quality = q;
    if (jpeg_encoder_process(jpeg, &ec, rgb, (uint32_t)outW * outH * 2, j, cap, &n) == ESP_OK && n) break;
    n = 0;
  }
  if (!n) { Serial.println("[cam] JPEG encode failed"); free(j); return false; }
  *out = j; *len = n;
  Serial.printf("[cam] %lux%lu JPEG, %u bytes, %d frames, %lu ms\n", (unsigned long)outW, (unsigned long)outH,
                (unsigned)n, frames, (unsigned long)(millis() - t0));
  return true;
}

void camera_release(uint8_t* jpegBuf) { free(jpegBuf); }

#endif  // HAS_CAMERA && CHIP_P4
