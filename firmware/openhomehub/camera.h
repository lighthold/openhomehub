#pragma once
// Still camera for "look at this" (HAS_CAMERA in board_*.h). One JPEG on request, nothing streamed or stored.
//   P4 boards (orb, cube): MIPI-CSI sensor (OV5647 / SC2336) through esp_video, JPEG from the P4's encoder (camera_p4.cpp).
//   XIAO ESP32-S3 Sense (orb-mini, cube-mini): OV5640 / OV3660 on the DVP port through esp32-camera (camera_s3.cpp).
// The screen shows a camera mark while a picture is taken (ui_camera_mark), so a capture is never silent.
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

bool camera_init();                                  // false if the board has no camera or none answers
bool camera_ready();
// Takes one picture (longest side about 1024 px, JPEG quality ~80). On success *jpeg points to a buffer the caller
// gives back with camera_release(); returns false and leaves *jpeg null on any failure.
bool camera_capture_jpeg(uint8_t** jpeg, size_t* len);
void camera_release(uint8_t* jpeg);
