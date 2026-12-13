#pragma once
// Orb: the 146 mm ball (case/orb). Board: Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C.
#define BOARD_NAME     "orb"
#define CHIP_P4        1
#define DISPLAY_JD9365_DSI 1  // display_p4.cpp
#define TOUCH_GT911    1      // touch_gt911.cpp (the GT9271 speaks the GT911 protocol)
#define AUDIO_ES8311_ES7210 1 // audio.cpp: ES8311 DAC + ES7210 mic ADC on one I2S bus
#define SCREEN_ROUND   1
#ifndef HAS_CAMERA
#define HAS_CAMERA     1      // MIPI-CSI camera on the board's 15-pin CSI connector (camera_p4.cpp)
#endif
#ifndef CAMERA_SCCB_ADDR
#define CAMERA_SCCB_ADDR 0x30 // the Orb's sensor: SC2336 (Espressif's AS-AG638A32M2-50 module); an OV5647 (0x36) is still found and used
#endif
#ifndef CAMERA_ROTATE_180
#define CAMERA_ROTATE_180 1   // the head sits in the band above the glass with its flex pointing up, so the picture comes out upside down
#endif
// Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C: ESP32-P4NRW32 (32 MB PSRAM, 32 MB flash), ESP32-C6-MINI-1 for Wi-Fi over
// SDIO (ESP-Hosted), 800x800 round JD9365 panel on 2-lane MIPI-DSI, GT9271 touch, ES8311 DAC + ES7210 2-mic ADC.
// Pins from Waveshare's BSP waveshare/esp32_p4_wifi6_touch_lcd_xc 3.0.1 (include/bsp/esp32_p4_wifi6_touch_lcd_xc.h),
// its Arduino examples (libraries/displays/displays_config.h, 09_Audio_Playback, 10_Mic_Record) and the schematic.
#define PIN_I2C_SDA  7      // shared: touch GT9271 @0x5D/0x14, ES8311 @0x18, ES7210 @0x40, panel power IC @0x45
#define PIN_I2C_SCL  8
#define I2C_FREQ_HZ  100000 // Waveshare runs this bus at 100 kHz everywhere (BSP, Arduino examples, panel driver)
#define PIN_LCD_RST 27      // JD9365 reset, active low
#define PIN_LCD_BL  26      // AP3032 boost FB node via 10k: a HIGHER duty is DIMMER, so the PWM output is inverted
#define PIN_TP_RST  23      // GT9271 reset via R62 (only pulsed if the controller does not answer); INT only reaches TP2
#define PIN_BOOT    35      // BOOT key (the other key is RESET)
// Audio: ES8311 (DAC) + ES7210 (dual mic ADC) share one I2S bus
#define PIN_I2S_MCLK 13
#define PIN_I2S_BCK  12
#define PIN_I2S_LRCK 10
#define PIN_I2S_DIN  11     // ES7210 SDOUT1 (MIC1 left, MIC2 right) -> ESP
#define PIN_I2S_DOUT  9     // ESP -> ES8311 DSDIN
#define PIN_PA_EN    53     // NS4150B amp enable (HIGH = on, 10k pull-down)
// Optional external amplifier of the Orb Music (amp_tas2780.cpp, docs/sound.md): a TAS2780 module on the shared I2C bus.
// When it answers, the I2S clocks and data of the codec bus are also put out on three free pins of the 2 x 20 header J8
// (Waveshare's own pin count, not a Raspberry Pi's: go by the GPIO names on the silk): GPIO2 = J8 pin 19, GPIO3 = pin 21,
// GPIO4 = pin 24; SDA GPIO7 = pin 37, SCL GPIO8 = pin 35, 3V3 = pin 23, GND = pin 22 (ESP32-P4-WIFI6-Touch-LCD-XC
// schematic). Without the module these three pins are left alone.
// Optional H2, J8 pins 3 and 7. GPIO4 in the ESP-IDF example carries amplifier audio here.
#define PIN_THREAD_TX 47
#define PIN_THREAD_RX 48
#define PIN_AMP_BCK   2     // -> module BCLK
#define PIN_AMP_LRCK  3     // -> module FSYNC
#define PIN_AMP_DOUT  4     // -> module DIN
#define AMP_TAS2780_ADDR 0x38   // ADDR pin to GND on the module
// Wi-Fi: the ESP32-C6 on SDIO 1 (CLK 18, CMD 19, D0-D3 14-17, C6 CHIP_PU 54) is the core's default for esp32p4
// (variants/esp32p4/pins_arduino.h, BOARD_SDIO_ESP_HOSTED_*), so nothing to set here.

#define SCREEN_W 800
#define SCREEN_H 800
// Picture rotation in degrees, 0 or 180. 180 (default) = the board sits with its USB-C ports at the bottom (6 o'clock),
// as in the Orb case (case/orb/README.md); 0 = ports at the top, the panel's own orientation. Done in hardware: LVGL renders
// upright and the P4's PPA turns each flushed block while copying it into the panel frame buffer; touch follows.
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 180
#endif
