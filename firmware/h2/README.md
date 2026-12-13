# Thread radio for the full-size Orb and Cube

Use the [Waveshare ESP32-H2-Zero](https://docs.waveshare.com/ESP32-H2-Zero) with 4 MB flash and no soldered headers.
Its radio firmware runs OpenThread's radio co-processor (RCP) on the H2. The P4 must run the border router and
Matter controller separately. The existing ESP32-C6 stays on Wi-Fi. Never flash this image to the C6 or display board.

See [P4 wiring and setup](../../docs/hub.md) for the header pins and the network prerequisites.

## Build

Use the ESP-IDF commit pinned in [the P4 library build](../build_p4_matter_libs.sh). The first checkout and
toolchain installation need internet access. With [the ESP-IDF prerequisites](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32h2/get-started/linux-macos-setup.html)
installed, run from the repository root in a fresh shell. Choose an unused directory for the SDK.

```sh
sdk="$HOME/esp/openhomehub-idf"
git clone --branch release/v5.5 --single-branch https://github.com/espressif/esp-idf.git "$sdk"
git -C "$sdk" checkout --detach a45de8ccca14543ede6e6342f1e16931a9c601ac
git -C "$sdk" submodule update --init --recursive
"$sdk/install.sh" esp32h2
. "$sdk/export.sh"
firmware/h2/build.sh
```

With the SDK already installed, repeat only the last two lines. The script builds the pinned
[ESP-IDF ot_rcp example](https://github.com/espressif/esp-idf/tree/a45de8ccca14543ede6e6342f1e16931a9c601ac/examples/openthread/ot_rcp)
in a fresh directory, without downloading any extra components. It checks the radio, UART, console and flash
settings before publishing `firmware/build/h2/openhomehub-h2.bin`. The image includes the bootloader, partition
table and application. The build timestamp in the radio version comes from the SDK commit.

## Flash the H2 separately

1. Power down the speaker. Disconnect **all four** harness wires from the H2, including ground and both serial lines.
   The [H2 schematic](https://files.waveshare.com/wiki/ESP32-H2-Zero/ESP32-H2-Zero-Schematic.pdf) shows the 5 V pad
   on the USB supply rail. Connecting USB with the harness in place could backfeed the speaker.
2. Connect only the H2 to the computer with a USB-C data cable. If necessary, hold BOOT, tap RESET and release BOOT
   to enter download mode. Identify the port that appeared for this board.
3. In the activated SDK shell, set `PORT` to that serial port and run the following command. This replaces the
   H2 firmware and clears the storage covered by the merged image. Check that esptool reports a verified write.

```sh
python -m esptool --chip esp32h2 --port "${PORT:?Set PORT to the H2 serial port}" write_flash 0x0 firmware/build/h2/openhomehub-h2.bin
```

4. Unplug USB before reconnecting the harness. The radio has its own regulator. Use the speaker's regulated 5 V
   supply and **3.3 V logic**. Keep the 3V3 pad disconnected. Never use the Music amplifier's 9 V rail.

| P4 signal | H2 pad |
| --- | --- |
| 5 V | 5V |
| Ground | GND |
| GPIO47 TX | RX (UART0 GPIO23) |
| GPIO48 RX | TX (UART0 GPIO24) |

The link carries Spinel at 460800 baud, 8 data bits, no parity, one stop bit and no flow control. On the bench,
verify that the host reads the H2 radio version after a cold start. A successful flash alone says nothing about
Thread attachment or Matter pairing. Updates use the same manual procedure because the harness omits BOOT and RESET.
