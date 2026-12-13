#pragma once
// Cube: the square desk box. Board: Waveshare ESP32-P4-WIFI6-Touch-LCD-4B.
#define BOARD_NAME     "cube"
#define CHIP_P4        1
#define DISPLAY_JD9365_DSI 1  // display_p4.cpp (the 4B panel is a JD9365DA or an ST7703: probed at init, see PANEL_4B)
#define PANEL_4B       1      // display_p4.cpp: 720x720 4B panel, controller read from the DCS ID
#define TOUCH_GT911    1      // touch_gt911.cpp
#define AUDIO_ES8311_ES7210 1 // audio.cpp: ES8311 DAC + ES7210 mic ADC on one I2S bus
#define SCREEN_ROUND   0
#ifndef HAS_CAMERA
#define HAS_CAMERA     1      // MIPI-CSI camera on the board's CSI connector (camera_p4.cpp)
#endif
#ifndef CAMERA_SCCB_ADDR
#define CAMERA_SCCB_ADDR 0x30 // the Cube's sensor: SC2336 (1080p, 1/3"); an OV5647 (0x36) is still found and used
#endif
#ifndef CAMERA_ROTATE_180
#define CAMERA_ROTATE_180 1   // the head sits above the screen with its flex pointing up (case/cube), so the picture comes out upside down
#endif
// Waveshare ESP32-P4-WIFI6-Touch-LCD-4B: ESP32-P4NRW32 (32 MB PSRAM, 32 MB flash), ESP32-C6-MINI-1U-H8 for Wi-Fi over
// SDIO (ESP-Hosted), 4" 720x720 panel on 2-lane MIPI-DSI (JD9365DA or ST7703, depending on the batch), GT911 touch,
// ES8311 DAC + ES7210 mic ADC, MIPI-CSI camera connector. Pins from Waveshare's repository
// waveshareteam/ESP32-P4-WIFI6-Touch-LCD-4B (docs/board.md, examples/arduino/libraries/board_config/displays_config.h)
// and its board definition waveshareteam/waveshare_boards v0.3.1 (boards/esp32_p4_wifi6_touch_lcd_4b): the same
// pins as the 3.4C.
#define PIN_I2C_SDA  7      // shared: touch GT911 @0x5D/0x14, ES8311 @0x18, ES7210 @0x40, camera SCCB (SC2336 @0x30)
#define PIN_I2C_SCL  8
#define I2C_FREQ_HZ  100000
#define PIN_LCD_RST 27      // panel reset, active low
#define PIN_LCD_BL  26      // backlight PWM, active low (inverted LEDC output, as Waveshare's BSP); GPIO33 is NC
#define PIN_TP_RST  23      // GT911 reset (only pulsed if the controller does not answer); INT is a test point only
#define PIN_BOOT    35      // BOOT key
#define PIN_I2S_MCLK 13
#define PIN_I2S_BCK  12
#define PIN_I2S_LRCK 10
#define PIN_I2S_DIN  11     // ES7210 SDOUT -> ESP
#define PIN_I2S_DOUT  9     // ESP -> ES8311 DSDIN
#define PIN_PA_EN    53     // amplifier enable (HIGH = on)
// Optional external amplifier of the Cube Music (amp_tas2780.cpp, docs/sound.md): a TAS2780 module on the shared I2C bus.
// When it answers, the I2S clocks and data of the codec bus are also put out on three free pins of the 2 x 7 header P3
// (2.0 mm pitch, on the module's back): GPIO2 = P3 pin 7, GPIO3 = pin 9, GPIO4 = pin 11; SDA GPIO7 = pin 3,
// SCL GPIO8 = pin 5, 3V3 = pin 1, GND = pin 4 (ESP32-P4-WIFI6-Touch-LCD-4B schematic). Without the module these three
// pins are left alone.
// Optional H2, P2 pins 10 and 12. GPIO4 in the ESP-IDF example carries amplifier audio here.
#define PIN_THREAD_TX 47
#define PIN_THREAD_RX 48
#define PIN_AMP_BCK   2     // -> module BCLK
#define PIN_AMP_LRCK  3     // -> module FSYNC
#define PIN_AMP_DOUT  4     // -> module DIN
#define AMP_TAS2780_ADDR 0x38   // ADDR pin to GND on the module
// Wi-Fi: the ESP32-C6 on SDIO is the core's default for esp32p4, as on the 3.4C.

#define SCREEN_W 720
#define SCREEN_H 720
// Picture rotation in degrees, 0 or 180, turned by the PPA as on the orb. 0 (default) = the panel's own orientation,
// with the module's USB-C ports and buttons on the right seen from the front, as the Cube case holds it
// (case/cube/README.md); 180 if the picture comes out upside down. Touch follows.
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 0
#endif
