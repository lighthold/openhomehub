# Building the firmware

Target: **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C** (ESP32-P4NRW32 with 32 MB PSRAM and 32 MB flash, ESP32-C6 for
Wi-Fi, 800×800 round MIPI-DSI panel, GT9271 touch, ES8311 + ES7210 audio).

**No need to build:** the [web installer](https://lighthold.github.io/openhomehub/) flashes a preview or a tagged release
from Chrome or Edge. Tagged [releases](https://github.com/lighthold/openhomehub/releases) include images for
esptool (`openhomehub-<board>-<version>.bin`, the whole flash in one file, written at the bootloader's offset:
`0x2000` on the P4 boards, `0x0` on the minis). That image is generic: no relay address, no token, no keys. The device
finds the relay on the LAN and pairs with it ([`relay/README.md`](../../relay/README.md#pairing-a-device)). Build it
yourself to change the firmware, or for a relay behind `wss://`.

Two scripts in `firmware/` do everything. They keep the whole toolchain in `firmware/.arduino` (git-ignored), so the
pinned versions never mix with a global Arduino install. Versions are pinned in `firmware/arduino_env.sh`:
arduino-esp32 core **3.3.13**, lvgl **9.3.0**, ArduinoJson **7.4.3**, WebSockets (links2004) **2.7.2**,
ESP_TF **2.1.2** (TFLite Micro + ESP-NN). The core brings ESP-Hosted 2.13.1, esp-sr and the P4 drivers (MIPI-DSI,
PPA) itself.

```sh
cd firmware
./setup_toolchain.sh          # once (idempotent): arduino-cli, esp32 core, pinned libraries, ESP_TF patch,
                              # esp_audio_codec 2.6.2 for AirPlay's AAC (~1.5 GB)
BOARD=orb ./build.sh          # -> firmware/build/orb/openhomehub.ino.bin (+ bootloader, partitions, wakewords.bin)
```

Without `secrets.h` the image holds no relay address and no token and pairs with the relay like the installer's
(it still holds your OTA and wake-model public keys, `ota_pubkey.h`, which `build.sh` writes). `GENERIC=1` builds the
installer's image itself into `firmware/build/<board>-generic/`: no keys of its owner (they come with pairing), only the
project's public release key (`ota_project_pubkey.h`, trusted for release images newer than the running one), and in
`web/` the parts under the installer's names, `offsets.json` and `openhomehub-<board>.bin`, the whole flash merged by
`esptool merge-bin` (every part at its offset, the gaps filled with `0xFF`, so writing it also clears Wi-Fi and the
pairing). `.github/workflows/release.yml` builds these on a `v*` tag; `tools/install_site.mjs` makes the installer
site from them.

Installer builds report a preview version such as `0.9-dev.96bb1ca`. The last seven characters come from the Git
commit, or `0000000` outside a checkout. Set `FW_DEV_REVISION=96bb1ca` to reproduce that version from a source archive.
For a tagged installer build, use `GENERIC=1 FW_RELEASE_TAG=v0.9 BOARD=orb ./build.sh`. The tag must match the
numeric `FW_RELEASE` in `config.h`. The installer, device and signature use the same version. A device on a preview
can update to the corresponding stable release or a newer one. A device already on that release needs a newer one.
Owner builds without `GENERIC=1` keep the numeric version for `ota_push.sh`.

To build a relay address and a token in instead (a relay behind `wss://`, or no pairing):

```sh
RELAY_URL=ws://<your-mac-ip>:8787/ws ./openhomehub/make_secrets.sh   # git-ignored; token from DEVICE_TOKEN or the Keychain
```

`RELAY_URL` is the relay on your Mac (`relay/README.md`) by its LAN address, `ws://192.0.2.10:8787/ws`:
`relay/scripts/install.sh` prints it. Give the Mac a fixed address with a DHCP reservation in the router, so it does not
change. A `ws://<name>.local:8787/ws` URL also works (the core's lwIP resolves `.local` names over multicast DNS,
`CONFIG_LWIP_DNS_SUPPORT_MDNS_QUERIES`,
[ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-lwip-dns-support-mdns-queries)),
but is not recommended: any device on the LAN can answer that query, and the device would send its token to it
([`SECURITY.md`](../../SECURITY.md)). A relay behind TLS (a reverse proxy) takes `wss://host/ws`.

A `secrets.h` from before pairing existed that still holds the placeholder (relay `ws://relay.invalid:8787/ws`) counts
as none. `build.sh` prints the image size against the 6 MB app partition at the end and fails if it does not fit.

`EXTRA_FLAGS` adds compiler flags for a one-off image, e.g. `EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=orb ./build.sh` or
`EXTRA_FLAGS="-DDISPLAY_ROTATION=180" BOARD=cube ./build.sh`. `build.sh` prints them and writes such an image to
`firmware/build/<board>-custom/` instead of `firmware/build/<board>/`, so `ota_push.sh` (which uploads
`build/<board>/` unless given a file) never ships it by accident.

esp_audio_codec is Espressif's prebuilt codec library (component registry, Espressif Modified MIT licence: for
Espressif chips only). `setup_toolchain.sh` repackages version 2.6.2 as a precompiled Arduino library in
`firmware/.arduino/user/libraries/esp_audio_codec`; only images with `AIRPLAY_ENABLED=1` and `AIRPLAY_AAC=1` link it,
for AAC-LC decoding (see Device settings below). ALAC is decoded by the receiver's own code
(`src/airplay/engine/alac_decoder.cpp`).

FQBN (in `arduino_env.sh`):
`esp32:esp32:esp32p4:ChipVariant=postv3,PSRAM=enabled,FlashSize=32M,FlashMode=qio,FlashFreq=80,PartitionScheme=custom,USBMode=hwcdc,CDCOnBoot=cdc`.
That is Waveshare's own CI configuration for this board apart from the partition table, which is
`openhomehub/partitions_p4.csv` (build.sh copies it to `partitions.csv`, which the core picks up with `PartitionScheme=custom`):

| Partition | Offset | Size |
|---|---|---|
| nvs | 0x9000 | 20 KB |
| otadata | 0xE000 | 8 KB |
| app0 / app1 (OTA with rollback) | 0x10000 / 0x610000 | 6 MB each |
| model (wake-word models) | 0xC10000 | 3968 KB |
| coredump | 0xFF0000 | 64 KB |

The upper 16 MB is unused.

**Chip revision.** `ChipVariant=postv3` is for ESP32-P4 silicon v3.1 and later (the core's libraries are built with
`CONFIG_ESP32P4_REV_MIN_FULL 301`); the boot log prints the chip revision. For an older chip (v1.x, or v3.0) build
with `CHIP_VARIANT=prev3 ./build.sh`. The two images are not interchangeable, and the image header carries no revision
limits (min 0, max 65535), so a wrong image is not refused: check the boot log once.

Build properties: `-DLV_CONF_INCLUDE_SIMPLE -I<sketch> -I<sketch>/src/microfrontend -I<sketch>/kissfft_inc` for C and C++.
The UI text is OpenMono SemiCondensed Medium (SIL OFL 1.1, `tools/fonts/openmono/`), pre-rendered at 4 bpp into
`openhomehub/fonts/` by `tools/make_ui_fonts.sh` (lv_font_conv 1.5.3): 40, 46 and 120 px on the P4 boards, 18, 21 and
54 px on the orb-mini, 14, 16 and 40 px on the cube-mini, with printable ASCII, Latin-1 and typographic punctuation
(the clock font holds only digits and `:`). `ui_fonts.c` links the board's set; the swipe screens (`faces.cpp`) draw with the same fonts.

**ESP_TF must be linked as loose objects** (`dot_a_linkage=false` in its library.properties; `setup_toolchain.sh` sets
it). Packed into one archive, its two `common.cc` and two `kernel_util.cc` overwrite each other and symbols such as
`TfLiteTypeGetName` go missing at link time. `build_opt.h` selects ESP-NN's generic optimised C kernels (`-DESP_NN -DCONFIG_NN_OPTIMIZED`); its
assembly kernels exist only for the S3.

## The Cube: ESP32-P4-WIFI6-Touch-LCD-4B

`BOARD=cube ./build.sh` builds for Waveshare's **ESP32-P4-WIFI6-Touch-LCD-4B**: the same P4, C6, ES8311/ES7210, GT911
touch and the same pins as the 3.4C (I2C 7/8, LCD reset 27, backlight 26, touch reset 23, I2S 9-13, PA 53), with a
square 4" **720×720** panel on 2-lane MIPI-DSI (`board_cube.h`). Same FQBN, partition table and flashing commands, with
`build/cube/` in place of `build/orb/`.

Waveshare ships this board with one of two panel controllers, so `display_p4.cpp` asks the panel at start-up:
it reads DCS 0x04 (`38 21 1F` = **ST7703**), otherwise unlocks the JD9365 command pages and reads 0x8D/0x8E
(`93 65` = **JD9365DA**). Anything else falls back to ST7703, as Waveshare's own driver does. The log prints
`[lcd] 4B panel ID .. .. ..: ST7703|JD9365DA`. Each controller gets its own init table (`panel_4b_init.h`) and timing:
ST7703 at 38 MHz pixel clock, JD9365DA at 34.3 MHz, both at 480 Mbit/s per lane. The 4B has no panel power IC (the
3.4C's 0x45).

The screen is square (`SCREEN_ROUND 0`): the swipe screens keep their round layout in the middle; the listening ring
and the camera mark follow the screen edge with rounded corners. The PPA still turns the picture when
`DISPLAY_ROTATION` is 180 (0 on the Cube: its case holds the module as Waveshare's drawing shows it, ports on the
right; set 180 if the picture comes out upside down).

## Speaker processing (orb, cube)

Everything the P4 boards play goes through `speaker_dsp.cpp`: a per-speaker profile (`frs5x`, the default, for the
Visaton FRS 5 X; `nd65` for the Orb Music / Cube Music with a Dayton ND65-4 and two DMA58-PR radiators), a box EQ fitted
from a model of driver and box, loudness, a protective high-pass, an excursion limiter and a peak limiter, with the
volume as a digital gain and the ES8311 DAC volume fixed. The profile is stored in NVS and set over USB with
`SPK PROFILE frs5x|nd65`; `SPK?` shows it. A TAS2780 amplifier module on the Music devices' 9 V rail is found at start
and used instead of the board's amplifier (`SPK AMP auto|int|ext`, `amp_tas2780.cpp`; its register values live in
`tas2780_regs.h`, which the host tests check against the datasheet). Chain, profiles, gain staging, serial commands,
host tests (`dsp_host/build.sh`) and how to retune after measuring: [docs/sound.md](../../docs/sound.md).

## Camera (look)

Both P4 boards take a MIPI-CSI camera on their CSI connector: an **SC2336** (1080p, 1/3", SCCB 0x30; the Orb's sits
upside down in its rim, so `CAMERA_ROTATE_180 1` turns the picture; the Cube's sits the same way above its screen, 1 too). An OV5647 (SCCB 0x36) is found and used too,
with a log line saying so; `CAMERA_SCCB_ADDR` in `board_*.h` names the expected one. `HAS_CAMERA 1` is set for both. `camera_p4.cpp` uses the core's
`esp_video` 2.6.0 / `esp_cam_sensor` 2.7.0 (V4L2 `/dev/video0`, the ISP turns RAW into RGB565), the PPA to scale to a
longest side of about 1024 px, and the P4's hardware JPEG encoder (quality 80). The sensor shares I2C 7/8 with touch
and audio: `esp_video` gets Wire's bus handle instead of opening the port, and it only starts after a plain probe has
found a sensor, so with no camera fitted `camera_init()` returns false at once, hello says `"cam":false`, and the relay
does not offer the look tool.

A picture is only taken when the relay asks (`{"snap":{"id":..}}` during a conversation). The screen shows a white
edge ring and a camera icon while it is taken. The JPEG goes back once as a binary frame `"SNAP"` + id (uint32 LE) +
JPEG, so it is never mistaken for mic audio, and is freed; nothing is stored on the device. Failures go back as
`{"t":"snap_error","id":..,"err":"no camera|capture failed|out of memory|send failed"}`. The camera libraries add
about 0.68 MB to the image (esp_ipa 384 KB, esp_cam_sensor 137 KB, esp_video 86 KB, ISP/CSI/JPEG drivers); build with
`HAS_CAMERA` 0 in `board_*.h` to leave them out.

## The minis: orb-mini and cube-mini (Waveshare ESP32-S3-CAM)

Parts, connections, pin map and case dimensions: [MINIS.md](MINIS.md). Build:

```sh
BOARD=orb-mini ./build.sh     # ST77916 round 1.85", 360 px -> firmware/build/orb-mini/
BOARD=cube-mini ./build.sh    # ST7789 square 1.54", 240 px -> firmware/build/cube-mini/
```

FQBN: `esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,FlashMode=qio,PartitionScheme=custom,USBMode=hwcdc,CDCOnBoot=cdc`
(the core has no entry for this board; it is an ESP32-S3R8 with 16 MB of flash, built as the generic ESP32-S3
module). Table `partitions_s3.csv` (16 MB flash):

| Partition | Offset | Size |
|---|---|---|
| nvs | 0x9000 | 60 KB |
| otadata | 0x18000 | 8 KB |
| app0 (ota_0) | 0x20000 | 6144 KB |
| app1 (ota_1) | 0x620000 | 6144 KB |
| model (wake-word models) | 0xC20000 | 3904 KB |
| coredump | 0xFF0000 | 64 KB |

Two firmware slots with rollback, as on the P4 boards: 16 MB hold the image twice (2.8 MB with Matter on 2026-12-08),
so the minis need no updater app any more. nvs is 60 KB for Matter's fabrics, which puts otadata at 0x18000 and app0
at 0x20000 instead of the core's usual 0xe000 and 0x10000.

The model partition holds the bots' wake-word models ([Wake word](#wake-word)). For the `WAKE_ESPSR=1` fallback it
takes the core's whole `esp32s3-libs/3.3.13/esp_sr/srmodels.bin` (3.3 MB).

What differs from the P4 boards: `io_expander.cpp` (the board's CH32V003: display and touch reset, backlight PWM,
amplifier enable), `display_s3.cpp` (esp_lcd SPI at 40 MHz, on four data lines for the ST77916, own init tables, byte
swap and the 180 degree turn in software), `touch_cst816.cpp` (polled), the audio port in `audio.cpp` (the same ES8311
and ES7210 as the P4 boards, in TDM mode with four slots so the ES7210 also delivers the DAC's output, which is
what the amplifier is given; esp-sr's echo canceller takes that out of the first microphone while something plays,
and the wake word then interrupts a reply, behind the echo guard in [Wake word](#wake-word); volume as a digital gain from -27 to 0 dB in 3 dB steps), `camera_s3.cpp` (esp32-camera, XGA JPEG,
the driver only running for a capture and the sensor powered down through the expander otherwise, the sensor on the
shared I2C bus), two LVGL strips of 20 lines in internal RAM,
and fonts at 18/21/54 px (orb-mini) or 14/16/40 px (cube-mini). Everything on screen scales from the same 360-unit
layout. The cube-mini's module sits upside down in its case, so its `DISPLAY_ROTATION` defaults to 180.

A mini built on the earlier board, a Seeed XIAO ESP32-S3 Sense, uses the same board names (`orb-mini`,
`cube-mini`), so the relay and the image's board check would accept this image for it. Never send it there over the
air: it is built for this board's pins and 16 MB of flash, and that device would need a USB reflash afterwards. Take
such a device off the relay or rebuild it on this board.

Flash over the board's USB-C (hold BOOT while plugging in if the port does not appear). The S3 bootloader is at 0x0:

```sh
P=/dev/cu.usbmodemXXXX; B=build/orb-mini     # or build/cube-mini
esptool --chip esp32s3 --port $P -b 921600 erase-flash            # once: Waveshare's factory layout differs
esptool --chip esp32s3 --port $P -b 921600 write-flash \
  0x0 $B/openhomehub.ino.bootloader.bin \
  0x8000 $B/openhomehub.ino.partitions.bin \
  0x20000 $B/openhomehub.ino.bin \
  0xC20000 $B/wakewords.bin
```

Flash these four files, never a `merged.bin` and never `arduino-cli upload`: both put the firmware at 0x10000, which
on the minis is inside nvs, and the device would not boot. `build.sh` therefore deletes the minis' `merged.bin` and
writes `build/<board>/FLASH.txt` with the offsets for every board.

Later USB updates: `erase-region 0x18000 0x2000` (otadata, so the bootloader starts app0), then
`write-flash 0x20000 $B/openhomehub.ino.bin`.

**OTA and the minis.** As on the P4 boards: hello names the board, the relay keeps one image per board and checks the
image's chip id and its `OPENHOMEHUB-BOARD:<board>;` tag on upload, the device ignores an offer for another board,
writes the image into the other slot, checks the owner's signature and restarts. The new image is confirmed only once
it has connected to the relay (`[ota] ... marked good`, `ota.cpp`): one that never does is rolled back at its next
restart, because updates only come from the relay and an image that cannot reach it could never be replaced over the
air. An update that boots while the relay is away therefore goes back to the previous image if the device restarts
before the relay returns, and the relay offers it again. `BOARD=orb-mini ./ota_push.sh` uploads a mini image.

**Check on the first boot of a mini** (nothing has run on hardware yet; the firmware compiles):

0. Start with the camera supplied with **Waveshare 33699** directly in J2 on the bench. Disconnect USB
   and battery before handling the flex. **Never connect Seeed 114993115 directly** on either board
   revision. [The supply pins conflict](MINIS.md#the-camera).
1. The I2C scan lists 0x15 (touch), 0x18 (ES8311), 0x24 (the I/O expander) and 0x40 (ES7210); `[touch] CST816 chip
   ...` follows.
2. `[lcd] ST77916 ID ... init table A` or `B` (orb-mini) or `[lcd] ST7789` (cube-mini) and a picture with the right
   colours, the right way up. If red and blue are swapped on the cube-mini, flip the BGR bit in `LCD_MADCTL` (board
   header); if the colours look like a negative, drop INVON (0x21) from the init table. Upside down: `DISPLAY_ROTATION`.
3. Taps land under the finger. If not, set `TOUCH_SWAP_XY` / `TOUCH_MIRROR_X` / `TOUCH_MIRROR_Y` in the board header.
4. No pop from the speaker at boot: the amplifier is switched on last, 50 ms after the DAC (`audio_init`).
5. `MIC` level, then `TONE` and `AUDIO?` right after it: the reference's level must be the high one while the tone
   plays, and "chunks cancelled" must count up. If the microphone is the high one, the ES7210's slots come in another
   order: check `echo::extract` in `echo_reference.h` against the captured slot order.
6. The echo reference must not clip (`ECHO_REF_GAIN_DB`, arithmetic in `audio.cpp`). `VOL 10`, `AUDIO?` (clears the
   peak), `TONE`, `AUDIO?`: the "reference peak" must be below 4600 and should be below 2300. `TONE` reaches the DAC
   at -17 dBFS after the speech EQ (8000 x 0.57 = 4590 of 32767), and the loudest reply puts 17 dB more on the
   reference, so 4600 is the clipping point and 2300 leaves 6 dB. Expected: V1.1 at 0 dB 2100 to 4100; V1 at 0 dB
   130 to 260, so set `ECHO_REF_GAIN_DB` 18 there (1000 to 2100). Above 4600 at 0 dB, lower `MINI_DAC_GAIN_DB` by
   the excess (3 dB costs 3 dB of loudness). Then a long reply at `VOL 10` and `AUDIO?`: the peak stays below 32767.
7. `[audio] mic task: N of 8192 stack bytes never used` appears once the canceller has run (and in `AUDIO?`): N
   should be at least 1024; otherwise raise `kMicStackBytes` in `audio.cpp`.
8. `VOL 1`..`VOL 10` for the loudness range; `MINI_DAC_GAIN_DB` moves the whole range.
9. `[wake] slot 0 (orb): loaded`; then say the wake word while a reply plays: `[wake] interrupt`, `[relay] cancel N
   sent=1`, the relay's `{"cancelled":N}`, and the new question is heard and answered (the old reply's end does not
   cut it off). Then tune the echo guard ([Wake word](#wake-word)).
10. Expect `[camera] sensor PID 0x5640`. After pairing, ask the assistant to look at a printed test card
    at 40 cm and again at 1 m. Check for `[camera] 1024x768 JPEG` on each request. Confirm the card is
    legible and oriented correctly with the flex pointing up (`CAMERA_ROTATE_180`). Repeat after RESET.
    Record these results as a baseline for [testing an extension](MINIS.md#fitting-the-matched-camera).

## Wake word

The wake words are microWakeWord models run by TFLite Micro (`wake_tflm.cpp`), several at once: the default bot's
"Okay Nabu" and one per bot the relay trained (relay/README.md, "Bots and wake words"). None is compiled in. They live
in the `model` partition (`wake_store.cpp`: a directory in two copies, then one 96 KB slot per model, 16 slots on
every board). `build.sh` writes `wakewords.bin` with "Okay Nabu" for the first flash; after that the
relay sends models over the WebSocket protocol (`relay_client.cpp`), and the device downloads each from `/ww/bin`,
checks its SHA-256 and the relay's ed25519 signature (`WAKE_PUBKEY` in the generated `ota_pubkey.h`), loads it and
only then reports it. A device updated over the air from an esp-sr build finds no store in that partition and gets
"Okay Nabu" from the relay the same way.

Each model runs every 30 ms with its own tensor arena in PSRAM (about 26 KB for "Okay Nabu"). The relay's per-board
limit (`relay/src/bots.ts` `BOARD_WAKE_LIMIT`: 6 on the P4 boards, 3 on the minis, the default included) keeps the
inference time per 30 ms step well inside one core; `WAKE?` prints each model's score and time per inference, so check
it on the board before raising the limit.

**Echo guard.** The default P4 build listens during music and the minis also listen during replies, so what the echo canceller leaves of the device's own voice
can sound like a wake word and cut a reply off. While the device hears itself, no model fires for the first 700 ms
of a sound (the canceller is still adapting then), and after that a model needs its cutoff plus half of the way from
the cutoff to 1.0 (0.97 becomes 0.985). Tune on the board: `WAKETEST ON`, ask for a long answer and stay quiet; the
peaks marked "(while it speaks)" are the echo. Then say the wake word over a reply and note its peak. The raised
cutoff must lie between the two: `ECHOGUARD <ms> <percent>` tries values until the next boot (`WAKE?` shows them),
and `WAKE_ECHO_HOLD_MS` / `WAKE_ECHO_GAP_PCT` (`EXTRA_FLAGS`, `wake_tflm.cpp`) keep them. A larger percentage cuts
replies off less often and makes interrupting harder. `WAKETEST OFF` ends the test. The wake word over a reply cancels the
reply and opens a new turn at once; `cancel_gate.h` keeps the cancelled reply's late messages and speech from ending
or drowning that turn, and `cancel_gate_host/build.sh` tests it on the Mac (every board uses it, for taps too).

**Pre-roll.** While no turn streams, the microphone keeps its last `PREROLL_MS` (1.5 s) in a ring in PSRAM
(`preroll.h`, `audio.cpp`). A wake word copies the ring in front of the live stream, so the relay gets the name and
the room around it, and the wake message (protocol 3, `relay_client.cpp`) says how long the pre-roll is, how long
before its end the model fired and how long before that its score began to rise (`ScoreTrail` in `preroll.h`, kept
per model in `wake_tflm.cpp`). The relay uses it to start the question where the name ended, to check the name with
its speech-to-text and to pick the clearer of two devices (relay/README.md, "Pre-roll and the wake-word check"). A tap
starts without one. `preroll_host/build.sh` tests the ring and the rise on the Mac.

**Relay screens.** After the idle screens a swipe reaches the pages the relay sends (protocol 4): a title, up to
`SCREEN_ITEMS` items (a big value, a line of text, a list row with a status dot, a bar) and up to `SCREEN_BUTTONS`
buttons, at most `SCREENS_MAX` of them (`config.h`: 8 / 6 / 2 on the P4 boards, 4 / 4 / 1 on the minis). hello
announces the limits and the relay sends no more; a relay that does not know them sends nothing. The device keeps
them in PSRAM (`screens.h`) and draws one at a time (`ui_screens.cpp`); a button sends only the page id and its index
back, and the relay asks the agent the question behind it (relay/README.md, "Extra screens"). They are gone after a
reconnect until the relay sends them again, and the serial log shows `[relay] screen` without their texts.
`screens_host/build.sh` tests the limits and the store on the Mac.

### Stop word

The minis also stop on **"Stopp"** or **"stop"** while they speak or an alarm rings: the answer ends and the device
goes back to idle, an alarm or timer goes quiet (a tap does the same as before). The model is the firmware's own,
not a bot's: `stop_model.h`, trained with this project's wake-word trainer (`tools/wakeword/train.sh --name Stopp
--lang de`; the English voices among its training voices say "stop") and written by `tools/wakeword/embed_stop.py`.
It sits in one more engine slot after the bots' (`kStopSlot` in `wake_tflm.cpp`) and runs only while
`wake_engine_set_stop(true)`, so it costs nothing while the device is idle and cannot start a turn. The echo guard
above applies to it too. `config.h` builds it in (`STOP_WORD`) when the board allows wake-up during replies
(`AUDIO_ECHO_REF`), the TFLM engine runs and `stop_model.h` exists; `EXTRA_FLAGS=-DSTOP_WORD=0` leaves it out.

**How well it hears.** Measured by the trainer on clips no training heard (model.json in the header's comment): 57 %
of "Stopp" from held-out voices, 32 % of them in test rooms and noise, 18 of 27 from the Mac's own voices, 18.5 % of
similar sounding words, and 1.9 false accepts per hour of real read speech (10 h, German and English). That is the
operating point `train.py` picks with `--max-fa 2 --max-near 0.2` (window 20, cutoff 0.44). Its default limits (0.5 false
accepts per hour, 10 % near misses) left 40 % recall and 1 of 27 Mac voices; a word that only listens while the device
speaks or rings can afford more false accepts than a wake word that listens all day. While the device hears itself
the echo guard raises the cutoff (to 0.72 with the defaults), where the held-out recall is about 40 %. A one-syllable
word is hard for a model this size: say it clearly, and tap when it does not hear you. Not yet tried on a device.

To train it again and replace the model:

```sh
tools/wakeword/train.sh --home <dir> --name Stopp --lang de --out <dir>/stop --max-fa 2 --max-near 0.2
python3 tools/wakeword/embed_stop.py <dir>/stop/model.tflite <dir>/stop/model.json > firmware/openhomehub/stop_model.h
```

**Orb and Cube.** The P4 wake engine still pauses during replies. Use a tap to stop them.
Verify [echo cancellation during music](../../docs/sound.md#playback-reference) on hardware before
enabling voice interruption or the stop word on these boards.

Fallback: `EXTRA_FLAGS=-DWAKE_ESPSR=1 BOARD=orb ./build.sh` builds esp-sr WakeNet "Hi ESP" instead (no bots; flash its
`srmodels.bin` to the model partition). It stays only in case TFLite Micro will not run on a board.

## Flashing over USB

The board has two Type-C ports side by side:

- **USB** goes to the P4's own USB Serial/JTAG. Flash through this one. It also carries `Serial` (the logs and the
  serial commands below).
- **USB TO UART** goes to a CH343 bridge on UART0. It can flash too, but it shows only the ROM and bootloader output,
  not the sketch's `Serial`.

First flash on a new board (it replaces Waveshare's factory demo and its partition table):

```sh
P=/dev/cu.usbmodemXXXX
esptool --chip esp32p4 --port $P -b 921600 erase-flash          # once: the factory layout differs
esptool --chip esp32p4 --port $P -b 921600 write-flash \
  0x2000 build/orb/openhomehub.ino.bootloader.bin \
  0x8000 build/orb/openhomehub.ino.partitions.bin \
  0x10000 build/orb/openhomehub.ino.bin \
  0xC10000 build/orb/wakewords.bin
```

Later updates over USB:

```sh
esptool --chip esp32p4 --port $P -b 921600 erase-region 0xe000 0x2000   # clear otadata so app0 boots, also after an OTA
esptool --chip esp32p4 --port $P -b 921600 write-flash 0x10000 build/orb/openhomehub.ino.bin
```

The P4 bootloader sits at **0x2000**, not at 0x0 as on the S3. `esptool` is in
`firmware/.arduino/data/packages/esp32/tools/esptool_py/*/esptool` if it is not on your PATH. If the port does not
show up because a running image hangs, hold BOOT, press RESET, release BOOT, and flash again.

## The ESP32-C6 (Wi-Fi) firmware

The P4 has no radio. The ESP32-C6 module runs Espressif's ESP-Hosted co-processor firmware, and the P4 drives it over
SDIO. Both ends must run the same ESP-Hosted major and minor version. The core 3.3.13 is built with **ESP-Hosted
2.13.1**. Waveshare's factory demo for this board uses ESP-Hosted 1.4.7, so a new board's C6 almost certainly runs
1.4.x and **has to be updated once before Wi-Fi works with this firmware**.

The serial log shows where it stands on every boot:
`[c6] ESP-Hosted host 2.13.1, esp32c6 firmware a.b.c`. The command `C6?` asks again.

1. **Over the link** (if Wi-Fi comes up at all): join Wi-Fi, then send `C6-UPDATE` over USB. It downloads the
   matching image from Espressif (`https://espressif.github.io/arduino-esp32/hosted/esp32c6-v2.13.1.bin`, 1.2 MB),
   checks the server's certificate against the core's CA bundle, writes it into the C6's spare slot over SDIO and
   restarts. A C6 on 1.4.x usually cannot answer the host at all, and then this route is closed.
2. **Over the C6's own UART** (the route for a 1.4.x C6). The board has a 4-pin SH1.0 header **J4 "C6_UART"**:
   1 = C6 TXD, 2 = C6 RXD, 3 = C6 IO9, 4 = GND. Connect a 3.3 V USB-UART adapter with GND to 4 and the data lines to
   1 and 2. If nothing answers, swap the two data lines. Tie IO9 (pin 3) to GND, then power-cycle the board so the
   C6 starts in its ROM download mode. Download the image above, then run:

   ```sh
   esptool --chip esp32c6 --port /dev/cu.usbserial-XXXX --before no-reset --after no-reset read-flash 0 0x400000 c6-backup.bin
   esptool --chip esp32c6 --port /dev/cu.usbserial-XXXX --before no-reset --after no-reset write-flash 0x10000 esp32c6-v2.13.1.bin
   ```

   Then free IO9 and power-cycle the board. This is how owners of Waveshare's ESP32-P4-WIFI6-Touch-LCD-5 updated
   theirs (waveshareteam/ESP32-P4-WIFI6-Touch-LCD-5 issue #13). The 3.4C's C6 partition layout is not documented, so
   keep the backup.

A later core update with a newer ESP-Hosted means one more `C6-UPDATE`. The boot line says when.

## Matter

The minis' images include Matter (Apple Home, Google Home, Alexa, Home Assistant); the P4 boards' only after
`./firmware/build_p4_matter_libs.sh` has rebuilt the core's ESP32-P4 libraries with esp-matter. `build.sh` prints
`matter: in this image` or `not in this image`. Pairing, what each ecosystem shows and the limits: `docs/matter.md`.

For the full-size [hub build](../../docs/hub.md), rebuild the P4 libraries even if you previously enabled Matter.
Look for `hub: Matter On/Off controller and Thread border router included` in the build output.
[Flash the optional H2](../h2/README.md) separately before wiring it. The C6 stays on ESP-Hosted.

## Over the air

Bump `FW_RELEASE` in `config.h`, then per board `BOARD=cube ./build.sh` and `BOARD=cube ./openhomehub/ota_push.sh`
(uploads `firmware/build/$BOARD/openhomehub.ino.bin` to `/fw?board=$BOARD`; `BOARD` defaults to orb).
It needs the OTA token: `OTA_TOKEN` in the environment or Keychain service `openhomehub-relay-ota` here, and the same
value as `otaToken` in the relay's `config.json`. The
relay keeps one image per board and offers a device only the image for the board it names in hello (firmware 0.6
names none and counts as an orb). The device is offered the image on its next connect, downloads it while idle (banner
under the eyes) from `/fw/bin?board=<its board>`, verifies signature and MD5, and restarts into it. The new image
stays on probation until it reaches the relay; if the device restarts before that, the bootloader goes back to the
previous one, and the relay offers the update again. Once a device has updated over the air, flash it over USB only together with the
`erase-region` line above.

Every image carries the tag `OPENHOMEHUB-BOARD:<board>;` (`ota.cpp`). `ota_push.sh` refuses an image whose tag is not the
`BOARD` it uploads for, the relay refuses one whose tag or header chip id (P4 for orb and cube, S3 for the minis) does
not match, and the device ignores an offer for another board, so an Orb image never reaches a Cube. An image built
before the tag existed, or before the project was renamed (tag `DESKORB-BOARD:`), cannot be uploaded any more; build
it again.

**Devices from before the rename.** Firmware 0.7 and older checks the image signature against the manifest's old first
line (`desk-orb-ota-v1`). For its first update use `LEGACY_SIG=1 BOARD=<board> ./openhomehub/ota_push.sh`.
0.8 and newer accept both forms, so later updates need no flag. 0.8 also takes wake-word models signed by either an
old or a new relay; 0.7 takes only the old form and keeps its models until it is updated.

**Devices from the installer** (and any image built without `ota_pubkey.h` keys) take the OTA key the owner's pair
script sent when they paired: `ota_push.sh` signs with that same key (`~/.config/openhomehub/ota-signing.key`). A
release's `openhomehub-<board>-<version>-app.bin` goes up with
`VERSION=<version> BOARD=<board> ./openhomehub/ota_push.sh <file>`; without `secrets.h` it uploads to the relay on this
Mac. A generic image also takes the project's own release images, signed in `release.yml` with the project key, when
they are newer than its firmware: the relay downloads and checks them and offers them once the owner agreed
(`npm run update`, `relay/README.md`). A device that has not paired gets no image at all.

With a `ws://` relay on the LAN the WebSocket and the OTA download are plain HTTP, as is Home Assistant's API: the device
token and the image cross your home network unencrypted, and the MD5 from the relay's offer guards only against broken
downloads. With a `wss://` relay both check the relay's TLS certificate against the CA bundle built into the core
(`RELAY_TLS_VERIFY` in `config.h`).

## Device settings

`config.h`:

- `DISPLAY_ROTATION` (`board_*.h`, override with `EXTRA_FLAGS=-DDISPLAY_ROTATION=…`): the Orb defaults to 180 (its
  case holds the board with the USB-C ports pointing down; 0 when they point up); the Cube defaults to 0 (its case
  holds the module in the panel's own orientation, ports on the right); the minis default to 0. The P4's PPA turns
  the picture while copying it to the panel, and LVGL turns touch to match.
- `CAMERA_ROTATE_180` (`board_orb.h`, `board_cube.h`): 1 on both P4 boards, because both cases hold the camera head
  with its flex pointing up, which turns the picture upside down.
- `AIRPLAY_ENABLED`: 0 (default) leaves the AirPlay 2 receiver (`src/airplay/`, `docs/airplay2/`) out. Build it in with
  `EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=<board> ./build.sh`. ALAC is decoded by our own code; AAC-LC needs
  Espressif's esp_audio_codec, which `setup_toolchain.sh` installs as a precompiled Arduino library. esp_audio_codec
  2.6 supports ESP32-P4 silicon v3 only, so `CHIP_VARIANT=prev3` images get AirPlay without AAC (`AIRPLAY_AAC` 0,
  ALAC streams only).
- `BACKLIGHT_PERCENT`: default 80.
- `ASSISTANT_NAME`: screen and setup hotspot, default "Orb". Keep it the same as the relay's `ASSISTANT_NAME`.
- `UI_LANG_DE`: German screen text and dates, default on.
- `CLOCK_24H`, `TEMP_CELSIUS` and `DEFAULT_TZ` (`CET-1CEST,M3.5.0,M10.5.0/3`, Europe/Berlin).

All screen strings are in `i18n.h`.

The setup hotspot `<name>-XXXX` is WPA2: its password is new on every boot and shown on the screen. The hotspot runs
on the C6 alongside the station (AP+STA), as on the S3.

Commands over the **USB** serial port, one per line:

- turns and sound: `TALK` (as if the wake word was heard), `TAP`, `RING` (test alarm), `TONE`, `CHIME`, `VOL n`,
  `MIC` (two seconds of levels), `MICDUMP` (three seconds as hex), `AUDIO?`, `SPK ...` (`docs/sound.md`);
- wake word: `WAKE?` (per slot: bot, score, cutoff, inference time), `CUTOFF slot x` (until the next boot),
  `ECHOGUARD ms percent` (the echo guard, until the next boot), `WAKETEST ON` / `WAKETEST OFF` (report peaks
  instead of firing);
- Wi-Fi and clock: `WIFI?`, `WIFI-FORGET`, `PORTAL-TEST`, `C6?`, `C6-UPDATE`, `TZ <POSIX TZ>`, `TZ default`, `TZ?`;
- screens: `TIMER secs`, `FACE n` (0 face, 1 analog clock, 2 timer, 3 talk minutes, 4 digital clock, 5 alarm),
  `TALKLEFT min`, `SHOT` (the canvas as `SHOT <w> <h>` and raw RGB565; `tools/screen_grab.py PORT OUTDIR` saves
  every screen as a PNG);
- Full-size hub builds accept `HUB STATUS` and `THREAD STATUS`. See [USB setup](../../docs/hub.md) for the
  remaining commands and credential handling.
- Matter: `MATTER?`, `MATTER-PAIR`, `MATTER-RESET`, `MATTER-OFF`, `MATTER-ON` (`docs/matter.md`);
- Home Assistant: `HA?`, `HA <url> <token>`, `HA off`, `HA default` (`docs/home_assistant.md`);
- pairing: `PAIR?` (paired or not, the relay's address, the pinned identity's fingerprint, whether a token is set; never
  the token), `PAIR-FORGET` (drops the token, the address and the pinned keys and restarts into pairing; the setup
  page's "forget the pairing" box does the same).

See [device benchmarks](../../docs/benchmark.md) for the USB counters (`BENCH RESET`, `BENCH?`, `BENCH STOP`)
and the Mac speaker test. `WAKE?` reports each detector's exact peak, cutoff and number of runs since the
previous query. Choose the matching loaded model with `--slot` when testing multiple wake words.

## Playback reference on Orb and Cube

The default P4 build uses four slots to record the ES8311 output on MIC3 alongside the microphone.
Check the reference with `AUDIO?` and `TONE`, then compare wake accuracy during music with the
two-slot baseline (`EXTRA_FLAGS=-DP4_ECHO_REF=0`). See the [signal path and bench procedure](../../docs/sound.md#playback-reference).

## Verified so far by compiling only

The board had not arrived when this port was written. `./build.sh` compiles and links both wake-word paths (the
TFLM models and the `WAKE_ESPSR=1` esp-sr fallback), and the partition table and image headers were checked with `gen_esp32part.py`
and `esptool image-info`. Nothing has run on hardware yet.

Check these on the first boot, in the order the log prints them:

1. The I2C scan should list 0x14 or 0x5D (touch), 0x18, 0x40 and 0x45.
2. `[lcd] JD9365 ID ...` and a picture.
3. The picture's orientation against the USB-C ports.
4. The `[touch]` line, and whether taps land where the finger is.
5. Backlight level.
6. TONE and MIC; `SPK?` (speaker profile, DSP cycles per sample) and the voltmeter check in docs/sound.md.
7. `[c6]` versions and Wi-Fi.
8. `[wake] slot 0 (orb): loaded`.
9. With a camera: `[cam] mode ...` lines and `[cam] SC2336|OV5647 ready`, then "what do you see?" and the
   `[cam] picture .. sent=1` line. Without one: `[cam] no camera sensor ...` and no look tool.

On the Cube also: the `[lcd] 4B panel ID` line (which controller this batch has), a stable picture with no shift or
flicker (the DPI timings are Waveshare's, untested here), and the I2C scan without 0x45. The camera code, the Cube's
panel and the per-board OTA on the device have only been compiled, not run.
