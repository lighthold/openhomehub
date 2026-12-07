#pragma once
// Shared by the two minis (board_orb_mini.h, board_cube_mini.h): a Seeed XIAO ESP32-S3 Sense, a 240x240 SPI touch
// display, a MAX98357A I2S amplifier. Pin map and wiring with sources: MINIS.md.
//   XIAO pins (Seeed wiki xiao_esp32s3_getting_started): D0=GPIO1 D1=GPIO2 D2=GPIO3 D3=GPIO4 D4=GPIO5 D5=GPIO6
//   D6=GPIO43 D7=GPIO44 D8=GPIO7 D9=GPIO8 D10=GPIO9. The Sense board uses GPIO10-18, 38-40, 47, 48 (camera), 41/42
//   (PDM mic) and GPIO21 + D8-D10 (microSD). The microSD slot stays empty: D8-D10 drive the display.
#define CHIP_S3        1
#define TOUCH_CST816   1      // touch_cst816.cpp (CST816S on the 1.28", CST816D on the 1.54"; same registers)
#define AUDIO_PDM_MAX98357 1  // audio.cpp: Sense PDM mic -> I2S0 PDM RX, I2S1 TX -> MAX98357A
#ifndef HAS_CAMERA
#define HAS_CAMERA     1      // OV5640 / OV3660 on the Sense DVP connector (camera_s3.cpp)
#endif

#define SCREEN_W 240
#define SCREEN_H 240
// 0 or 180. Done in software (display_s3.cpp reverses each strip while byte-swapping it); touch follows in LVGL.
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 0
#endif

// Display: SPI2, write-only (no MISO), 40 MHz (both modules have a level shifter on the SPI lines).
#define PIN_LCD_SCLK  7     // D8
#define PIN_LCD_MOSI  9     // D10
#define PIN_LCD_DC    8     // D9
#define PIN_LCD_CS   43     // D6 (U0TXD: the ROM boot log toggles it while SCLK idles, which the panel ignores)
#define PIN_LCD_RST   4     // D3, also wired to the module's TP_RST: one pin resets panel and touch together
#define PIN_TP_RST    PIN_LCD_RST
#define PIN_LCD_BL   44     // D7 (U0RXD, input at reset: the module's 10k gate pull-down keeps the backlight off)
#ifndef LCD_SPI_HZ
#define LCD_SPI_HZ   40000000
#endif
// Touch: I2C (Arduino Wire, port 0), polled; TP_INT is not connected (no free pin).
#define PIN_I2C_SDA   5     // D4
#define PIN_I2C_SCL   6     // D5
#define I2C_FREQ_HZ  100000 // the 1.28" routes I2C through a TXB0108 auto-direction shifter: keep it slow
#define PIN_BOOT      0     // the XIAO's BOOT button
// Audio. The MAX98357A breakout's SD pin stays on its 1M pull-up (mono (L+R)/2), GAIN open (9 dB).
#define PIN_I2S_BCK   1     // D0
#define PIN_I2S_LRCK  2     // D1
#define PIN_I2S_DOUT  3     // D2 (strapping pin, but only read when the STRAP_JTAG_SEL eFuse is burned)
#define PIN_PDM_CLK  42     // Sense board microphone (Seeed wiki xiao_esp32s3_sense_mic)
#define PIN_PDM_DATA 41
#ifndef PDM_MIC_GAIN
#define PDM_MIC_GAIN  4     // digital gain on the PDM samples (Seeed's own recorder shifts by 2 = x4); check with MIC
#endif
// Camera (Seeed wiki xiao_esp32s3_camera_usage). No PWDN or RESET line.
#define CAM_PIN_XCLK  10
#define CAM_PIN_SIOD  40
#define CAM_PIN_SIOC  39
#define CAM_PIN_D0    15    // Y2
#define CAM_PIN_D1    17    // Y3
#define CAM_PIN_D2    18    // Y4
#define CAM_PIN_D3    16    // Y5
#define CAM_PIN_D4    14    // Y6
#define CAM_PIN_D5    12    // Y7
#define CAM_PIN_D6    11    // Y8
#define CAM_PIN_D7    48    // Y9
#define CAM_PIN_VSYNC 38
#define CAM_PIN_HREF  47
#define CAM_PIN_PCLK  13

// LVGL on the S3: two 240 x 20 strips in internal DMA RAM (9.6 KB each); everything else (faces, canvas) in PSRAM.
#define LVGL_STRIPS_INTERNAL 1
#define LVGL_STRIP_LINES 20
// UI font sizes (FONT_SMALL, FONT_MEDIUM, FONT_CLOCK) are 14 / 16 / 40 px (ui_fonts.c, tools/make_ui_fonts.sh).
// Proportional to the 800 px orb would be 12/14/36; the small ones are raised so the date and the setup password stay
// readable on a 32 mm screen.
