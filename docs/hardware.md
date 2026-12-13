# Choosing OpenHomeHub hardware

For music at a desk, start with **Orb Music**. **Cube Music** gives
more room behind the radiators and an adjustable screen. For speech and a useful touch display at lower cost,
choose **Cube**. Resolve the camera fit before ordering parts for any version.

This review covers the six case designs, their firmware paths and the suppliers listed below as of
12 December 2026. Sound and stability numbers are predictions. No assembled unit was measured against a
commercial speaker.

| Mini | Standard | Music |
|---|---|---|
| [![Orb Mini](../case/orb-mini/renders/three_quarter.png)](../case/orb-mini/README.md) | [![Orb](../case/orb/renders/three_quarter.png)](../case/orb/README.md) | [![Orb Music](../case/orb-music/renders/three_quarter.png)](../case/orb-music/README.md) |
| [![Cube Mini](../case/cube-mini/renders/three_quarter.png)](../case/cube-mini/README.md) | [![Cube](../case/cube/renders/three_quarter.png)](../case/cube/README.md) | [![Cube Music](../case/cube-music/renders/three_quarter.png)](../case/cube-music/README.md) |

The views show the shapes at different scales. Select one to open its assembly guide.

| Build | Display and processor | Driver and enclosure | Main trade-off |
|---|---|---|---|
| [Orb](../case/orb/README.md) | P4 3.4C, 800 × 800 round | FRS 5 X, 0.42 L | The larger of the two standard speaker boxes. A recess gives the speaker basket 0.75 mm of radial clearance at the back. |
| [Cube](../case/cube/README.md) | P4 4B, 720 × 720 square | FRS 5 X, 0.14 L | The screen tilts 0–30°. Less bass than Orb. |
| [Orb Music](../case/orb-music/README.md) | P4 3.4C | ND65-4 and two DMA58-PR, about 0.59 L | Modelled −3 dB point of 83.5 Hz with the protective high-pass, before music EQ. Check the radiator hardware below. |
| [Cube Music](../case/cube-music/README.md) | P4 4B | ND65-4 and two DMA58-PR, 0.70 L | About 79 Hz on the same basis. The opposed radiators and their travel set the 142 mm diameter. |
| [Orb Mini](../case/orb-mini/README.md) | S3-CAM, 1.85″ round, 360 × 360 | BF 32, 22.6 mL | 45.68 mm active diameter. The rear USB cable has very little room to bend. |
| [Cube Mini](../case/cube-mini/README.md) | S3-CAM, 1.54″ square, 240 × 240 | BF 32, 23.9 mL | 27.72 mm active width. Short labels and the face fit best. |

## Optional Thread radio

The four P4 models have space for a headerless ESP32-H2-Zero. The P4 sends Matter commands over Wi-Fi
without it. Add one radio only where you need a border router. It uses four internal wires and shares the
regulated 5 V supply. The onboard C6 keeps running Wi-Fi. Read the [wiring and network prerequisites](hub.md)
before buying. The Minis have no radio seat. The new mounts, power margin and antenna range need bench tests.

## Displays and voice pickup

- For the round P4 builds choose [Waveshare 31523](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-XC)
  ([Kamami listing](https://kamami.pl/en/esp32/1198963-esp32-p4-3-4-4-inch-round-touch-display-development-board-800-800-720-720-resolution-optic-5902186322769.html)).
  The 4C has different glass. For the square builds choose [31416](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4B)
  ([Eckstein listing](https://eckstein-shop.de/waveshare-esp32-p4-wifi6-touch-lcd-4b-mikrocontroller-entwicklungsboard-31416)).
  The similar 31570 lacks the fitted camera connector. The [3.5″ Smart Vision board](https://www.waveshare.com/product/iot-communication/short-range-wireless/esp32-p4-wifi6-touch-lcd-3.5.htm)
  bundles a camera but gives up the square or round screen and drops to 320 × 480.
- Both minis use the [S3-CAM](https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx) with its 18-pin display connector.
  Match [35079](https://docs.waveshare.com/1.85inch_Touch_LCD_Module) to Orb Mini and
  [34370](https://docs.waveshare.com/1.54inch_Touch_LCD_Module) to Cube Mini. The small screens and speakers
  make these a compromise for a primary home speaker. See [parts and wiring](../firmware/openhomehub/MINIS.md).
- All boards provide two microphones. The [default wake engine and relay input](../firmware/openhomehub/audio.cpp)
  use the first microphone. All four board targets now use the DAC signal on MIC3
  for [echo cancellation](sound.md#playback-reference) with the default wake engine. The P4 listens for
  the wake word during music and pauses during spoken replies. Test wake-up during music before judging room coverage. A
  [ReSpeaker XVF3800 array](https://www.reichelt.com/de/en/shop/product/respeaker_xmos_xvf3800_ai-powered_4_mic_with_esp32-416307)
  adds four microphones and dedicated processing, but needs its own mounting, acoustic openings and audio integration.

## Cameras

**Four P4 builds.** The mechanical reference is the [AS-AG638A32M2-50](https://docs.espressif.com/projects/esp-dev-kits/en/latest/_static/esp32-p4-function-ev-board/camera_display_datasheet/camera_datasheet.pdf)
SC2336 head with a 50 mm flex and the 24-to-15-pin adapter. The [Espressif kit guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32p4/esp32-p4-function-ev-board/user_guide.html)
lists camera accessories as optional. Check the box contents. A rigid camera PCB with a 15-pin socket does
not fit the 10 mm head pocket. No separate matching set with confirmed EU stock was found. Firmware also
recognises the OV5647. The [smaller EU camera options](research/small-camera.md) still need a different
holder and cable route, plus a desk-distance focus and exposure test.

**Both minis.** Choose the [Waveshare OV5640 kit, SKU 33699](https://docs.waveshare.com/ESP32-S3-CAM-OVxxxx)
for bench tests. Its short flex still needs a verified extension for either case. **Do not connect
the Seeed 114993115.** Its [pin drawing, page 3](https://files.seeedstudio.com/wiki/OV5640_for_ESP32S3_sense/OV5640_Datasheet.pdf#page=3)
puts autofocus ground on contact 23, a supply pin on [both board revisions](../firmware/openhomehub/MINIS.md#why-the-long-flex-is-excluded).
The long flex in CAD is a size reference only.

## Speakers

- Standard builds use the [8 Ω FRS 5 X, 2235](https://visaton.de/index.php/en/products/drivers/fullrange-systems/frs-5-x-8-ohm).
  Check the basket, terminal and gasket on any substitute before closing the box. The two small closed boxes
  have [different DSP settings](sound.md#profiles) even though they use the same driver.
- Both minis use the [8 Ω BF 32, 2242](https://www.visaton.de/index.php/en/products/drivers/fullrange-systems/bf-32-8-ohm).
  The 2 W rating and 32 mm frame suit the onboard amplifier and hatch. A [DMA45-4](https://www.daytonaudio.com/images/resources/295-580--dayton-audio-dma45-4-specification-sheet.pdf)
  would require a wider hatch and a new box. The predicted uncorrected −3 dB points are 281 and 277 Hz.
  The existing 440 Hz cut addresses the peak. It cannot supply the missing bass.
- Music builds pair a [Dayton ND65-4](https://www.daytonaudio.com/product/63/nd65-4-2-1-2-aluminum-cone-full-range-driver-4-ohm)
  with two [DMA58-PR radiators](https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf).
  Their combined displacement is 20.4 cm³ against 5.4 cm³ for the driver. The [ND64-4](https://daytonaudio.com/product/1452/nd64-4-2-1-2-aluminum-magnesium-cone-full-range-driver-4-ohm)
  has less linear travel (1.9 versus 3.5 mm). SoundImports listed the [driver](https://www.soundimports.eu/en/dayton-audio-nd65-4.html)
  and [radiators](https://www.soundimports.eu/en/dayton-audio-dma58-pr.html) for €61.85 together before shipping.

**Orb Music fit check.** The driver now sits 6 mm lower. The [assembly check](../case/orb-music/README.md#checks)
includes a 16 × 6 mm block on each rod and finds 1.76 mm to the magnet at 7 mm inward travel.
Cube Music places the rods further behind the driver. On both builds remove only loose tuning weights,
check free travel before powering up and measure tuning before setting `SPK FB`.

## Music power

The [PIM689](https://shop.pimoroni.com/products/audio-amp-module-for-yukon) uses a [TAS2780](https://www.ti.com/product/TAS2780).
At the model's 5.31 V RMS ceiling, a 4 Ω resistive load takes about 7 W, or 8.1 W at the driver's
3.5 Ω DC resistance. The source must also cover amplifier
losses, the display, processor and [5 V converter](https://www.berrybase.de/waveshare-dc-dc-buck-mini-module-bis-zu-4a-500khz-5-36v-eingang-3-3v-oder-5v-ausgang).
Use a charger offering **9 V / 3 A** and select **9 V and 2A** on the [Adafruit 5807 jumpers](https://learn.adafruit.com/adafruit-husb238-usb-type-c-power-delivery-breakout/pinouts) for both amplifier builds.

The [board schematic](https://learn.adafruit.com/assets/124712) shows 0 Ω on the default current path
and 14 kΩ on the other. [HUSB238 table 6 and the request rules](https://cdn-learn.adafruit.com/assets/assets/000/125/150/original/husb238_datasheet_full.pdf#page=9)
put these near 1.25 A and 2.25 A respectively, subject to the chip's programmed ceiling. At 9 V that gives
roughly 11 W or 20 W of negotiated input. A charger offering only 9 V / 2.22 A can miss the higher request.
The jumper labels are nominal. Check the actual contract and rail voltages under load.

The plain builds use 5 V. Cube and Cube Music without the kit use an [Adafruit 4090](https://www.adafruit.com/product/4090)
breakout. It does not negotiate a higher voltage. Follow each case's wiring guide, especially when flashing by USB.

## What remains to measure

On each assembled prototype, compare wake successes at the desk and across the room, in quiet and with music
playing at the same measured level. Check camera orientation, focus on a held page and exposure against a window.
Test touch at the top edge with the cable fitted. Sweep the speaker on the intended desk, listening for leaks,
buzz and rubbing. On Music builds also check the supply under sustained playback. Stock for a complete EU
basket, part revisions, physical clearances, microphone performance and sound quality remain unconfirmed.
