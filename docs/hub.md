# Matter control and Thread on the full-size devices

Orb, Cube and their Music versions use the same P4 firmware for three separate jobs. This is a prototype.
The firmware and mechanical models have been checked without a physical radio, lamp or printed case.

| Job | What you need |
| --- | --- |
| Let a home app control the speaker | [Matter over Wi-Fi](matter.md). This also works on the two Minis. |
| Turn an approved light on or off from the P4 | The speaker and light on the same Matter fabric, with permission on the light. No extra radio for Wi-Fi lights or when you already have a Thread border router. |
| Route IPv6 between an existing Thread network and Wi-Fi | One internal H2 radio, the network's Active Operational Dataset and the P4 hub build. No separate computer for routing. |

The P4 sends Matter commands using its own operational credentials. An existing administrator still commissions devices
and grants access. This firmware does not create a Matter fabric, scan QR codes for new accessories, or generate a new
Thread network. A border router alone grants no Matter permissions. If your home app hides the dataset or the access
control list, keep its existing router and use [Home Assistant](home_assistant.md) for voice control.

## Hardware

Use **one headerless [Waveshare ESP32-H2-Zero](https://docs.waveshare.com/ESP32-H2-Zero)** per router,
four short insulated leads and a removable 1 mm nonconductive foam pad. The P4 runs OpenThread. The onboard C6
continues to run ESP-Hosted for Wi-Fi. This follows [Espressif's P4 and H2 arrangement](https://github.com/espressif/esp-thread-br/blob/main/examples/basic_thread_border_router/README_esp32p4.md)
with different UART pins for these displays. There is no permanent USB cable, hub or second power supply.

1. With the radio separate, [build and flash the H2 radio firmware](../firmware/h2/README.md).
   Unplug its USB cable before connecting any leads. Power down the display board too.
2. Check the connector number and orientation against the [round board schematic](https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-XC/ESP32-P4-WIFI6-Touch-LCD-XC-Schematic.pdf)
   or [square board schematic](https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-4B/ESP32-P4-WIFI6-Touch-LCD-4B.pdf).
   The numbers below are **physical header pins**. Use 3.3 V UART logic, 460800 baud, 8N1, no flow control.

| Display signal | Orb / Orb Music J8 | Cube / Cube Music P2 | H2 pad |
| --- | ---: | ---: | --- |
| Regulated 5 V | 38 | 2 | 5V |
| Ground | 36 | 14 | GND |
| UART1 TX, GPIO47 | 3 | 10 | RX, GPIO23 |
| UART1 RX, GPIO48 | 7 | 12 | TX, GPIO24 |

3. On Orb Music branch from the existing 5 V buck output and ground at J8. Never connect the H2 to the
   9 V amplifier rail. Keep the antenna end free of wire, metal and adhesive. Insulate exposed joints.
   Check the 5 V rail under speaker load and test with the case open before attaching the pad.
4. See the mounting views for [Orb](../case/orb/README.md#optional-thread-radio),
   [Orb Music](../case/orb-music/README.md#optional-thread-radio), [Cube](../case/cube/README.md#optional-thread-radio)
   and [Cube Music](../case/cube-music/README.md#optional-thread-radio). Disconnect all four leads before servicing
   the radio over USB. The P4's firmware updates leave the H2 alone.

## Start the border router

Follow the [firmware build guide](../firmware/openhomehub/README_BUILD.md). Rebuild the P4 libraries with
`firmware/build_p4_matter_libs.sh` even if an older Matter-only build is installed. Build `BOARD=orb` or
`BOARD=cube` and look for `hub: Matter On/Off controller and Thread border router included`. The stock P4 core
and the Minis omit these controls. Complete normal Wi-Fi setup and relay pairing first.

Use the P4 USB console at 115200 baud with a newline after each command. Disable terminal logging and local echo.
The **Active Operational Dataset** contains the Thread network key. Obtain it from your existing network administrator
as a complete hex TLV string. Paste it directly into the console after `THREAD JOIN `, on the same line, with no
spaces in the hex. Keep it out of shell history, screenshots, voice requests and relay configuration.

- `THREAD STATUS` shows off or the OpenThread role. Wait for child, router or leader. A role alone does not prove routing.
- `THREAD OFF` disables startup and restarts the P4, retaining the dataset. `THREAD ON` reuses it.
  Turn Thread off before changing networks. The first boot never probes for a radio.
- `THREAD FORGET` disables startup, erases OpenThread state and restarts. Keep the H2 connected and Wi-Fi up for this.
  Forgetting a relay or resetting Matter leaves Thread credentials intact.

A missing or incompatible radio can restart the P4. Firmware disarms automatic startup before each attempt.
If startup fails, check the H2 image and crossed UART wires before trying again. A successful start saves the
startup preference unless the console reports otherwise.

## Authorize a light

1. Commission the P4 and the light on the same fabric. In the fabric administrator, find the P4's node ID, the
   light's node ID and its On/Off endpoint. Give the P4 node CASE **Operate** access on the light, scoped to
   cluster 0x0006 and that endpoint. Preserve existing ACL entries. Avoid locks, heaters and safety equipment.
2. `HUB STATUS` reports the number of saved targets and the P4's local fabric indices. Use the index for the
   correct fabric. Indices are local to each device. If several are listed, confirm the mapping with the administrator.
3. Enter `HUB ADD desk 1 2a 1` for the example alias desk, fabric index 1, node 0x2a and endpoint 1. Substitute
   your values. Use decimal for index and endpoint, hexadecimal without a prefix for the node. Up to eight aliases
   are allowed, each 1–32 lowercase letters, digits or hyphens, beginning with a letter or digit.
4. Try `HUB ON desk` and `HUB OFF desk`. An accepted command means the accessory acknowledged it. Check the lamp
   itself. `HUB REMOVE desk` removes one entry and `HUB CLEAR` removes all. Re-pairing the relay or resetting Matter
   clears the list. Revoke the ACL separately to withdraw permission at the light.

After setup the P4 handles USB commands and routing locally, even with the relay offline. Voice still goes through
OpenCode. A paired relay receives only the aliases and offers `list_matter_switches` and `set_matter_switch`.
Each command requests an explicit state. A timeout is inconclusive, so check the device before another attempt.

## Bench verification before relying on it

Test a spare light on an isolated network. Verify denial before granting the ACL and after revoking it. Confirm
switching from USB, then from voice. Check an IPv6 path from a separate Wi-Fi host to a Thread endpoint with this
P4 as the only border router. Repeat after a cold start, a Wi-Fi interruption and a relay shutdown. Confirm that
routing stops with `THREAD OFF`. Check free heap, NVS writes, audio dropouts and radio range with the case closed.
