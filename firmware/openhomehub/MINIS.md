# The two minis: orb-mini and cube-mini

Both minis use the **Waveshare ESP32-S3-CAM-OV5640, SKU 33699**. Use its own camera on the bench.
**Do not plug the Seeed 114993115 into either revision of this board.** Its autofocus ground would
meet a live supply. The printed designs still use that long flex as a mechanical reference. Neither
has a verified camera installation yet. See [the camera](#the-camera) and the [six builds](../../docs/hardware.md).

The board carries the ES8311, ES7210 and NS4150B, two microphones and a playback reference on the
ES7210's third input for echo cancellation.

| | orb-mini | cube-mini |
|---|---|---|
| Display | Waveshare **1.85inch Touch LCD Module** (SKU 35079): round, 360×360 IPS, ST77916 on four data lines, CST816S touch | Waveshare **1.54inch Touch LCD Module** (SKU 34370): square, 240×240 IPS, ST7789S on SPI, CST816D touch |
| Case | [`case/orb-mini`](../../case/orb-mini/README.md): an 80 mm ball on its own flat foot | [`case/cube-mini`](../../case/cube-mini/README.md): a 48 × 69 × 56 mm wedge |
| Firmware | `BOARD=orb-mini` (`board_orb_mini.h`) | `BOARD=cube-mini` (`board_cube_mini.h`) |

Nothing here has run on hardware yet: the firmware compiles, the cases are checked in CAD. [Confirm on the real
parts](#confirm-on-the-real-parts) lists what to look at first.

## Parts (per mini)

Prices and stock were read on 2026-12-08 at the shops named (the Amazon.de price on 2026-12-07), with VAT where the
shop shows it; shipping is extra. Only known retailers and the makers' own shops are listed.

| Qty | Part | Where, price | Notes |
|---|---|---|---|
| 1 | **Waveshare ESP32-S3-CAM-OV5640**, SKU 33699, including the matching short-flex camera | [Waveshare](https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx), [BerryBase](https://www.berrybase.de/waveshare-esp32-s3-aiot-kamera-ov5640-2592-x-1944-dev-board-8mb-psram-16mb-flash-wifi-bt-le-5) €22.90, out of stock on 8 December, [Kamami](https://kamami.pl/en/esp32/1204867-esp32-s3-aiot-camera-development-board-integrated-audio-input-and-output-module-supports-connectin.html) 91.73 zł, stock unconfirmed | Bench configuration. Keep the camera and the speaker lead with its plug. The BF 32 replaces the supplied speaker. |
| 1 | orb-mini: **Waveshare 1.85inch Touch LCD Module** (35079) | [Waveshare](https://www.waveshare.com/1.85inch-touch-lcd-module.htm) $17.99; [OpenELAB](https://openelab.io/products/waveshare-1-85inch-touch-lcd-display-module-360-x-360) €18.65 | Ships with the 18-pin flat cable (0.5 mm pitch, 200 mm, contacts on the same side at both ends) that is used, and a GH1.25 cable that is not [W-185]. |
| 1 | cube-mini: **Waveshare 1.54inch Touch LCD Module** (34370) | [Waveshare](https://www.waveshare.com/1.54inch-touch-lcd-module.htm) $14.99; [Amazon.de](https://www.amazon.de/dp/B0GY4PJFSR) €24.99 plus €6 shipping, sold and shipped by Waveshare | Ships with the same 18-pin flat cable [W-154]. |
| 1 | **Visaton BF 32, 8 Ω** (art. 2242) | [Reichelt](https://www.reichelt.de/de/de/shop/produkt/breitbandlautsprecher_bf_32_2_w_8_ohm-145452) €11.25, in stock | 3.2 cm full-range, 2 W rated, 150–20000 Hz, 78 dB (1 W/1 m) [V-BF32]. The 8 Ω one: the board's amplifier gives 1.7 W into 8 Ω and 2.8 W into 4 Ω [NS], more than the 4 Ω BF 32 S is rated for. |
| 1 | USB-C cable with a straight plug and a 5 V / 1 A USB power supply | any | Plugs into the board's own USB-C socket through the case's back. |
| – | Screws, foam and silicone sheet | a hardware shop; no price was read for these | Orb Mini: 7 × M2 × 6 pan head, 2 × M2 × 6 countersunk, 2 × M2 × 8 pan head. Cube Mini: 8 × M2 × 6 pan head, 4 × M2 × 5 countersunk, 2 × M2 × 8 pan head, 1 × M2 × 8 countersunk. 1 mm craft foam, 2 mm soft foam, 3 mm (Orb Mini) or 6 mm (Cube Mini) soft foam, 1 mm self-adhesive soft silicone sheet. Sizes and places in the two case READMEs. |

The board with its own camera, display and BF 32 total **€52.80 for Orb Mini** or **€59.14 for Cube Mini**
at the listed EU prices. These bench estimates exclude shipping, power, small hardware and any camera
extension. Current stock for a complete set is unconfirmed.

## Connections

Four plugs and two solder joints:

| From | To | How |
|---|---|---|
| Display, 18-pin connector | the board's **DISPLAY** port (18-pin) | the module's own 200 mm flat cable; the case folds the spare length away |
| Camera supplied with SKU 33699 | the board's **CAMERA** socket (J2) | Bench only. Preserve the factory orientation. With USB and battery disconnected, check that the flex is square under the latch. |
| Speaker lugs | the board's **SPK** socket (2-pin, 1.25 mm, upright) | cut the lead with its plug off the small speaker that comes with the board and solder its two wires to the BF 32's lugs; polarity does not matter for one speaker |
| USB-C cable | the board's USB-C socket | power, flashing and the serial log |

The battery socket, the card slot, the two 4-pin sockets and the display modules' GH1.25 connector stay empty.

### The camera

The kit's OV5640 gives a 68° diagonal view [W-CAM]. Test it in the open first with the
[first-boot checks](README_BUILD.md#the-minis-orb-mini-and-cube-mini-waveshare-esp32-s3-cam).
The firmware [probes 0x3C and asks for XGA JPEG](camera_s3.cpp). Its probe cannot check a pinout,
and the firmware does not initialise an autofocus motor.

#### Why the long flex is excluded

Seeed identifies the separately sold **114993115** as an autofocus module. Its specified focusing
distance starts at 1 m [S-AF]. On the module drawing [S-OV, page 3], the **bottom view** shows the
exposed contacts. With the head above the tail and those contacts facing you, 24 is at the left
and 1 at the right. Compare contact numbers with J2 in [W-CAM-sch]. Flipping the flex
cannot correct the two autofocus connections.

| Contact | Seeed 114993115 | Waveshare J2 V1 | Waveshare J2 V1.1 |
|---|---|---|---|
| 1 | Strobe | Unconnected | Unconnected |
| 2, 15 | Analogue ground, digital ground | AGND, DGND | CAM_AGND, DGND |
| 3, 5, 6, 7, 8, 9 | SDA, SCL, reset, VSYNC, power-down, HSYNC | SDA, SCL, reset, VSYNC, power-down, HREF | Same |
| 4 | AVDD 2.8 V | 2.8 V | 2.8 V through 5.1 Ω |
| 10 | DVDD 1.5 V, marked internally supplied | External 1.5 V | External 1.5 V |
| 11 | DOVDD labelled 1.8 V | 2.8 V | 2.8 V |
| 12, 14, 16, 18, 19, 20, 21, 22 | Y9, Y8, Y7, Y6, Y2, Y5, Y3, Y4 | D7, D6, D5, D4, D0, D3, D1, D2 | Same |
| 13, 17 | MCLK, PCLK | XCLK, PCLK | Same |
| **23** | **AF ground** | **3.3 V through R2** | **3.3 V through R2** |
| **24** | **AF supply 2.8 V** | **Ground through R1** | **Open, R1 omitted** |

Even a clean continuity check on a loose flex cannot resolve the supply conflict. Swapping the last
two pins would still present 3.3 V to a 2.8 V rail on V1 and leave the return open on V1.1. A direct
extension would preserve the conflict. A custom interface would have to isolate J2 pins 23 and 24,
provide the camera with its own correct autofocus supply and return, and resolve the core supply
on pin 10 and I/O voltage on pin 11. The sensor specification lists two I/O voltages, while the
module drawing specifies one. No such interface is part of this design.

#### Fitting the matched camera

The next prototype should extend the **supplied** camera, keeping its pin mapping. The kit has only
about 10 mm of free flex. The case generators give the following limits for a head in the current
pocket, measured from the flex exit to the socket mouth, then along the full modelled path.

| Case | Straight line, before bends and insertion | Folded route including insertion |
|---|---|---|
| [Orb Mini](../../case/orb-mini/tools/gen_mini.py) | 33.6 mm | 59.0 mm |
| [Cube Mini](../../case/cube-mini/tools/gen_cube_mini.py) | 27.4 mm | 58.8 mm |

A [0.5 mm pitch extension board](https://lcdstore.de/Flexfolien-und-Adapter/Verlaengerungen)
with a matching 24-way cable is a bench candidate. The supplier lists two ZIF sockets. Their contact
orientation, the exact 24-way outline and the assembled height need confirmation. Cube Mini has
only 2.95 mm above the card slot (4.8 mm roof gap less 1.85 mm slot height), before insulation
and bend space. Both cases model a 6 mm flex along most of the route. A 24-way 0.5 mm ribbon spans
11.5 mm between the outer contacts alone.

Before attaching an extension to either device, check the **disconnected extension assembly**
end to end against the original camera orientation. Each of the 24 contacts must reach its intended
mate, with no shorts to neighbouring contacts. Repeat the direct camera test with the extension,
including repeated captures, then check image orientation, text at desk distance and the corners
of the picture through the proposed opening. The actual head, cable and joiner need a new CAD
fit check before printing a complete case.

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
| Camera stand-in, CAD only | head 8.5 × 8.5 × 5.4 mm, neck 6 mm wide and 70.5 mm overall length including head, contacts on the side away from the lens | Seeed drawing [S-OV]. These dimensions do not describe the Waveshare camera. |
| Speaker | 32 × 32 mm basket with four D2 holes on 24.5 × 24.5, 15 mm deep to the lugs, 28 g | Visaton [V-BF32] |

## Confirm on the real parts

- The supplied camera's head dimensions, flex length, exit direction and orientation (`CAMERA_ROTATE_180`).
- The board's version and with it `ECHO_REF_GAIN_DB`. V1 has R1 fitted and V1.1 leaves it open [W-CAM-sch].
- Which side the contacts of the two display connectors and of the board's port face: the flat cable has its
  contacts on the same side at both ends, and the cases' cable paths assume no particular side; a fold more or less
  turns it over.
- The order of the ES7210's TDM slots (`echo::extract` in `echo_reference.h`): `AUDIO?` on the serial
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
- [S-AF] Seeed [camera comparison, OV5640 Retail](https://files.seeedstudio.com/wiki/XIAO/Seeed_Studio_XIAO_ESP32-S3_Series_Datasheet-26.11.3.pdf#page=23)
  and [the standalone module's autofocus](https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/#ov5640-autofocus)
- [XZ] xiaozhi-esp32, `main/boards/waveshare/esp32-s3-cam/config.h`: https://github.com/78/xiaozhi-esp32
- [V-BF32] Visaton BF 32: https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf
- [NS] Nsiway NS4150B data sheet V1.1: https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/products/atom/Atomic%20Echo%20Base/NS4150B.pdf
