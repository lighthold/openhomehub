# The two minis: orb-mini and cube-mini

Two small, hand-wired OpenHomeHub devices. Both have the same brain, mic, camera, amplifier and speaker. Only the display differs:

| | orb-mini | cube-mini |
|---|---|---|
| Display | Waveshare **1.28inch Touch LCD** (SKU 24155): round, 240×240 IPS, GC9A01, CST816S/T touch | Waveshare **1.54inch Touch LCD Module** (SKU 34370): square, 240×240 IPS, ST7789S, CST816D touch |
| Firmware | `BOARD=orb-mini` (`board_orb_mini.h`) | `BOARD=cube-mini` (`board_cube_mini.h`) |

A square 1:1 module *with* touch exists, so the cube-mini needs no BOOT-button fallback: Waveshare's 1.54" module has
the ST7789S driver and a CST816D capacitive touch controller [W154]. Both displays run on 3.3 V or 5 V and have level
shifters on board [W154][W128-sch].

Prices and stock were checked on 2026-12-07 at the shops named, with German VAT unless marked; shipping is extra.
Only known retailers and the makers' own shops are listed.

## Parts (per mini)

| Qty | Part | Where, price | Notes |
|---|---|---|---|
| 1 | **Seeed XIAO ESP32-S3 Sense** (113991115) | [Reichelt](https://www.reichelt.com/de/en/shop/product/xiao_esp32s3_sense_wifi_bt_camera_ov3660_without_header-358353) €15.40, temporarily unavailable; [BerryBase](https://www.berrybase.de/en/seeed-xiao-esp32s3-sense-esp32-s3r8-wlan-ble-5.0-ov2640-camera-sensor-8mb-psram-8mb-flash) €22.90, not available; [Seeed](https://www.seeedstudio.com/XIAO-ESP32S3-Sense-p-5639.html) US$18.90, back order; Mouser 0 in stock. **Out of stock everywhere checked on 2026-12-07.** | 8 MB flash, 8 MB PSRAM, PDM mic and camera connector on the Sense board [S-start]. Reichelt ships it with an OV3660 [R-xiao]. |
| 1 | **Seeed OV5640 camera for XIAO ESP32S3 Sense** (114993115) | [Reichelt](https://www.reichelt.com/de/en/shop/product/xiao_-_camera_5mp_for_xiao_esp32se_sense-379751) €12.30, temporarily unavailable; [Seeed](https://www.seeedstudio.com/OV5640-Camera-for-XIAO-ESP32S3-Sense-With-Heat-Sink-p-5739.html) US$11.99, in stock (China warehouse; duties at checkout). Mouser lists it for business customers only. | **Needed for both cases**: the stock camera's flex (about 21 mm) cannot reach the front. The Orb Mini and Cube Mini cases route a 70.5 mm flex (the Cube Mini uses 59.7 mm of it); no seller page states the length, so measure it on arrival. |
| 1 | orb-mini: **Waveshare 1.28inch Touch LCD** | [BerryBase](https://www.berrybase.de/en/waveshare-1.28-round-ips-display-module-capacitive-touch-lcd-240-240-ips-spi-and-i2c-io-pins) €19.90, in stock | Ships with a GH1.25 13-pin cable with female jumper ends [W128]. |
| 1 | cube-mini: **Waveshare 1.54inch Touch LCD Module** | [Amazon.de](https://www.amazon.de/dp/B0GY4PJFSR) €24.99 plus €6 shipping, in stock, sold and shipped by Waveshare (the maker) | 12-pin GH1.25 and 18-pin FPC connectors [W154]. |
| 1 | **Adafruit I2S 3W Class D amplifier, MAX98357A** (3006) | [Mouser](https://www.mouser.de/ProductDetail/Adafruit/3006) €5.28 before VAT, 544 in stock; [BerryBase](https://www.berrybase.de/en/adafruit-i2s-3w-class-d-amplifier-breakout-max98357a) €5.90, not available | 3.2 W into 4 Ω or 1.8 W into 8 Ω at 5 V, 10 % THD; GAIN open = 9 dB; SD on its 1 MΩ pull-up = mono (L+R)/2 [A3006]. |
| 1 | **Visaton BF 32, 8 Ω** (art. 2242) | [Reichelt](https://www.reichelt.com/de/en/shop/product/visaton_miniature_speaker_3_2_cm_8_ohm-145452) €11.25, in stock | 3.2 cm full-range, 2 W rated / 5 W max, 150–20000 Hz, 78 dB (1 W/1 m) [V-BF32]. The 8 Ω version: 1.8 W from the amp stays under its 2 W rating. |
| 1 | USB-C cable (straight plug) and a 5 V / 1 A USB power supply | any | Plugs straight into the XIAO's USB-C, through a slot in the case. No separate power board. |
| – | thin stranded wire, heat-shrink | | |
| 1 set | Self-adhesive **soft silicone** sheet, 1 mm (Orb Mini: a D58 disc under its puck with a D6 hole over the bezel screw; Cube Mini: a 56 × 84 mm stadium under its plinth) | any | Printed solid in PETG (100% infill, 1.27 g/cm³) the minis weigh about 141 g (Orb Mini) and 160 g (Cube Mini); nothing loose, no ballast. Soft silicone (μ about 0.95) holds them to about 2.5 N and 2.1 N of tap before they slide, harder rubber (μ 0.6) to about 1.2 N, bare PETG to about 0.6 N and 0.7 N (see the case READMEs). |
| – | M2 screws: Orb Mini 4 × M2 plus 1 × M2.5 (through the puck); Cube Mini 11 × M2 | any | Lengths in [`case/orb-mini`](../../case/orb-mini/README.md) and [`case/cube-mini`](../../case/cube-mini/README.md). |

With the OV5640 a mini costs about €65 (orb-mini) or €70 (cube-mini) at the prices above, plus shipping, screws, the silicone sheet, the USB supply and about 85 g (Orb Mini) or 110 g (Cube Mini) of PETG.

## Outline dimensions for the case

**Waveshare 1.28inch Touch LCD (orb-mini).** From Waveshare's 2D drawing `1.28inch_Touch_LCD_2D.zip`
(`1_28inch-touch-lcd-sku24155.dxf`, linked from [W128]):

- cover glass (lens) outer diameter **Ø38.51 ±0.05**; visible area (lens VA) **Ø33.40 ±0.1**; active area (LCD AA)
  **Ø32.40** (0.135 mm pixels [W128]); a step of **Ø35.67** under the glass (the panel frame).
- depth: touch glass 1.85 ±0.1, LCM 1.55 ±0.1, glass + LCM together **3.575 ±0.15**; glass front to the back of the
  driver PCB **5.00**; PCB 1.00 thick. The GH1.25 connector on the back is not dimensioned: leave room for it and for the
  cable bend.
- 4 mounting holes in the PCB, **Ø2.2** with Ø3.5 pads, on a **26.50 × 18.65 mm** rectangle centred on the display axis.
- module outline: Waveshare gives 39.89 × 38.50 mm with the Ø38.5 round part [W128]; the drawing's longest extent is
  39.75 mm, and Waveshare's wiki says 39.15 × 37 mm. The three disagree by up to 1.5 mm: design to the Ø38.51 glass,
  leave clearance around the rest, and measure the real part before closing the case.

**Waveshare 1.54inch Touch LCD Module (cube-mini).** From the dimension drawing on [W154]:

- cover glass **40.20 × 40.20 mm**; active area **27.72 × 27.72 mm** (0.1155 mm pixels), its lower edge **6.00 mm**
  above the glass's lower edge (so 6.48 mm at the top), centred left to right (6.24 mm each side, from the two numbers).
- depth: glass front to the back of the PCB **6.00 mm**; PCB 1.20 thick; the four M2 standoffs stand **3.50 mm**
  further back; the drawing also marks 0.70 at the glass edge.
- 4 × **M2 standoffs** on a **26.00 mm (across) × 28.50 mm (up)** pattern, the upper pair **7.20 mm** below the glass's
  top edge.

**Seeed XIAO ESP32-S3 Sense.** 21 × 17.8 mm; 15 mm high with the Sense board fitted [S-start]. USB-C on one short edge.

**Camera module.** The OV5640 is made for modules of 8.5 × 8.5 × <6 mm [OV5640]; the cases model it as
8.5 × 8.5 × 5.4 mm. Seeed warns the XIAO and the OV5640 get hot when streaming [S-cam]; the firmware only runs the
camera for one picture at a time.

**MAX98357A breakout.** 19.4 × 17.8 × 3.0 mm, 1.2 g [A3006]. Solder the speaker wires instead of fitting the terminal
block.

**Visaton BF 32.** Square basket **32 × 32 mm**, cone Ø29 / Ø26; **4 × Ø2 mm holes on a 24.5 mm square**; cut-out
**Ø31.5**; flange 1.7 mm; depth **11 mm** behind the flange, **15 mm** to the back of the solder lugs; 28 g [V-BF32].
It fits a 60–70 mm case behind or below the display.

## Pin map

The XIAO has 11 free pins, D0–D10 [S-start]. The Sense board uses GPIO10–18, 38–40, 47 and 48 for the camera, GPIO41/42
for the PDM microphone, and GPIO21 (CS) plus D8–D10 for the microSD slot [S-start]. **Leave the microSD slot empty**:
D8–D10 drive the display. All 11 pins are used:

| XIAO | GPIO | Signal | Why there |
|---|---|---|---|
| D0 | 1 | I2S BCLK → MAX98357A | |
| D1 | 2 | I2S LRC (word select) → MAX98357A | |
| D2 | 3 | I2S DIN → MAX98357A | GPIO3 is a strapping pin, but it is only read when the STRAP_JTAG_SEL eFuse is burned, which a XIAO's is not [ESP-DS] |
| D3 | 4 | LCD_RST **and** TP_RST (both module pins on this one GPIO) | one reset for panel and touch saves a pin |
| D4 | 5 | TP_SDA (I2C) | Seeed's default SDA [S-start] |
| D5 | 6 | TP_SCL (I2C) | Seeed's default SCL [S-start] |
| D6 | 43 | LCD_CS | U0TXD: the ROM boot log toggles it, harmless while SCLK is idle |
| D7 | 44 | LCD_BL (PWM) | U0RXD is an input at reset; the module's 10 kΩ gate pull-down keeps the backlight off until the firmware turns it on [W128-sch][W154-sch] |
| D8 | 7 | LCD_SCLK (SPI) | Seeed's SPI SCK |
| D9 | 8 | LCD_DC | the display needs no MISO |
| D10 | 9 | LCD_MOSI / LCD_DIN (SPI) | Seeed's SPI MOSI |
| – | 42 / 41 | PDM mic clock / data | on the Sense board [S-mic] |

**TP_INT is not connected** (no pin left): the firmware polls the touch controller and switches its auto-sleep off.
The 1.28"'s **MISO** wire stays unconnected.

## Wiring

| From | To |
|---|---|
| Display VCC | XIAO **3V3** (not 5 V: the modules pull their I2C lines up to VCC, and the ESP32-S3's pins are not 5 V tolerant [W154-sch][W128-sch]) |
| Display GND | XIAO GND |
| Display SCLK (1.28: SCL/CLK, 1.54: LCD SCLK) | D8 |
| Display MOSI (1.54: LCD DIN) | D10 |
| Display LCD_DC | D9 |
| Display LCD_CS | D6 |
| Display LCD_RST **and** TP_RST | D3 (join the two wires) |
| Display LCD_BL | D7 |
| Display TP_SDA | D4 |
| Display TP_SCL | D5 |
| Display TP_INT, MISO (1.28 only) | not connected |
| MAX98357A VIN | XIAO **5V** (USB 5 V passes through to this pin [S-start]) |
| MAX98357A GND | XIAO GND |
| MAX98357A BCLK | D0 |
| MAX98357A LRC | D1 |
| MAX98357A DIN | D2 |
| MAX98357A GAIN, SD | not connected (9 dB, mono mix) |
| MAX98357A + / − | speaker solder lugs |
| Camera | Sense board camera connector: the OV5640 with the 70.5 mm flex (the stock camera's flex is too short for the cases) |
| USB-C cable | the XIAO's USB-C port |

The XIAO's 3.3 V regulator supplies up to 700 mA [S-start]: enough for the ESP32-S3 with Wi-Fi, the display (60 mA
backlight on the 1.54" [W154-sch]) and the camera during a picture. The amplifier runs from 5 V directly.

## Sources

- [S-start] Seeed wiki, Getting Started with XIAO ESP32S3 (Sense): pin list, Sense pin use, size, power pins.
  https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/
- [S-mic] Seeed wiki, XIAO ESP32S3 Sense microphone (PDM on GPIO42 clock / GPIO41 data, 16 kHz mono 16 bit).
  https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/
- [S-cam] Seeed wiki, camera usage (camera pins, OV5640 heat). https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/
- [R-xiao] Reichelt, XIAO ESP32S3 Sense listing (€15.40, OV3660 camera).
  https://www.reichelt.com/de/en/shop/product/xiao_esp32s3_sense_wifi_bt_camera_ov3660_without_header-358353
- [OV5640] OmniVision OV5640 datasheet as hosted by Seeed.
  https://files.seeedstudio.com/wiki/SeeedStudio-XIAO-ESP32S3/res/OV5640_datasheet.pdf
- [W128] Waveshare 1.28inch Touch LCD: product page https://www.waveshare.com/1.28inch-touch-lcd.htm and wiki
  https://www.waveshare.com/wiki/1.28inch_Touch_LCD (2D drawing https://files.waveshare.com/upload/0/0f/1.28inch_Touch_LCD_2D.zip,
  Arduino demo https://files.waveshare.com/upload/5/52/1.28inch_Touch_LCD_Arduino.zip).
- [W128-sch] 1.28inch Touch LCD schematic: https://files.waveshare.com/upload/c/c8/1.28inch_Touch_LCD_Schematic.pdf
  (RT9193-33 LDO, TXB0108 level shifter, AO3400 backlight switch with 10 kΩ gate pull-down, 10 kΩ I2C pull-ups).
- [W154] Waveshare 1.54inch Touch LCD Module: https://docs.waveshare.com/1.54inch_Touch_LCD_Module (specs, pinout,
  dimension drawing) and https://www.waveshare.com/1.54inch-touch-lcd-module.htm; examples
  https://github.com/waveshareteam/1.54inch-Touch-LCD-Module (CST816D at 0x15, ST7789 with colour inversion).
- [W154-sch] 1.54inch Touch LCD Module schematic Rev1.1 (TXS0108E level shifter, MOSFET I2C shifter with 4.7 kΩ
  pull-ups to VCC, DMG1012T backlight switch with 10 kΩ gate pull-down, "IF=60mA"):
  https://github.com/waveshareteam/1.54inch-Touch-LCD-Module/tree/main/schematic
- [A3006] Adafruit MAX98357A breakout: https://www.adafruit.com/product/3006 and its guide
  https://learn.adafruit.com/adafruit-max98357-i2s-class-d-mono-amp (size, gain and SD pin settings).
- [V-BF32] Visaton BF 32 datasheet (2024-09-09):
  https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf
- [ESP-DS] Espressif ESP32-S3 datasheet, strapping pins (GPIO3 and EFUSE_STRAP_JTAG_SEL):
  https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf
- Prices and stock: the Reichelt, BerryBase, Seeed, Mouser and Amazon.de product pages linked in the parts table,
  checked 2026-12-07.
