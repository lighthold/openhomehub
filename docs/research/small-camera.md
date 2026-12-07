# Smaller MIPI-CSI camera for the desk devices

Research date: 2026-12-06. Boards: Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C and -4B. Each has a 15-pin, 1.0 mm pitch, Raspberry-Pi-style, 2-lane CSI socket.

## Result in one paragraph

Only one module I found has a published dimensioned drawing, a head under 10 mm, and a flex that plugs into the 15-pin 1.0 mm socket: the **Waveshare RPi FPC Camera (B)** (OV5647, Waveshare SKU 20869). Berrybase sells the same part as `RPI-CAM-SH` for €9.90. Its head is **8.5 × 8.5 × 4.52 mm**, which makes the camera band **1.5 mm** lower (15.9 → 14.4 mm) and the head 4.15 mm shallower. It does **not** meet every requirement:

- At 1080p30 the OV5647 reads a 1928 × 1088 crop from the middle of its 2592 × 1944 sensor. The diagonal FOV is then about 43–53°, against 66° on the SC2336 today. The full field of view (about 60–73°) is only available in the 1280 × 960 binned mode.
- Its esp-video tuning file has no AWB or AGC sections, so the colours need work.

I found no SC2336 or SC202CS module with a head smaller than 10 mm and a published drawing. Those stay leads.

## How the band height was worked out

Band = 1.5 lip + 0.2 play + 1 wall + **head** + 0.4 play + **flex allowance** + 1.5 wall.

| Option | Head (vertical) | Flex allowance | Band | Change |
|---|---|---|---|---|
| Current SC2336 (Hongjia AS-AG638A32M2-50), flex up | 10.0 | 1.3 | **15.9** | — |
| Waveshare RPi FPC Camera (B), flex up | 8.5 | 1.3 | **14.4** | **−1.5** |
| Waveshare RPi FPC Camera (B), flex sideways (needs a 90° image rotation) | 8.5 | 0 | 13.1 | −2.8 |
| OV5647 "spy" camera (Arducam B0066 / B006603, Adafruit 1937), flex up | 11.3–11.5 (8.5 holder plus about 3 mm of flex carrying parts) | 1.3 | 17.2–17.4 | +1.3 to +1.5 (worse) |
| OV5647 spy camera, flex sideways (90° rotation) | 8.5 | 0 | 13.1 | −2.8 |
| Current SC2336, flex sideways (90° rotation) | 10.0 | 0 | 14.6 | −1.3 (no new part) |

The "spy" cameras look small, but they are not thinner when the flex points up. Their flex carries capacitors on the lens side for about 3 mm below the 8.5 mm holder, so it cannot bend until after that strip. The Arducam B006603 photo is dimensioned 8.5 × 11.5 mm, and Adafruit lists 8.5 × 11.3 mm. The FPC Camera (B) moved those parts 7.6 mm further down the flex, so its flex leaves the head edge clean.

The sideways rows assume the flex leaves along the sensor's vertical axis, as it does on the current module (the firmware flips 180° when the flex points up). With the flex sideways the picture turns 90°. The PPA can rotate it, or a square crop for the 800 × 800 and 720 × 720 screens can be taken either way. A 1080p landscape stream would come out portrait.

## Candidates

"Drawing" means a published dimensioned drawing or dimensioned photo of the head. Without one, a module counts as a lead.

| Module | Sensor | Head W × H × D (mm) | Lens Ø | Flex exit | Connector | Adapter | FOV (diagonal) | Resolution on P4 | Driver | Price (EU) | Drawing |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **Waveshare RPi FPC Camera (B)**, same part as Berrybase RPI-CAM-SH | OV5647, 1/4", 1.4 µm | **8.5 × 8.5 × 4.52** (lens stands 2.07 proud of the holder) | holder ring 7.2, barrel 5.5 | Bottom edge, in the back plane. 7.6 mm neck, then a 7.3 mm stiffener with parts on the back, then a 16 mm wide end with gold fingers. 35 mm long in total | 15-pin 1.0 mm gold fingers, Pi standard | None if the board socket is within about 27 mm of the head. Otherwise a 15-to-15 FFC joiner (8086 Consultancy CABLE-JOIN, sold by Reichelt as `RPI CAM 15-15`; board size not published, two back-to-back 15-pin ZIF sockets, estimated about 21 × 12 mm) plus a 15-pin 1.0 mm ribbon such as Berrybase RPIC-FLEX | 72.9° stated (60.5° if computed from the stated 3.89 mm focal length). About **43–53° at 1080p** (crop), 60–73° at 1280 × 960 | 1080p30 RAW10 (crop), 1280 × 960 at 45 fps (full FOV), 800 × 800 at 50 fps | **Yes**, 2-lane ([ov5647](https://github.com/espressif/esp-video-components/tree/master/esp_cam_sensor/sensors/ov5647)). Tuning is **partial** (see below) | €9.90 [Berrybase](https://www.berrybase.de/en/mini-camera-module-for-raspberry-pi), €11.75 [Amazon.de](https://www.amazon.de/-/en/BerryBase-Mini-Camera-Module-Raspberry/dp/B0BT256RH7), [Botland](https://botland.store/raspberry-pi-cameras/21723-rpi-fpc-camera-b-for-raspberry-pi-ov5647-5mp-mini-size.html) | **Yes**: [drawing](https://www.waveshare.com/img/devkit/accBoard/RPi-FPC-Camera-B/RPi-FPC-Camera-B-details-size.jpg) on the [product page](https://www.waveshare.com/rpi-fpc-camera-b.htm) |
| Arducam B006603, Pi Zero spy camera | OV5647 | 8.5 wide × 11.5 along the flex (holder about 8.5 square); depth 5–5.5 per retailers | not given | One holder edge, 6 mm neck | 22-pin 0.5 mm (Pi Zero), 60 × 11.5 mm flex | 22-pin to 15-pin adapter board, or the board's socket must be 22-pin | 72.4° (64° H × 48° V); about 53° at 1080p | as above | Yes, as above | $17.99 at Arducam. EU: [Kamami](https://kamami.pl/en/cameras/586992-arducam-spy-camera-camera-with-ov5647-5mp-72-sensor-for-raspberry-pi-zero-and-compute-module-b006603.html), [Botland](https://botland.store/raspberry-pi-cameras/16889-arducam-ov5647-5mpx-14spy-camera-for-raspberry-pi-zero-arducam-b006603-5904422326579.html) | Dimensioned photo (8.5 / 11.5 / 6 / 60 mm) in Arducam's gallery (b006603-4.jpg) |
| Arducam B0066 / Adafruit 1937 spy camera (300 mm flex) | OV5647 | 8.5 × 11.3, per Adafruit | 7.4 (Adafruit) | One edge, 6 mm neck | 15-pin 1.0 mm direct, 300 × 16 mm flex | None | 62° H × 47° V, about 73° diagonal; about 54° at 1080p. **Focus 1 m to infinity**, so softer at 0.4 m | as above | Yes, as above | [Arducam](https://www.arducam.com/arducam-raspberry-pi-5mp-spy-camera-b0066.html) (price not read). Berrybase RPI-SPYCAM €18.50 is a similar spy camera but with a 3.6 mm F2.9 lens and 53.5° H ([page](https://www.berrybase.de/en/spy-camera-for-raspberry-pi)) | Text dimensions only ([Adafruit](https://www.adafruit.com/product/1937)) |
| SC2336, 2-lane, 100 mm flex, 70/72/90/100/120/160° options (AliExpress) | SC2336 | holder looks about 8–10 mm square, **no dimensions** | — | Holder side, flex ends in 24 pins | 24-pin, probably the same pinout as the Espressif kit (unverified) | Probably the existing 24-to-15 adapter (unverified) | 70–160° | 1080p30 | Yes | €22.39, [item 1005013615922303](https://de.aliexpress.com/item/1005013615922303.html) | **No**, lead only |
| SC2336, 24-pin fixed focus, "1/3 inch" (AliExpress) | SC2336 | no dimensions | — | Holder side | 24-pin | existing adapter (a buyer asked whether it fits the ESP32-P4 EV board; no answer seen) | not stated | 1080p30 | Yes | €13.59, [item 1005009014631065](https://de.aliexpress.com/item/1005009014631065.html) | **No**, lead only |
| SC202CS / SC2356 phone-style module | SC202CS, 1/5.1" | not found as a retail part (the M5Stack Tab5 has one built in) | — | — | — | — | — | 1600 × 1200 at 30 fps, **1-lane** | Yes, 1-lane ([sc202cs](https://github.com/espressif/esp-video-components/tree/master/esp_cam_sensor/sensors/sc202cs)) | — | **No** |
| GC2053 modules | GC2053, 1/2.9" | 10 × 10 × 8.63 holder (e.g. [YDS-MFA33](https://ydscam.net/PDF/EN/YDS-MFA33-GC2053%20V1.0%202MP%20GalaxyCore%20GC2053%20MIPI%20Interface%20M7%20Fixed%20Focus%20Camera%20Module.pdf)) | — | — | — | — | — | 1080p30 | Yes, 2-lane | — | No gain over 10 mm |
| *Baseline:* Hongjia AS-AG638A32M2-50 | SC2336, 1/3", 2.65 µm | 10 × 10 × 8.67 | ring 8.9 | Top edge | 24-pin, then adapter, then 15-pin | 24-to-15 adapter | **66°** (60° H × 36° V), 4.6 mm, F2.0 | 1080p30 native | Yes, full tuning | — | [Espressif PDF](https://dl.espressif.com/dl/schematics/camera_datasheet.pdf) |

Excluded:

- **OV02C10** is not in esp_cam_sensor.
- **OV5645 / OV5640** are larger autofocus modules, and only reach 1080p at 15 fps or 720p at 14 fps here.
- **SC035HGS** is 640 × 480.
- **Raspberry Pi v1.3 clones with a plug-in sensor module:** every retail listing I found is a whole board (about 25 × 24 mm). No separately sold sensor module with dimensions turned up.
- The **AliExpress SC2336 "15P-1.0"** module is a 25 mm board with an M12 lens.

## Sensors in esp_cam_sensor

Checked against `espressif/esp-video-components` master (2026-12-03, `esp_cam_sensor` 2.7.0 plus unreleased changes) and the [registry page](https://components.espressif.com/components/espressif/esp_cam_sensor). The component has 42 sensor folders, 27 of them with MIPI.

| Sensor | Lanes | Modes of 1080p or about 2 MP | SCCB address | ISP tuning JSON |
|---|---|---|---|---|
| SC2336 | 1 / 2 | 1920 × 1080 at 30 fps (RAW8) | 0x30 | full (AWB, AGC, CCM, LSC…), 292 KB, P4 ECO4 and ECO5 versions |
| SC202CS (SC2356) | 1 | 1600 × 1200 at 30 fps, 1600 × 900 at 30 fps | 0x36 | full, 231 KB |
| OV5647 | 2 | 1920 × 1080 at 30 fps RAW10 (crop); 1280 × 960 at 45 fps (full FOV) | 0x36 | **3.6 KB: denoise, sharpen, gamma, contrast, one CCM, AF. No AWB or AGC section** |
| GC2053 | 2 | 1920 × 1080 at 30 fps RAW10 | 0x37 | yes, 16 KB |
| SC2337P | 2 | 1920 × 1080 at 30 fps | 0x30 / 0x32 | full |
| OS02N10 | 2 | 1920 × 1080 at 25 fps | 0x3C / 0x3D | full |
| GC2607 | 2 | 1920 × 1080 at 25 fps | — | 10 KB |
| SC2331 | 2 | 1920 × 1080 at 25 fps | — | 16 KB |

The P4 ISP accepts at most 1920 × 1080, so the "5 MP" of an OV5647 cannot be used here. The choice is a 2 MP crop at a narrower FOV or a 1.2 MP binned full-FOV frame.

## Image quality compared with the SC2336

| | SC2336 (today) | OV5647 (FPC Camera B) |
|---|---|---|
| Optical format | 1/3" | 1/4" |
| Pixel | 2.65 µm | 1.4 µm (about 2.8 µm effective in the binned 1280 × 960 mode) |
| Aperture | F2.0 | F2.4 |
| Light per output pixel at 1080p | 1× | about **0.19×** (2.4 stops less), from (1.4/2.65)² × (2.0/2.4)² |
| FOV at 1080p | 66° diagonal | about 43–53° diagonal (cropped) |
| Focus | fixed | fixed, depth of field 20 cm to infinity (Waveshare) |
| Tuning in esp-video | full JSON from Espressif | minimal JSON. The default build gives no auto white balance (casts reported). Community fixes add an `awb` section with a `range` object, fix the Bayer phase, and use the libcamera CCM ([PyDevices/cameraif #18](https://github.com/PyDevices/cameraif/pull/18), [sinricpro #16](https://github.com/sinricpro/arduino-esp32-webrtc-lib/pull/16)) |
| Vendor support | current Espressif kit sensor | Espressif called the OV5647 discontinued with no vendor support ([esp-video-components #65](https://github.com/espressif/esp-video-components/issues/65)) |

Expect a noisier, darker and narrower picture indoors. The SC202CS would be in between (1/5.1", about 1.75 µm, full tuning, 1-lane, 1600 × 1200), but I found no small module with a drawing.

## Firmware changes for the OV5647 (FPC Camera B)

1. **Sensor:** enable `CONFIG_CAMERA_OV5647` and `CAMERA_OV5647_AUTO_DETECT_MIPI_INTERFACE_SENSOR`. Keep the SC2336 enabled too, so auto-detect finds whichever camera is fitted. The SCCB address changes **0x30 → 0x36**. The PID is 0x5647.
2. **Lanes:** 2, the same as now. The OV5647 driver has only 2-lane modes.
3. **Format:** choose `CAMERA_OV5647_MIPI_DEFAULT_FMT_RAW10_1920X1080_30FPS` (the cropped view) or `…RAW10_1280X960_BINNING_45FPS` (the full view). The default in Kconfig is 800 × 800 RAW8 at 50 fps.
4. **Tuning:** the stock `ov5647_default.json` has no AWB or AGC. Add an `awb` section (the `range` sub-object is required) or use one of the community JSONs above, and check that the Bayer phase is right.
5. **180° flip:** both drivers support `ESP_CAM_SENSOR_VFLIP` and `HMIRROR` (OV5647 registers 0x3820 and 0x3821), so the flip can be done in the sensor instead of the PPA. Every OV5647 mode table sets the mirror bit, and one report says flipping moves the Bayer phase. Check the colours after flipping.
6. **Clock (risk):** Pi-style OV5647 modules carry their own crystal. One report says modules with a **25 MHz** crystal (Innomaker) did not stream with the stock tables, which are labelled 24 MHz ([saghabc14 repo](https://github.com/saghabc14/OV5647-25-MHz-module-support-for-esp_cam_sensor-ESP32-P4-MIPI-CSI-)). The 800 × 640, 800 × 800 and 800 × 1280 tables compute the PLL from 25 MHz, while the 1080p and 1280 × 960 tables use fixed values. Waveshare lists an "OV5647 or SC2336 camera" for these boards, so its own OV5647 modules probably work, but the FPC Camera (B) crystal frequency is **not verified**.
7. On P4 chip revision v1.3, one report says the prebuilt `esp_ipa` crashes (`sh2add`). This is sensor-independent and only relevant if a board has that revision.

## Unverified

- Which sensor axis the FPC Camera (B) flex leaves along, so whether flex-up gives a landscape picture. I assumed it does, as with the Pi v1.3 module.
- The FPC Camera (B) crystal (24 or 25 MHz), and whether the 1080p and 1280 × 960 tables stream with it.
- The FPC Camera (B) FOV: Waveshare states 72.9° diagonal, but its stated 3.89 mm focal length on a 1/4" sensor gives about 60.5°. The 1080p crop gives 43–53° either way.
- Whether the FPC Camera (B) gold fingers face the right way for the Waveshare boards' socket when plugged in directly. The joiner reverses nothing; 8086 Consultancy says both cables go in contacts down.
- The joiner board's size (not published).
- Whether the board's CSI socket is within the 35 mm flex length of the band, which would remove the joiner.
- The head sizes and pinouts of the AliExpress SC2336 24-pin modules.
- The SC202CS pixel size of about 1.75 µm (taken from SmartSens product information, no datasheet read).

## Suggested next step

Buy one Berrybase RPI-CAM-SH (€9.90) and test-fit it before redesigning the band. Check the stream at 1080p and 1280 × 960 and the colours once AWB is added. If the narrow 1080p view or the low-light noise is not acceptable, the zero-cost alternative is to route the **current SC2336 flex sideways**. That saves 1.3 mm and needs a 90° rotation in the PPA, or a square crop for these square screens.

## Sources

- esp_cam_sensor source: https://github.com/espressif/esp-video-components/tree/master/esp_cam_sensor
- Espressif SC2336 kit camera datasheet (Hongjia AS-AG638A32M2-50): https://dl.espressif.com/dl/schematics/camera_datasheet.pdf
- Waveshare RPi FPC Camera (B): https://www.waveshare.com/rpi-fpc-camera-b.htm
- Berrybase Mini camera module (RPI-CAM-SH): https://www.berrybase.de/en/mini-camera-module-for-raspberry-pi
- Arducam B006603: https://www.arducam.com/b006603-arducam-for-raspberry-pi-zero-camera-module-1-4-inch-5mp-ov5647-spy-camera-with-flex-cable-for-pi-zero-and-pi-compute-module.html
- Arducam B0066: https://www.arducam.com/arducam-raspberry-pi-5mp-spy-camera-b0066.html
- Adafruit Spy Camera 1937: https://www.adafruit.com/product/1937
- 8086 Consultancy cable joiner: https://lectronz.com/products/1435
- OV5647 colour fixes: https://github.com/PyDevices/cameraif/pull/18, https://github.com/sinricpro/arduino-esp32-webrtc-lib/pull/16
- OV5647 25 MHz modules: https://github.com/saghabc14/OV5647-25-MHz-module-support-for-esp_cam_sensor-ESP32-P4-MIPI-CSI-
- OV5647 on P4 (Espressif reply): https://github.com/espressif/esp-video-components/issues/65
