#pragma once
// Shared by the two minis (board_orb_mini.h, board_cube_mini.h): the Waveshare ESP32-S3-CAM board (ESP32-S3R8, 8 MB
// PSRAM, 16 MB flash; docs: https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx) with a Waveshare touch display on its
// 18-pin port and a long-flex OV5640 on its 24-pin camera socket. Parts, connections and sources: MINIS.md.
// The board carries the same audio chips as the big devices: an ES8311 DAC into an NS4150B amplifier and an ES7210
// ADC with two microphones on MIC1 and MIC2 and the DAC's output (OUTP/OUTN, the amplifier's input) on MIC3, the echo
// reference: through a divider of about -24 dB on board version V1, directly on V1.1 (audio.cpp, ECHO_REF_GAIN_DB). A CH32V003
// microcontroller is its I/O expander (io_expander.cpp): resets, the backlight's PWM, the amplifier's enable.
// Pins from the board's schematic (V1.1) and from xiaozhi-esp32's board file for it
// (main/boards/waveshare/esp32-s3-cam/config.h).
#define CHIP_S3        1
#define TOUCH_CST816   1      // touch_cst816.cpp (CST816S on the 1.85", CST816D on the 1.54"; same registers)
#define AUDIO_ES8311_ES7210 1 // audio.cpp: ES8311 DAC + ES7210 mic ADC on one I2S bus
#define AUDIO_ECHO_REF 1      // audio.cpp: the ES7210 runs in TDM mode and the DAC's output cancels the echo
#define IO_EXPANDER_CH32V003 1
#ifndef HAS_CAMERA
#define HAS_CAMERA     1      // OV5640 on the board's 24-pin DVP socket (camera_s3.cpp)
#endif
#ifndef CAMERA_ROTATE_180
#define CAMERA_ROTATE_180 1   // the head sits above the glass with its flex pointing up, so the picture comes out upside down
#endif

// One I2C bus for everything: touch CST816 @0x15, ES8311 @0x18, ES7210 @0x40, the expander @0x24, the camera's SCCB.
#define PIN_I2C_SDA   8
#define PIN_I2C_SCL   7
#define I2C_FREQ_HZ  100000
#define PIN_BOOT      0     // the board's BOOT key
// The 18-pin display port: SCK IO5, D0 (MOSI) IO1, D1 (MISO) IO2, D2 (DC) IO3, D3 IO4, CS IO6, touch INT IO9;
// LCD_RST, TP_RST and the backlight are on the expander.
#define PIN_LCD_SCLK  5
#define PIN_LCD_D0    1     // MOSI on a SPI panel
#define PIN_LCD_D1    2
#define PIN_LCD_D2    3     // DC on a SPI panel
#define PIN_LCD_D3    4
#define PIN_LCD_CS    6
#define PIN_TP_INT    9     // not used: the touch controller is polled
// Expander pins (EXIO0..7) and its PWM output.
#define EXIO_TP_RST   0
#define EXIO_LCD_RST  1
#define EXIO_CAM_PWDN 3     // high = camera powered down; held high except during a capture (camera_s3.cpp)
#define EXIO_PA_EN    4     // NS4150B amplifier enable, high = on
// Audio: ES8311 (DAC) + ES7210 (mic ADC) share one I2S bus.
#define PIN_I2S_MCLK 10
#define PIN_I2S_BCK  11
#define PIN_I2S_LRCK 12
#define PIN_I2S_DIN  13     // ES7210 TDM out -> ESP
#define PIN_I2S_DOUT 14     // ESP -> ES8311 DSDIN
// The ES7210's four TDM slots in I2S format come out as MIC1, MIC3, MIC2, MIC4 (as Espressif's and xiaozhi-esp32's
// drivers read them: slot 0 a microphone, slot 1 the reference). MIC? prints the levels to check this on a board.
#define TDM_SLOT_MIC  0     // MIC1
#define TDM_SLOT_REF  1     // MIC3: the DAC's output
#ifndef ECHO_REF_GAIN_DB
#define ECHO_REF_GAIN_DB 0  // MIC3's analogue gain, 0..30 dB in 3 dB steps: 0 for V1.1 boards (and safe on V1), 18 for V1 (audio.cpp)
#endif
#ifndef MINI_DAC_GAIN_DB
#define MINI_DAC_GAIN_DB 0  // the ES8311's fixed level; the ten volume levels are sample gains below it (audio.cpp)
#endif
// Camera: 8-bit DVP; SCCB on the shared I2C bus; no reset line (an RC network on the board); power-down on the expander.
#define CAM_PIN_XCLK  38
#define CAM_PIN_D0    45    // Y2
#define CAM_PIN_D1    47    // Y3
#define CAM_PIN_D2    48    // Y4
#define CAM_PIN_D3    46    // Y5
#define CAM_PIN_D4    42    // Y6
#define CAM_PIN_D5    40    // Y7
#define CAM_PIN_D6    39    // Y8
#define CAM_PIN_D7    21    // Y9
#define CAM_PIN_VSYNC 17
#define CAM_PIN_HREF  18
#define CAM_PIN_PCLK  41

// 0 or 180. Done in software (display_s3.cpp reverses each strip while byte-swapping it); touch follows in LVGL.
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 0
#endif
// LVGL on the S3: two strips of 20 lines in internal DMA RAM (SCREEN_W x 20 x 2 bytes each: 14.4 KB at 360 px,
// 9.6 KB at 240 px); everything else (faces, canvas) in PSRAM.
#define LVGL_STRIPS_INTERNAL 1
#define LVGL_STRIP_LINES 20
