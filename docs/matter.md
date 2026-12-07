# Matter

The Orb, the Cube and both minis can join Apple Home, Google Home, Amazon Alexa and Home Assistant as a Matter
accessory over Wi-Fi. A controller can then mute the device, set its volume, and use a press on its screen as a button
in automations. This page covers what each ecosystem shows, how to pair, the limits, how it was built, and (at the
end) a recommendation for controlling the home by voice.

**Status: compiled, not run.** None of this has run on hardware. All four boards build with Matter. The minis need
nothing extra. The P4 boards (Orb, Cube) need the core's ESP32-P4 libraries rebuilt with esp-matter once per machine
(`firmware/build_p4_matter_libs.sh`, Docker, about an hour; see "The P4 boards" below). Without them the P4 image
builds without Matter and `matter_available()` is false.

## What the device exposes

| Endpoint | Matter device type | Clusters | Firmware meaning |
|---|---|---|---|
| 1 | Speaker (0x0022) | On/Off, Level Control, Identify | On = sound on, Off = muted. Level 1-254 maps to the 10 volume steps. Identify plays the chime. |
| 2 | On/Off Plug-in Unit (0x010A), "Sound" | On/Off | The same mute, for ecosystems that have no Speaker type |
| 3 | Generic Switch (0x000F), momentary | Switch (MS feature) | Hold the screen at least 1 s and let go before 5 s: one short press |

Volume, mute and the press go both ways. A change on the device (voice `set_volume`, AirPlay later, the controller)
is reported to every controller, and a controller's change goes through the same `audio_set_volume_level()` path as
the voice tool. Mute is new in this firmware (NVS `audio/mute`): the speaker path goes silent, but alarms, timers and
the RING test always sound (`audio_mute_bypass`).

The volume mapping is `matter = ((level + 1) * 254 + 5) / 10` and back with rounding, so every Matter level lands on
one of the 10 steps (1 → step 1, 254 → step 10). A slider in a controller app therefore moves in 10 notches.

## What each ecosystem shows

| Ecosystem | Shows | Works | Missing |
|---|---|---|---|
| **Apple Home** (iOS/iPadOS 16.1+, a home hub for remote and automations) | "Sound" as an outlet (endpoint 2), the Generic Switch as a stateless button | Mute on/off, button automations (single press) | The Speaker endpoint and volume: Apple Home lists no Matter speaker category. The device shows as "Uncertified Accessory" during pairing. |
| **Google Home** | Speaker (volume, mute), the "Sound" plug | Volume slider, mute, "Hey Google, set Orb volume to 50 %" | Generic Switch is not a supported Google device type, so the screen button does nothing there. The test vendor ID needs a developer project (below). |
| **Amazon Alexa** | The "Sound" plug (PowerController), the Generic Switch as a button (SimpleEventSource) | "Alexa, turn off Orb Sound", routines triggered by the screen press | Speaker: not a supported Matter category on Alexa. An uncertified-device prompt appears. |
| **Home Assistant** (Matter integration + Matter Server) | All three endpoints: a media player (mute since 2025.11, volume since 2026.1), a switch, an event entity for the button | Everything above | "Uncertified Accessory" warning on pairing, IPv6 and mDNS needed on the LAN |

Sources: Apple's supported accessory list (support.apple.com/102135) has no speaker category; Google's supported device
types list Speaker with volume and on/off; Amazon's Matter category list maps Generic Switch and On/Off Plug-in Unit but
has no speaker; Home Assistant added Matter speaker mute and volume in 2025.11/2026.1. Links in "Sources".

## Pairing

The device shows its own setup code. There is no sticker: each device draws a random passcode and discriminator on
the first start (spec rules: no 00000000, 11111111 ... 99999999, 12345678, 87654321) and keeps them in NVS `matter`.

When the code appears:

- **First start after flashing, not yet added anywhere:** the card (QR code plus the 11-digit manual code as
  `1234-567-8901`) appears on its own as soon as the 15-minute commissioning window opens, and goes away when an
  ecosystem has added the device or the window closes. A tap closes it early.
- **On request:** hold the screen 5 s, or ask the assistant ("show the Matter code"; voice tool `show_matter_code`,
  the card appears when the conversation ends), or send `MATTER-PAIR` on the USB serial port. Each opens a new
  15-minute window. On a device that is already added, this window is for adding a second ecosystem (multi-admin).
- `MATTER?` on serial prints the state, the fabric count and both codes.

Steps:

1. Put the device on Wi-Fi with its own setup page first (as before). Matter here is commissioned **on-network**: the
   phone finds the device over mDNS (`_matterc._udp`) on the same LAN, so the phone must be on the same network.
2. Apple Home: + → Add Accessory → scan the QR code → "Add Anyway" for the uncertified accessory.
   Google Home: + → Device → Matter-enabled device (needs the developer project, see below).
   Alexa app: + → Device → Other → Matter → scan.
   Home Assistant: Settings → Devices & services → Add Integration → Matter → "Add Anyway".
3. To add a second ecosystem, either share from the first app (Apple: accessory settings → Turn On Pairing Mode;
   Google: device settings → Linked Matter apps & services; Home Assistant: Matter device → Share device) or hold the
   screen 5 s on the device and scan the new code. Up to 5 fabrics; Apple Home uses 2 of them.

**Matter factory reset** (removes the device from every ecosystem; Wi-Fi, volume, alarms and settings stay): open the
card (hold 5 s), then hold the card itself for 10 s; or `MATTER-RESET` on serial. The device restarts with a new
commissioning window. `MATTER-OFF` / `MATTER-ON` on serial switch Matter off and on (NVS, applied after a restart).

### BLE vs on-network

`MATTER_BLE` (default 0, `matter_accessory.cpp`) decides whether the device also advertises over Bluetooth LE. It is
off because every board joins Wi-Fi through its own captive portal first, so ecosystems find it on the network
("on-network" commissioning: DNS-SD `_matterc._udp`). That leaves the NimBLE host and its internal RAM unused
until someone needs it. Turn it on if an app insists on BLE (some Alexa flows prefer BLE; Amazon's best-practice page
expects BLE for new devices and DNS-SD for already-joined ones).

- Minis (ESP32-S3): BLE is on the chip, CHIPoBLE is compiled into the core's libraries.
- Orb and Cube (ESP32-P4): the P4 has no radio; Arduino runs a NimBLE host on the P4 with the controller on the
  ESP32-C6 over ESP-Hosted. esp-matter's own P4 examples use CHIPoBLE that way (`sdkconfig.defaults.esp32p4`), but the
  Arduino Matter library's BLE memory handling (`claimBleMemory` in `Matter.cpp`) only compiles for chips with a native
  BT controller (`SOC_BT_SUPPORTED`). The rebuilt P4 libraries therefore leave CHIPoBLE out: the P4 boards commission
  on-network only, and `MATTER_BLE` has no effect there.

### Uncertified-device warnings

The device uses Matter test credentials: test vendor ID 0xFFF1, product ID 0x8000, the example Device Attestation
Certificate built into connectedhomeip, and a test Certification Declaration. That is what every DIY and development
Matter device does; only a CSA member with a certified product gets production credentials. Effects:

- **Apple Home:** "Uncertified Accessory" dialog → Add Anyway. Works.
- **Home Assistant:** same dialog → Add Anyway. Works.
- **Google Home:** test VIDs 0xFFF1-0xFFF4 are only accepted from a Google account that has a Matter integration for
  that VID/PID in the Google Home Developer Console (developers.home.google.com, "Create a Matter integration", free).
  Without it the app refuses the device.
- **Alexa:** a "not Matter certified" prompt; most Echo devices continue. Some users report failures with test VIDs on
  certain Echo models. If it fails, pair it with Home Assistant or Apple first and share it to Alexa.

Device identity as shown in the apps: vendor "OpenHomeHub (DIY)", product "OpenHomeHub Orb" / "OpenHomeHub Cube" /
"OpenHomeHub Orb Mini" / "OpenHomeHub Cube Mini", name = the assistant name, serial = the Wi-Fi MAC, software version = `FW_VERSION`.

## Limits

- **Volume has 10 steps**, controllers see 254 levels. Small slider moves can snap back to the nearest step.
- **Mute vs alarms:** an alarm, timer or RING is always audible, even when a controller has muted the device.
- **Speaker type support is thin:** only Google and Home Assistant render it. Apple and Alexa see the mute plug only.
- **Screen button** reaches Apple, Alexa and Home Assistant automations, not Google.
- **5 fabrics** (`CONFIG_MAX_FABRICS=5`). Apple uses two.
- **mDNS budget:** the ESP mdns component holds 10 services (`CONFIG_MDNS_MAX_SERVICES`). Matter needs one
  commissionable service while a window is open and one operational service per fabric (up to 5); AirPlay needs two
  (`_airplay`, `_raop`). 1 + 5 + 2 = 8 fits.
- **IPv6:** Matter needs link-local IPv6; `net.cpp` enables it before `WiFi.begin` in Matter builds. Routers that
  filter multicast between Wi-Fi and wired break discovery for every Matter device, not just this one.
- **Matter is local only.** Remote control and automations go through each ecosystem's hub (Apple home hub, Google
  Nest hub, Echo, Home Assistant).
- **Certification:** not certified, cannot be without CSA membership and testing. Fine for one's own home.

## Coexistence with AirPlay (`AIRPLAY_ENABLED`, off by default)

Both use the ESP `mdns` component (espressif/mdns 1.15.1 in the core). connectedhomeip's ESP32 DNS-SD code
(`src/platform/ESP32/ESP32DnssdImpl.cpp`) calls `mdns_init()` and gives up if it does not return `ESP_OK`, calls
`mdns_hostname_set()` with its own MAC-based host name on every publish, and removes only its own services. So:

1. **Matter starts first.** `setup()` calls `matter_begin()` and then `airplay_begin()`. AirPlay's `mdns_publish()`
   accepts `ESP_ERR_INVALID_STATE` from `mdns_init()` (already initialised by Matter) and sets its own host name only
   when its `mdns_init()` call returned `ESP_OK`, that is when Matter is off.
2. **One host name.** Whoever calls `mdns_hostname_set()` last wins (CHIP calls it on every re-advertise). Both
   services' SRV records point at that host name and it resolves to the same addresses, so AirPlay keeps working; the
   AirPlay `orb-XXXXXX.local` name may be replaced by the 12-hex-digit Matter one.
3. **No `mdns_service_remove_all()` and no `mdns_free()`.** AirPlay (`src/airplay/esp/airplay_esp.cpp`) removes only
   its own `_airplay._tcp` and `_raop._tcp` services (`mdns_service_exists` / `mdns_service_remove`), in
   `mdns_publish()` and `mdns_stop()`, so Matter's `_matter._tcp` / `_matterc._udp` records are never touched.
   `matter_dnssd_refresh()` (re-advertise Matter's services on the CHIP thread) stays for any other mdns user.
4. **Volume:** the AirPlay sender's slider sets only the music gain inside the receiver, not the device volume, so
   Matter controllers do not see it; Matter's volume and mute are the device's own and apply to AirPlay music too.
5. **Flash:** the minis' new single 6.2 MB slot leaves about 2.39 MB free after Matter, plenty for the AirPlay receiver
   (the AirPlay spec budgets roughly 400 KB on the minis).

## Flash, RAM, and the minis

Measured from the builds (`firmware/build.sh`, core 3.3.13):

| Board | Image without Matter | Image with Matter | App slot |
|---|---|---|---|
| orb-mini | 3,207,072 B | 4,099,296 B | 6,488,064 B (one slot + updater) |
| cube-mini | 3,206,496 B | 4,098,688 B | 6,488,064 B |
| orb (P4) | 4,083,488 B | 4,866,592 B | 6,291,456 B (two OTA slots, unchanged) |
| cube (P4) | 4,083,520 B | 4,866,624 B | 6,291,456 B |

(2026-12-06, after the merge with main; "without Matter" is main before the merge. With `AIRPLAY_ENABLED=1` as well:
orb 5,236,832 B, orb-mini 4,436,608 B.)

Matter adds about 0.89 MB of flash on the S3 and 0.78 MB on the P4 (the P4 build has no CHIPoBLE). On the P4,
static internal RAM with Matter is 152 KB of the 320 KB arduino-cli reports (`.dram0.bss` 129 KB), out of 768 KB HP
SRAM; that board has 32 MB PSRAM for the rest. Static internal RAM on the mini grows by 62 KB (`.dram0.bss` 68.7 →
129.5 KB) and IRAM by 24 KB; `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096` sends larger runtime allocations to PSRAM.
Runtime heap use (CHIP's sessions, the commissioning window, BLE if enabled) has not been measured: check `MATTER?`,
`AUDIO?` and the free-heap log on the first boot of a mini, especially during a voice session while a controller
subscribes.

### The minis' partition change (OTA kept working)

The old mini table had two 3776 KB OTA slots. A Matter image is 4.1 MB, and two 4.1 MB slots plus the 512 KB wake-word
partition do not fit in 8 MB (2 × 4.1 + 0.5 + 0.1 > 8). Options considered:

- Drop the wake-word model partition: no, the minis' "Hi ESP" wake word lives there.
- Compress the image or delta OTA: the bootloader cannot run a compressed app, and a delta still needs a target slot.
- **Chosen: one firmware slot plus a small updater app** (`firmware/updater/updater.ino`, 1.06 MB in a 1.13 MB factory
  slot). The firmware gets the relay's OTA offer as before; with one slot it stores the offer in NVS `ota` and boots
  the updater, which joins the saved Wi-Fi, downloads the image from the relay over TLS (core CA bundle) into app0,
  checks MD5 and the image hash, and boots it. The new firmware marks itself good as before (relay reached, or 2
  minutes). If it never comes up, the bootloader rolls back to the updater, which keeps fetching the relay's image
  (2 minutes, doubling to 6 hours) until a good one runs: push a fixed image and the mini repairs itself.

The risk compared with two slots: while the updater writes app0 there is no runnable firmware. A power cut there
leaves the updater, which retries on the next boot, so the device does not brick, but it is offline until the
download completes. The P4 boards keep two OTA slots.

A requested update that fails three times in the updater is dropped: its version is stored as NVS `ota/failed` and the
firmware ignores offers of that version for 24 hours (`ota.cpp`), and the stale size and MD5 are cleared, so a relay
image that changed in the meantime is fetched as after a rollback. The P4 boards use the same 24-hour skip when their
own download fails.

The new table grows nvs from 20 KB to 60 KB (Matter keeps up to 5 fabrics' certificates, ACLs and keys there, next to
Wi-Fi and the settings); otadata moves to 0x18000 and the updater to 0x20000; nvs keeps its start and model, app0 and
coredump their offsets. A mini on an older table needs one USB flash with the new partition table (an OTA cannot
change it), erasing 0xe000-0x18000 first so nvs keeps its data: `firmware/openhomehub/README_BUILD.md`. The P4 boards
keep their 20 KB nvs (moving it would move app0); `MATTER?` prints how full it is.

## The P4 boards

Arduino-ESP32 3.3.13's precompiled ESP32-P4 libraries do not include esp-matter (lib-builder's
`main/idf_component.yml` excludes the P4), and the Arduino Matter library only compiles when
`CONFIG_ESP_MATTER_ENABLE_DATA_MODEL` is set. Espressif has announced no plan for Matter on the P4 in Arduino
(discussion #11965 only says it is not supported). esp-matter itself supports the P4 with an ESP32-C6 over ESP-Hosted.

`firmware/build_p4_matter_libs.sh` rebuilds the P4 libraries with Espressif's lib-builder in Docker at exactly the
versions the stock libraries were built from (lib-builder c26041d, ESP-IDF a45de8ccca1, arduino-esp32 3.3.13, every
managed component pinned from the stock `versions.txt`), plus esp-matter 1.5.1, the same version the S3 libraries
carry. It swaps them into the local toolchain (`--restore` puts the stock ones back). Patches it applies, all in
`firmware/p4_matter_patch.py`:

- esp_matter enabled for the P4, as a local copy of the registry release (SHA-256 pinned).
- In that copy, esp_matter's `esp_wifi_remote ^0.7.0` requirement is relaxed to `>=0.7.0`: every published esp_matter
  (up to 1.6.1) pins 0.7 for the P4, but the core uses esp_wifi_remote 1.6.5 with esp_hosted 2.13.1, which the C6
  firmware matches. connectedhomeip itself only calls the esp_hosted v2 API.
- The local copy lives in `components/espressif__esp_matter`, the registry's component name, so that lib-builder's
  own fix for connectedhomeip's closure-control cluster under GCC 14 (`patches/matter_closure_patch.h`) and the
  arduino component's link to esp_matter both apply.
- `CONFIG_ESP_INSIGHTS_ENABLED` off: esp_matter pulls in esp_insights, which would switch the Arduino Insights library
  on, but arduino's manifest leaves esp_insights out on the P4.
- esp_matter's esp_insights dependency dropped on the P4: it only feeds connectedhomeip's optional tracing (off, as
  on the S3) and drags in the RainMaker components, which would switch the Arduino RainMaker library on.
- CHIPoBLE off (see "BLE vs on-network"). Only the v3 silicon variant (`esp32p4`, what `arduino_env.sh` builds for),
  32 endpoints.
- GitHub fetches inside the container use git protocol v0 (GitHub answered the container's git 2.43 v2 fetches with
  401).

The result was checked against the stock `versions.txt`: ESP-IDF, esp_hosted 2.13.1, esp_wifi_remote 1.6.5, mdns
1.15.1 and the other 26 pinned components are identical. Two differences remain: arduino-esp32 is the `3.3.13` tag
(d5dda5840) instead of the deleted `idf-release/v5.5` branch commit, and TinyUSB is whatever master is when the script
runs (lib-builder always pulls it; the stock build used ad7c83db8). The P4 boards use the USB-Serial-JTAG port
(`USBMode=hwcdc`), not TinyUSB.

`build.sh` prints `matter: in this image` or `not in this image` after every build.

## Controlling the home by voice

The question: should the device itself switch lights and other things when asked ("turn off the living room light")?
Three ways were considered. **Built: option B, Home Assistant**, with one change: the device itself calls Home
Assistant on the local network instead of the relay, so Home Assistant needs no internet access
([`home_assistant.md`](home_assistant.md)).

**A. Make the device a Matter controller (multi-admin).** esp-matter has a controller component and example. But a
controller only sees devices commissioned into its own fabric. Each lamp would have to be shared to the orb one by one
from Apple/Google/Alexa (Matter multi-admin), the orb would need to keep a device list, names and rooms itself, and
non-Matter devices (Hue behind a bridge, Zigbee, cloud devices) stay out of reach. Espressif documents the controller
example as a commissioner that uses test certificates and a local root CA "intended for testing only", with a
32-node registry and one pending request per object. Matter 1.4's Fabric Sync and 1.6's shared fabrics are meant to
ease multi-admin, but they target bridges and hubs, not a small speaker. It would also cost the RAM of a second
Matter role on the minis. Verdict: a lot of firmware for a worse result than any hub.

**B. Home Assistant (built, through the device rather than the relay; see above).** The relay already gives the voice model tools (`set_volume`,
`set_alarm`, ...). Add one tool, e.g. `home_control(text)`, that forwards the sentence to Home Assistant's
conversation API (`POST /api/conversation/process` with a long-lived token, the reply's `speech.plain.speech` is
spoken back) or uses HA's built-in MCP server (`/api/mcp`, since 2025.2). Home Assistant then handles every device it
knows (Matter, Zigbee, Hue, cloud integrations), names, rooms and areas, and limits access to the entities exposed to
Assist. The firmware does not change. When this was decided the relay ran in the cloud and would have needed a way into
Home Assistant (Nabu Casa or a tunnel); calling it from the device avoided that. Without Home Assistant this option
does not exist.

**C. Let the agent do it.** The relay now hands questions to an agent of the owner's choice. An agent with its own
smart-home access (an MCP server for Home Assistant, for example) can switch things itself, but that depends on the
agent's setup, so `home_control` stays the built-in way.

## Third-party code

esp-matter (Espressif, Apache-2.0), connectedhomeip (Project CHIP authors, Apache-2.0) and the Arduino Matter library
(arduino-esp32, Apache-2.0) are linked from the core's precompiled libraries; `NOTICE` lists them. No Matter source
is copied into this repository; the P4 build fetches it.

## Sources

- Arduino-ESP32 Matter library: https://github.com/espressif/arduino-esp32/tree/master/libraries/Matter and its
  README (minimal sketch about 2.6 MB of flash).
- Arduino Matter on the P4: https://github.com/espressif/arduino-esp32/discussions/11965 (not supported).
- esp-matter on the P4 with ESP-Hosted: https://docs.espressif.com/projects/esp-matter/en/latest/esp32p4/developing.html,
  https://project-chip.github.io/connectedhomeip-doc/platforms/esp32/esp_hosted.html,
  https://github.com/espressif/esp-matter/blob/main/examples/light/sdkconfig.defaults.esp32p4
- esp_matter registry versions and dependencies: https://components.espressif.com/components/espressif/esp_matter
- esp32-arduino-lib-builder: https://github.com/espressif/esp32-arduino-lib-builder
- Apple Home accessory categories: https://support.apple.com/en-us/102135
- Matter on Apple platforms (Generic Switch momentary only, supported types):
  https://project-chip.github.io/connectedhomeip-doc/guides/darwin.html
- Google Home supported Matter device types: https://developers.home.google.com/matter/supported-devices
- Google test VIDs need a Developer Console integration: https://developers.home.google.com/matter/integration/create
- Alexa supported Matter categories:
  https://developer.amazon.com/en-US/docs/alexa/smarthome/supported-matter-device-categories.html
- Alexa commissioning best practices (BLE, DNS-SD, multi-admin):
  https://developer.amazon.com/en-US/docs/alexa/smarthome/best-practices-commission-matter.html
- Controller compatibility matrix (Speaker not in Apple/Alexa, test VID behaviour on Echo):
  https://riddix.github.io/home-assistant-matter-hub/guides/controller-compatibility
- Home Assistant Matter integration (uncertified devices, IPv6/mDNS): https://www.home-assistant.io/integrations/matter
- Home Assistant Matter speaker support (mute 2025.11, volume 2026.1):
  https://github.com/orgs/home-assistant/discussions/348
- Home Assistant conversation API: https://developers.home-assistant.io/docs/intent_conversation_api/
- Home Assistant MCP server: https://www.home-assistant.io/integrations/mcp_server/
- esp-matter controller (test-only RCAC, 32-node registry): https://docs.espressif.com/projects/esp-matter/en/latest/esp32/controller.html
- Matter multi-admin and fabrics: https://matter-smarthome.de/en/know-how/what-is-a-matter-fabric/,
  https://matter-smarthome.de/en/development/matter-1-6-shared-fabrics-and-smarter-thermostats/
- ESP mdns component: https://components.espressif.com/components/espressif/mdns
