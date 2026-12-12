# The two minis: orb-mini and cube-mini

Two small OpenHomeHub devices on one ready-made board, the **Waveshare ESP32-S3-CAM**. The display, the camera and
the speaker plug into it; nothing is wired by hand except two solder joints on the speaker. The board carries the
same audio chips as the big devices (ES8311, ES7210, NS4150B) with two microphones and an echo reference (the DAC's
output on the ES7210's third input), so the wake word can be heard while the device speaks. Only the display differs:

| | orb-mini | cube-mini |
|---|---|---|
| Display | Waveshare **1.85inch Touch LCD Module** (SKU 35079): round, 360×360 IPS, ST77916 on four data lines, CST816S touch | Waveshare **1.54inch Touch LCD Module** (SKU 34370): square, 240×240 IPS, ST7789S on SPI, CST816D touch |
| Case | [`case/orb-mini`](../../case/orb-mini/README.md): an 80 mm ball on its own flat foot | [`case/cube-mini`](../../case/cube-mini/README.md): a 48 × 69 × 56 mm wedge |
| Firmware | `BOARD=orb-mini` (`board_orb_mini.h`) | `BOARD=cube-mini` (`board_cube_mini.h`) |

Nothing here has run on hardware yet: the firmware compiles, the cases are checked in CAD. [Confirm on the real
parts](#confirm-on-the-real-parts) lists what to look at first.

**Before ordering the camera**, read [the pin comparison](#the-camera). The Seeed module fits the case in CAD.
Its autofocus supply contacts disagree with both board revisions. Treat it as a candidate until the exact
module and board have been checked. The [hardware guide](../../docs/hardware.md) covers the six builds.

## Parts (per mini)

Prices and stock were read on 2026-12-08 at the shops named (the Amazon.de price on 2026-12-07), with VAT where the
shop shows it; shipping is extra. Only known retailers and the makers' own shops are listed.

| Qty | Part | Where, price | Notes |
|---|---|---|---|
| 1 | **Waveshare ESP32-S3-CAM** board, any camera version | [Waveshare](https://www.waveshare.com/esp32-s3-cam-ov5640.htm) $16.99 to $21.99 depending on the camera (GC0308, GC2145, OV3660, OV5640); [BerryBase](https://www.berrybase.de/waveshare-esp32-s3-aiot-kamera-ov5640-2592-x-1944-dev-board-8mb-psram-16mb-flash-wifi-bt-le-5) €22.90 with the OV5640, **not in stock**; [The Pi Hut](https://thepihut.com/products/esp32-s3-camera-audio-dev-board) £20.20 with the OV5640 or OV3660; [Kamami](https://kamami.pl/en/esp32/1204867-esp32-s3-aiot-camera-development-board-integrated-audio-input-and-output-module-supports-connectin.html) 91.73 zł with the OV5640 (stock not read: the page refused the request) | Buy the cheapest version your shop has: the camera in the box has only about 10 mm of free flex and is not used. The box also holds a small 8 Ω speaker; its lead with the plug is used, the speaker is not [W-CAM]. |
| 1 | **Seeed OV5640 Camera for XIAO ESP32S3 Sense** (114993115) | [Seeed](https://www.seeedstudio.com/OV5640-Camera-for-XIAO-ESP32S3-Sense-With-Heat-Sink-p-5739.html) $11.99; [Reichelt](https://www.reichelt.de/de/de/shop/produkt/xiao_-_kamera_5mp_fuer_xiao_esp32se_sense-379751) €12.30, **not in stock**; [The Pi Hut](https://thepihut.com/collections/camera-modules) £11.40; [DigiKey](https://www.digikey.co.uk/en/products/detail/seeed-technology-co-ltd/114993115/21277047) £9.20 before VAT | 8.5 × 8.5 × 5.4 mm head on a 70.5 mm flex, 24 contacts at 0.5 mm, 69° view [S-OV]. The only long-flex 24-pin camera found at a known shop. [Check two of its contacts before the first power-up](#the-camera). |
| 1 | orb-mini: **Waveshare 1.85inch Touch LCD Module** (35079) | [Waveshare](https://www.waveshare.com/1.85inch-touch-lcd-module.htm) $17.99; [OpenELAB](https://openelab.io/products/waveshare-1-85inch-touch-lcd-display-module-360-x-360) €18.65 | Ships with the 18-pin flat cable (0.5 mm pitch, 200 mm, contacts on the same side at both ends) that is used, and a GH1.25 cable that is not [W-185]. |
| 1 | cube-mini: **Waveshare 1.54inch Touch LCD Module** (34370) | [Waveshare](https://www.waveshare.com/1.54inch-touch-lcd-module.htm) $14.99; [Amazon.de](https://www.amazon.de/dp/B0GY4PJFSR) €24.99 plus €6 shipping, sold and shipped by Waveshare | Ships with the same 18-pin flat cable [W-154]. |
| 1 | **Visaton BF 32, 8 Ω** (art. 2242) | [Reichelt](https://www.reichelt.de/de/de/shop/produkt/breitbandlautsprecher_bf_32_2_w_8_ohm-145452) €11.25, in stock | 3.2 cm full-range, 2 W rated, 150–20000 Hz, 78 dB (1 W/1 m) [V-BF32]. The 8 Ω one: the board's amplifier gives 1.7 W into 8 Ω and 2.8 W into 4 Ω [NS], more than the 4 Ω BF 32 S is rated for. |
| 1 | USB-C cable with a straight plug and a 5 V / 1 A USB power supply | any | Plugs into the board's own USB-C socket through the case's back. |
| – | Screws, foam and silicone sheet | a hardware shop; no price was read for these | Orb Mini: 7 × M2 × 6 pan head, 2 × M2 × 6 countersunk, 2 × M2 × 8 pan head. Cube Mini: 8 × M2 × 6 pan head, 4 × M2 × 5 countersunk, 2 × M2 × 8 pan head, 1 × M2 × 8 countersunk. 1 mm craft foam, 2 mm soft foam, 3 mm (Orb Mini) or 6 mm (Cube Mini) soft foam, 1 mm self-adhesive soft silicone sheet. Sizes and places in the two case READMEs. |

Without the small hardware and shipping, one Orb Mini is $46.97 plus €11.25 at the makers' own shops (board with
the GC0308, camera, display, speaker) and one Cube Mini $43.97 plus €11.25. From shops with EU stock it is €65.10
(Orb Mini: BerryBase, Reichelt, OpenELAB) or €71.44 plus €6 shipping (Cube Mini: BerryBase, Reichelt, Amazon.de),
but on 2026-12-08 the board at BerryBase and the camera at Reichelt were out of stock.

## Connections

Four plugs and two solder joints:

| From | To | How |
|---|---|---|
| Display, 18-pin connector | the board's **DISPLAY** port (18-pin) | the module's own 200 mm flat cable; the case folds the spare length away |
| Camera, 24-contact flex | the board's **CAMERA** socket | lens side away from the board, the flex leaving toward the card slot |
| Speaker lugs | the board's **SPK** socket (2-pin, 1.25 mm, upright) | cut the lead with its plug off the small speaker that comes with the board and solder its two wires to the BF 32's lugs; polarity does not matter for one speaker |
| USB-C cable | the board's USB-C socket | power, flashing and the serial log |

The battery socket, the card slot, the two 4-pin sockets and the display modules' GH1.25 connector stay empty.

### The camera

Contacts 1 to 22 of Seeed's camera and of the board's socket carry the same signals in the same order (the usual
24-pin DVP order: [S-OV] page 3 against the board's schematics [W-CAM-sch]). Contacts 23 and 24 are the autofocus
supply, and the two disagree on them:

| Contact | Seeed's module [S-OV] | The board, V1 schematic | The board, V1.1 schematic |
|---|---|---|---|
| 23 | AF-GND | "(AF_VDD)Y1": 3.3 V through R2, 0 Ω | the same |
| 24 | AFVDD 2.8 V | "(AF_GND)Y0": ground through R1, 0 Ω | R1 not fitted: open |

Waveshare sells both under the same name. On the bare board (no camera plugged in) a continuity test from the
socket's contact 24 to ground tells them apart. A beep indicates V1. The drawing labels the autofocus contacts
but leaves their internal connections unclear. If the module ties contact 23 to its
ground, R2 shorts the board's 3.3 V rail; if it ties contact 24 to one of its supplies, R1 (V1 boards) shorts the
board's 2.8 V rail. **Before the first power-up, measure with a multimeter on the camera's flex:**

- contact 23 against contacts 2 and 15 (AGND, GND), 4 (AVDD), 10 (DVDD), 11 (DOVDD) and 24: no connection (to a
  supply contact, R2 would put 3.3 V on the sensor's 2.8 V and 1.5 V supplies);
- contact 24 against contacts 4 (AVDD), 10 (DVDD) and 11 (DOVDD): no connection.

If either check shows a connection, keep the module disconnected. R2 links contact 23 to the supply, and R1
links 24 to ground on V1. Isolating these links would also leave an autofocus motor without power.
Do not connect a module that needs those rails without a matching adapter. A continuity test alone cannot
verify operating voltages or focus behaviour.

The supplies have different names on the two sides but match: Seeed calls contact 11 "DOVDD 1.8V", and the board
gives it 2.8 V (its 2V8 regulator, which also feeds AVDD on contact 4, on V1.1 through 5.1 Ω); the OV5640's I/O supply may be
1.8 V or 2.8 V (Seeed's sheet: "I/O: 1.8V / 2.8V"), so 2.8 V is inside its range and the data lines then swing to
2.8 V, which the ESP32-S3 reads as high. Contact 10 (DVDD) gets 1.5 V from the board's own regulator; Seeed marks it
as made inside the module. Both are 1.5 V.

## Pin map

From the board's schematic [W-CAM-sch] and xiaozhi-esp32's board file for it [XZ]; `board_s3_cam.h` holds the same
numbers.

| Signal | GPIO | Notes |
|---|---|---|
| I2C SCL / SDA | 7 / 8 | one bus: touch 0x15, ES8311 0x18, I/O expander 0x24, ES7210 0x40, the camera's SCCB |
| I2S MCLK / BCLK / WS | 10 / 11 / 12 | 48 kHz, four 16-bit slots (TDM) |
| I2S DIN (from the ES7210) | 13 | slot 0 MIC1, slot 1 MIC3 (the DAC's output, see below), slot 2 MIC2, slot 3 MIC4 (not connected) |
| I2S DOUT (to the ES8311) | 14 | |
| Display SCK / CS | 5 / 6 | port pins 4 and 9 |
| Display D0 (MOSI) / D1 / D2 (DC) / D3 | 1 / 2 / 3 / 4 | port pins 5, 6, 7 and 11. The 1.85" uses all four as data lines; the 1.54" uses D0 as MOSI and D2 as DC |
| Touch INT | 9 | port pin 15; not used, the touch controller is polled |
| Camera XCLK / PCLK / VSYNC / HREF | 38 / 41 / 17 / 18 | |
| Camera D0 to D7 | 45, 47, 48, 46, 42, 40, 39, 21 | |
| BOOT key | 0 | |
| USB D− / D+ | 19 / 20 | the chip's own USB (serial and JTAG) |

The board's CH32V003 I/O expander (I2C 0x24) drives what has no GPIO: EXIO0 touch reset, EXIO1 display reset, EXIO3
camera power-down (high: off; the firmware keeps the camera off except while it takes a picture, because a powered
sensor drives GPIO45 and GPIO46, two of the S3's strapping pins), EXIO4 amplifier enable, and its PWM output the
backlight, inverted (0 is full brightness). `io_expander.cpp` is this project's own driver for it; the register use
is Waveshare's [W-IO].

The echo reference on the ES7210's MIC3 is the ES8311's output (its OUTP and OUTN, which also feed the NS4150B), not
the amplifier's output. On V1 boards it passes a divider of about -24 dB (R50 to R57), on V1.1 boards 0 Ω links.
`ECHO_REF_GAIN_DB` in `board_s3_cam.h` sets MIC3's gain: 0 dB by default (needed on V1.1, safe on V1), 18 dB for a V1
board; `audio.cpp` has the arithmetic and [README_BUILD.md](README_BUILD.md#the-minis-orb-mini-and-cube-mini-waveshare-esp32-s3-cam)
the check.

## Outline dimensions for the cases

| Part | Numbers | Source |
|---|---|---|
| Board | PCB 37.0 × 37.0 × 1.6 mm, R2.25 corners, four D2.2 holes on 32.6 × 32.6; 10.4 mm thick in all. Microphone side (up to 2.5 mm): two microphones 33.4 mm apart and 20.3 mm from the USB edge, the camera socket 8.2 to 13.5 mm from that edge with the flex leaving away from it, the card slot, two keys at the USB edge. Other side (up to 4.7 mm): USB-C in the middle of one edge, 1.24 mm proud, its axis 1.6 mm from the PCB; the display socket at the right edge, the cable leaving sideways; two upright 2-pin sockets at the left edge (speaker 21.7 to 29.3 mm from the USB edge) | Waveshare's STEP model of the board, measured in SolidCraft [W-CAM] |
| 1.85" module | glass D55 × 0.7, picture D45.68, PCB D48.5, 9.1 mm from the glass's front to the ends of three M2 standoffs at (0, 20.94) and (±14.85, −14.91) mm from the centre; 18-pin connector on the right seen from the front, cable leaving to the right | Waveshare's drawing and STEP model [W-185] |
| 1.54" module | glass 40.20 × 40.20 × 0.7, picture 27.72 × 27.72 with its lower edge 6.00 above the glass's, 6.00 from the glass's front to the PCB's back, four M2 standoffs 3.50 long on 26.00 × 28.50; 18-pin connector at the PCB's lower edge | Waveshare's drawing [W-154] |
| Camera | head 8.5 × 8.5 × 5.4 mm, flex 6 mm wide and 70.5 mm long over all, contacts on the side away from the lens | Seeed's sheet [S-OV] |
| Speaker | 32 × 32 mm basket with four D2 holes on 24.5 × 24.5, 15 mm deep to the lugs, 28 g | Visaton [V-BF32] |

## Confirm on the real parts

- The camera's contacts 23 and 24 against the supplies and ground ([above](#the-camera)), before it is plugged in;
  then the picture's orientation (`CAMERA_ROTATE_180`).
- The board's version (V1 or V1.1, [above](#the-camera)) and with it `ECHO_REF_GAIN_DB`.
- Which side the contacts of the two display connectors and of the board's port face: the flat cable has its
  contacts on the same side at both ends, and the cases' cable paths assume no particular side; a fold more or less
  turns it over.
- The order of the ES7210's TDM slots (`TDM_SLOT_MIC`, `TDM_SLOT_REF` in `board_s3_cam.h`): `AUDIO?` on the serial
  port prints the level of the microphone and of the reference; while something plays, the reference must be the loud
  one. On a V1 board at `ECHO_REF_GAIN_DB` 0 it is quiet in absolute terms; compare the two while a reply plays and
  the room is silent.
- The display: `[lcd] ST77916 ID ...` names the init table taken; colours, orientation and touch as in
  [README_BUILD.md](README_BUILD.md#the-minis-orb-mini-and-cube-mini-waveshare-esp32-s3-cam).

## Sources

- [W-CAM] Waveshare ESP32-S3-CAM documentation, 3D model and package content: https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx,
  https://www.waveshare.com/esp32-s3-cam-ov5640.htm
- [W-CAM-sch] Its two schematics, linked from the documentation's Resources page
  (https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx/Resources-And-Documents): "V1"
  https://files.waveshare.com/wiki/ESP32-S3-CAM-OVxxxx/ESP32-S3-CAM-XXXX-schematic.pdf and "V1.1"
  https://files.waveshare.com/wiki/ESP32-S3-CAM-OVxxxx/ESP32-S3-CAM-OVxxxx_Rev1.1.pdf (read on 2026-12-08); the
  ES8311 and ES7210 data sheets linked from the same page give the full-scale levels
- [W-IO] Waveshare's I/O expander code: the component waveshare/custom_io_expander_ch32v003 2.0.0
  (https://components.espressif.com/components/waveshare/custom_io_expander_ch32v003) and `io_extension.cpp` in
  https://github.com/waveshareteam/ESP32-S3-CAM-OVxxxx
- [W-185] https://docs.waveshare.com/1.85inch_Touch_LCD_Module, https://github.com/waveshareteam/1.85inch-Touch-LCD-Module
- [W-154] https://docs.waveshare.com/1.54inch_Touch_LCD_Module, https://github.com/waveshareteam/1.54inch-Touch-LCD-Module
- [S-OV] Seeed, OV5640 module MJY5OAF-F3M-V1: https://files.seeedstudio.com/wiki/OV5640_for_ESP32S3_sense/OV5640_Datasheet.pdf
- [XZ] xiaozhi-esp32, `main/boards/waveshare/esp32-s3-cam/config.h`: https://github.com/78/xiaozhi-esp32
- [V-BF32] Visaton BF 32: https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf
- [NS] Nsiway NS4150B data sheet V1.1: https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/products/atom/Atomic%20Echo%20Base/NS4150B.pdf
