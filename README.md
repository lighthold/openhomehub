# OpenHomeHub

A voice assistant for the desk: a 139 mm ball with an animated face on a 3.4" round screen (the face tilted back 24°,
the glass flush behind a narrow lip, a small camera dot above it, the speaker firing down into the base). You say the
wake word (or tap the screen) and talk, and it answers out loud in German or English. The answers come from
[OpenCode](https://opencode.ai) on your Mac, with the model of your choice (a ChatGPT plan, an OpenAI or Anthropic API
key, and others); speech recognition and the voice run on the Mac too.

[Choose hardware](#choosing-hardware) · [Set up the relay and device](#setup) ·
[Install firmware](https://lighthold.github.io/openhomehub/) · [Contribute](CONTRIBUTING.md)

The Mac needs to be awake for voice requests. You can [install the relay](relay/README.md#install) before printing a
case. Pair on a trusted network. The default [device connection](SECURITY.md#pairing-and-finding-the-relay) carries
audio over a WebSocket without transport encryption.

![OpenHomeHub, front](case/orb/renders/front.png)

It is built on a **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C** (800 × 800 round touch screen, two microphones,
speaker amplifier, Wi-Fi 6, USB-C) in a printed five-part case with a 5 cm Visaton speaker in its own sealed box,
firing down through holes round the base, and a small camera above the screen looking straight out.

## The family

One firmware, six devices that work the same way: a round one and a square one, each as a mini, a standard and a
music version (bigger speaker with passive radiators), all with screen, microphones, speaker and camera. `BOARD=` picks the device when building.

| Device | Board | Size | Camera | State |
|---|---|---|---|---|
| **Orb** (`BOARD=orb`) | Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C, 800 × 800 round | 139 mm ball, 123.5 mm tall | SC2336 (1080p) above the screen, looking straight out | case checked in CAD ([`case/orb/`](case/orb/README.md)), firmware builds |
| **Orb Music** (`BOARD=orb`, speaker profile `nd65`) | Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C, 800 × 800 round | 155 mm ball, 143.7 mm tall; Dayton ND65-4 firing down in a 0.59 l box with two DMA58-PR passive radiators left and right, tuned to 73.4 Hz (F3 81.2 Hz, 83.5 Hz with the protective high-pass, computed); an optional amplifier kit (TAS2780 on 9 V from a USB-C PD charger) for about 6 dB more level from 70 Hz up (computed) | SC2336 (1080p) above the screen, as on the Orb | case designed and checked in CAD, not yet printed ([`case/orb-music/`](case/orb-music/README.md)); the Orb's firmware, which compiles with the amplifier's driver (not yet run on hardware) |
| **Cube** (`BOARD=cube`) | Waveshare ESP32-P4-WIFI6-Touch-LCD-4B, 4" 720 × 720 square | 91 × 123 × 132 mm: the screen on a friction hinge in front of a D76 domed speaker (Visaton FRS 5 X) on a solid plinth, tilting from upright to 30° back, powered through a USB-C socket in the back of the base | SC2336 (1080p) centred above the screen, looking straight out | case designed and checked in CAD, not yet printed ([`case/cube/`](case/cube/README.md)), firmware builds |
| **Cube Music** (`BOARD=cube`, speaker profile nd65) | Waveshare ESP32-P4-WIFI6-Touch-LCD-4B, 4" 720 × 720 square | 142 × 187 × 134 mm (at 15°): the Cube's head and hinge on a bigger D142 dome, a sealed 0.70 l box with a Dayton ND65-4 firing down and two DMA58-PR passive radiators behind flush grilles in its sides, tuned to 69 Hz (F3 77 Hz, 79 Hz with the firmware's high-pass, computed); an optional amplifier kit in the base (TAS2780 on 9 V from a USB-C PD charger) for about 6 dB more level from 70 Hz up (computed) | SC2336 (1080p) centred above the screen, looking straight out | case designed and checked in CAD, not yet printed ([`case/cube-music/`](case/cube-music/README.md)); the Cube's firmware with speaker profile `nd65`, which compiles with the amplifier's driver (not yet run on hardware) |
| **Orb Mini** (`BOARD=orb-mini`) | Waveshare ESP32-S3-CAM + 1.85" round touch screen, 360 × 360 | 80 mm ball, 66 mm tall, with an integral rear support and a 63 mm silicone ring, the face leaning back 20°; Visaton BF 32 firing down from a 23 cm³ sealed box | OV5640 kit camera for bench testing, extension unverified | case designed and checked in CAD, not yet printed ([`case/orb-mini/`](case/orb-mini/README.md)); firmware builds, not yet run on the board |
| **Cube Mini** (`BOARD=cube-mini`) | Waveshare ESP32-S3-CAM + 1.54" square touch screen, 240 × 240 | 48 × 69 × 56 mm: one wedge with the screen as its front face, leaning back 15°, and a roof falling to a round back; a Visaton BF 32 firing down in a 24 ml closed box | OV5640 kit camera for bench testing, extension unverified | case designed and checked in CAD, not yet printed ([`case/cube-mini/`](case/cube-mini/README.md)); firmware builds, not yet run on the board |

The camera only takes a picture when you ask ("what am I holding?"); the screen shows a camera mark while it does,
and nothing is streamed or stored. Video calls are possible on the two P4 devices later (hardware H.264 at 1080p30),
not on the minis.

## What it does

- **Talk:** wake word or tap, then speak. The relay on your Mac turns your words into text with Hex, asks your agent
  and speaks the answer sentence by sentence with Qwen3-TTS, an open voice model that runs on the Mac's GPU and streams
  each sentence while it is being made. The first words come about 0.13 s after the agent has written its first
  sentence, so the wait is mostly the agent's model. A macOS voice steps in when Qwen is not ready; ElevenLabs and Fish
  Audio work with your own API key ("sprich mit der Qwen-Stimme", "use the ElevenLabs voice"). Tap while it talks to
  stop it.
- **Face** ([Crescent](docs/design/faces/README.md)): two smiling amber arcs that blink and wander when idle, open
  into rings with pupils while listening (thicker as you speak louder), turn as two spinners while thinking, and add
  a mouth that follows the voice while speaking.
- **Time and weather** for your city (Open-Meteo, no key), metric units, 24-hour clock.
- **Timers and alarms:** "set a timer for 12 minutes", "wake me at 6:30". Alarms survive a reboot.
- **Volume:** 10 levels: swipe up or down on the screen, or say "louder".
- **More screens:** swipe left or right for an analog clock, the timer, today's talk minutes, a digital clock and the
  alarm screen, all in the face's amber.
- **Your own screens, no firmware build:** your agent or your scripts (over a small HTTP API with a key) add pages
  after those: big values, lines, rows with a status dot, bars, and up to two buttons that ask your agent a fixed
  question. The relay defines them and the device only draws them
  ([`relay/README.md`](relay/README.md#extra-screens)).
- **Agent monitor (off by default):** a screen with your own OpenCode sessions on the Mac: which ones work, which wait
  for your permission or answer, and which are done.
- **Your own agent:** questions go to OpenCode on your Mac over the Agent Client Protocol, with the model and provider
  you choose there. It can look things up on the web, and with a long-lived session it remembers earlier conversations.
  A device's agent gets only the device tools, not the MCP servers of your own OpenCode setup
  ([`relay/README.md`](relay/README.md#the-agent)).
- **Notifications from your agent:** it can put a card on the screen with a chime, or read it out when it matters.
  Missed ones wait behind a badge; tap to page through them.
- **Approvals on the device:** when the agent asks for permission to do something, the orb and the cube show Allow and
  Deny, and every board asks "yes or no?" out loud. Only a plain "ja", "ja bitte", "yes", "erlauben", "allow" or
  "genehmigen" counts as a spoken yes. No answer in 60 s, or no device connected, means no. Running commands,
  changing files, web fetches, third-party tools and mode switches always need a tap, so the minis refuse them.
- **Live status:** while the agent works, the screen shows what it is doing ("Fetch example.com", "2/5 Draft the
  reply").
- **Quick notes:** "note that the plumber comes on Tuesday" saves a markdown note on the Mac; ask your agent for them
  later.
- **Meeting mode:** "start the meeting" records and transcribes on the Mac, with a REC mark and the elapsed time on the
  screen the whole time; "stop the meeting" (or a tap on the mark) ends it, and your agent writes a summary with the
  action items.
- **Make it yours by voice:** "call yourself Nova", "make your eyes blue", "accent colour orange", "speak slower",
  "use the voice Daniel", "sprich mit der macOS-Stimme". It remembers.
- **Several devices in one home:** one relay serves them all at once, a Cube in the kitchen and an Orb Mini in the
  kids' room, each with its own conversation, alarms and settings. The agent knows which room a question came from,
  "tell the kids' room dinner is ready" speaks on that device, and "neues Gespräch" starts a fresh conversation
  ([`relay/README.md`](relay/README.md#several-devices)).
- **Look (with a camera fitted):** "what do you see?" or "what does this say?" takes one picture, shows a camera mark on
  the screen while it does, and hands it to your agent's model. Nothing is stored or logged (`relay/README.md`).
- **AirPlay 2 speaker (experimental, own clean-room code, off by default, not certified by Apple):** an image built with
  `EXTRA_FLAGS=-DAIRPLAY_ENABLED=1` announces itself as an AirPlay speaker and pairs with a Mac, but current Macs then
  require a FairPlay step this firmware does not include, so they do not play to it yet
  ([`docs/airplay2/STATUS.md`](docs/airplay2/STATUS.md)).
- **Lights and plugs by voice (optional, untested on hardware):** "turn off the desk lamp", "is the kitchen light on?"
  goes to your Home Assistant, which switches whatever it controls and is exposed to its voice assistant. The device
  talks to Home Assistant on your own network, so it needs no internet access ([`docs/home_assistant.md`](docs/home_assistant.md)).
- **Matter (untested on hardware):** add the device to Apple Home, Google Home, Alexa or Home Assistant with the QR
  code on its screen (hold the screen 5 s, or say "show the Matter code"). Controllers can mute it and set the volume,
  and holding the screen 1 to 5 s works as a button in automations. OpenHomeHub joins as a
  [Matter accessory over Wi-Fi](docs/matter.md).
- **Optional [Matter control and Thread routing](docs/hub.md) on the four full-size models** (prototype).
  The P4 can switch approved lights on an existing Matter fabric. One internal ESP32-H2-Zero adds a Thread
  border router for an existing network. An administrator must still commission accessories and grant access.
- **Updates over the air** through the relay. Every board keeps two firmware slots and rolls back to the previous
  image if a new one doesn't come up. Each board gets only its own image.

## Choosing hardware

Start with the [hardware guide](docs/hardware.md) for all six builds. Check the camera before buying a board.
The printed cases use specific camera heads and flex cables. **Do not connect the Seeed 114993115 to
either mini.** Use the [matching Waveshare kit](firmware/openhomehub/MINIS.md) for bench tests.
Neither mini has a verified camera extension yet. The two Music versions need a **9 V / 3 A**
USB-C PD profile for the optional amplifier build. The standard and mini builds use 5 V.

For a Thread border router, add [one headerless H2, four leads and a foam pad](docs/hub.md#hardware)
to the full-size parts lists below. Skip these parts if you already have a router on the same Thread network.
The estimates below exclude the radio.

The renders show a matte-black bezel (the shell on Cube and Cube Music) with a graphite body.
Print these as separate parts. Set `OHH_FINISH=stone` or `OHH_FINISH=sand` on a Blender render command
to preview a lighter body with the same bezel. The default is `graphite`.

## Parts for the Orb (about €135 plus filament)

| Part | Where | Price |
|---|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C** (SKU 31523, 3.4" round, 800 × 800). Not the **4C**, the 4" round board sold on the same pages: it does not fit this case | [Waveshare](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-3.4c.htm) (US$66.99 before tax and shipping, December 2026), Waveshare's store on Amazon, The Pi Hut | €80–90 |
| 90° USB-C cable, **left/right angled** (the cable leaves along the long side of the plug), plus a 5 V USB power supply | any shop, e.g. search "USB C Kabel 90 Grad links rechts" | €8 |
| SC2336 camera module (10 mm head, 50 mm flex) with its adapter board and a 15-pin ribbon, as shown in the ESP32-P4 kit documentation | AS-AG638A32M2-50 with its adapter. [Exact EU source unconfirmed](docs/hardware.md#cameras). The price is an estimate | €15–25 |
| Visaton FRS 5 X, 8 Ω, part 2235 (5 cm speaker, in a printed sealed box firing down; much louder and fuller than the small speaker that comes with the board) | [Reichelt](https://reichelt.com/de/en/visaton-full-range-speaker-5-cm-8-ohm-vis-frs-5x-8-p100238.html), Conrad, Thomann | €12–18 |
| 3 × M3 × 16, 4 × M3 × 12 and 2 × M3 × 10 screws with 2 nuts, 6 × M3 × 10 pan-head screws (ISO 7045) for the box's lid, 1 mm craft foam, 1 mm double-sided foam tape, a little non-hardening putty (Bostik Blu Tack) | hardware store; the ISO 7045 screws e.g. [Schraubenhimmel](https://www.schraubenhimmel.de/schrauben/linsenkopf/metrisch-kreuzschlitz/87349/iso-7045-edelstahl-a2-m-3x10-linsenschrauben-metrisch-mit-kreuzschlitz-z), the putty e.g. [Kaufland](https://www.kaufland.de/product/458922020/) | €6 |
| About 250 g PLA or PETG | | €5 |

## Parts for the Orb Music (about €200 plus filament)

Everything as for the Orb except the speaker, the cable, the screws and a little more filament. The three boards of the
amplifier kit (about €25) are optional: without them the Orb Music plays through the board's own amplifier from a 5 V
supply, with the Orb's 90° cable, for about €175. Prices and stock are from 8 December 2026 unless dated separately.

| Part | Where | Price |
|---|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C**, SC2336 camera with adapter and ribbon | as for the Orb | €95–115 |
| Dayton Audio ND65-4 (2.5" full-range driver, 4 Ω, part 290-204) | [Rumoh](https://www.rumoh.eu/speakers/dayton-audio/fullrange/2184/dayton-audio-nd65-4) (€31.45, about 5 working days), [Variant-HiFi](https://variant-hifi.com/en/Dayton-Audio-ND65-4/290-204) (€39.95, in stock), [SoundImports](https://www.soundimports.eu/en/dayton-audio-nd65-4.html) (€39.95, listed in stock on 12 December) | €31–40 |
| 2 × Dayton Audio DMA58-PR (2" passive radiator, part 295-593; used as they come, nothing on their rods) | [Variant-HiFi](https://variant-hifi.com/en/Dayton-Audio-DMA58-PR/295-593) (€10.95, ready to ship in 14 days), [SoundImports](https://www.soundimports.eu/en/dayton-audio-dma58-pr.html) (€10.95, listed in stock on 12 December) | €22 |
| Amplifier kit: Pimoroni Audio Amp Module for Yukon (PIM689, TI TAS2780, mono, I2S) | [Pimoroni](https://shop.pimoroni.com/products/audio-amp-module-for-yukon) (£10.00, in stock; ships from the UK); [Kamami](https://kamami.pl/en/amplifier-modules/1202082-audio-amp-module-25w-mono-audio-amplifier-module-for-yukon-769894024676.html) lists it in the EU | about €12 |
| Amplifier kit: Adafruit HUSB238 USB Type C Power Delivery Dummy Breakout (product 5807), set to 9 V and the 2A jumper | [Eckstein](https://eckstein-shop.de/Adafruit-USB-Type-C-Power-Delivery-Dummy-Breakout-I2C-or-Fixed) (€7.95, 8–10 days), [The Pi Hut](https://thepihut.com/products/adafruit-usb-type-c-power-delivery-dummy-breakout-i2c-or-fixed-husb238) (£5.40, in stock; ships from the UK); Berrybase lists it at €6.55, unavailable on 8 December | €8 |
| Amplifier kit: Waveshare DC-DC Buck Mini Module (5 V out as shipped) | [Berrybase](https://www.berrybase.de/waveshare-dc-dc-buck-mini-module-bis-zu-4a-500khz-5-36v-eingang-3-3v-oder-5v-ausgang) (€4.90, 91 in stock) | €5 |
| A straight USB-C cable, and for the amplifier kit a USB-C PD charger with a 9 V / 3 A profile (charger excluded from total) | any shop | €8 |
| 4 × M3 × 12 pan head (driver), 8 × M3 × 8 socket head (ISO 4762, radiators), 4 × M3 × 16 (box), 2 × M3 × 40 and 2 × M3 × 35 (bezel), 7 × M3 × 10 pan head (ISO 7045, the box's lid), 2 × M2 × 8 countersunk (DIN 965, the header cup), no nuts; a 2.5 mm hex key; 1 mm craft foam, 1 mm double-sided foam tape, a little non-hardening putty (Bostik Blu Tack); for the amplifier kit 2 × M2 × 6 pan head and 2 × M2.5 × 5 socket head, a 2 mm hex key, two 2 × 3 pin strips (2.54 mm) and about 3 m of thin wire | hardware store; the ISO 7045 screws e.g. [Schraubenhimmel](https://www.schraubenhimmel.de/schrauben/linsenkopf/metrisch-kreuzschlitz/87349/iso-7045-edelstahl-a2-m-3x10-linsenschrauben-metrisch-mit-kreuzschlitz-z), the DIN 965 screws e.g. [v2a-schrauben-billiger.de](https://www.v2a-schrauben-billiger.de/SCHRAUBEN/Kreuzschlitz-Gewindeschrauben/Kreuzschlitz-Senkkopf-Schrauben-DIN-965/Senkkopfschraube-Kreuzschlitz-M2-x-8-Edelstahl-A2-DIN-965::943.html), the putty e.g. [Kaufland](https://www.kaufland.de/product/458922020/) | €10 |
| About 350 g PLA or PETG | | €7 |

## Parts for the Cube (about €110 plus filament)

| Part | Where | Price |
|---|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**4B** (SKU 31416, with camera connector) | [Waveshare](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-4b.htm), Amazon | €45–60 |
| SC2336 camera module with its adapter board and a 5 cm 15-pin ribbon, as for the Orb | as for the Orb | €15–25 |
| Visaton FRS 5 X, 8 Ω, part 2235 (fires down inside the domed base; it replaces the small speaker built into the module) | [Reichelt](https://reichelt.com/de/en/visaton-full-range-speaker-5-cm-8-ohm-vis-frs-5x-8-p100238.html), Conrad, Thomann | €12–18 |
| Adafruit USB Type C Breakout Board, horizontal (product 4090): the power socket in the back of the base | [Adafruit](https://www.adafruit.com/product/4090), Berrybase, The Pi Hut | €4 |
| USB-C cable (a plain straight one) and a 5 V USB power supply of 2 A or more | any shop | €10 |
| 2 × M3 × 10 pan head, 4 × M3 × 8 countersunk, 2 × M3 × 12 countersunk, 4 × M3 × 25 pan head (ISO 7045, closing the base) and 2 × M3 × 10 screws with 2 nuts, 2 × M2 × 5 screws, about 1.5 m of thin stranded wire (silicone-insulated for the four that cross the hinge), heat-shrink tube, 1 mm craft foam (the box's gasket too), 1 mm double-sided foam tape, a little non-hardening putty (Bostik Blu Tack), a 1 mm self-adhesive soft silicone sheet (80 × 84 mm, cut to the plinth) | hardware store; the M3 × 25 e.g. [schraubenkasten.de](https://www.schraubenkasten.de/schrauben/sontige/din-7985-linsenschraube-h/m-3-din-7985-a2-edelstahl-linsenschrauben-mit-kreuzschlitz-h_200643_15806), the putty e.g. [Kaufland](https://www.kaufland.de/product/458922020/) | €9 |
| For the hinge: an M4 × 40 button-head screw (ISO 7380, black), an M4 nylock nut (DIN 985), 3 M4 washers 4.3 × 9 × 0.8 (DIN 125) and 2 disc springs 8 × 4.2 × 0.3 (DIN 2093 series B, "Tellerfeder") | hardware store; the disc springs from a spring or bearing shop (Misumi, Amazon) | €4 |
| About 300 g PETG (every part at 100% infill: the printed weight keeps it standing) | | €7 |

## Parts for the Cube Music (about €185 plus filament)

Everything in the Cube's list above except the Visaton FRS 5 X, the silicone sheet, the putty, the 2 × M3 × 10 driver screws and the 4 × M3 × 25 bottom screws, plus the parts below. The three boards of the amplifier kit (about €25) are optional and take the place of the Cube's Adafruit 4090 socket board: without them the Cube Music is wired like the Cube and plays through the module's own amplifier from a 5 V supply, for about €160. Prices and stock are from 8 December 2026 unless dated separately.

| Part | Where | Price |
|---|---|---|
| Dayton Audio ND65-4, 2½" full-range driver, 4 Ω (fires down inside the base) | [Rumoh](https://www.rumoh.eu/speakers/dayton-audio/fullrange/2184/dayton-audio-nd65-4) (€31.45, about 5 working days), [Variant-HiFi](https://variant-hifi.com/en/Dayton-Audio-ND65-4/290-204) (€39.95, in stock), [SoundImports](https://www.soundimports.eu/en/dayton-audio-nd65-4.html) (€39.95, listed in stock on 12 December) | €31–40 |
| 2 × Dayton Audio DMA58-PR, 2" passive radiator (one inside each side of the dome; used as they come, nothing on their rods) | [Variant-HiFi](https://variant-hifi.com/en/Dayton-Audio-DMA58-PR/295-593) (€10.95, ready to ship in 14 days), [SoundImports](https://www.soundimports.eu/en/dayton-audio-dma58-pr.html) (€10.95, listed in stock on 12 December) | €22 |
| Amplifier kit: Pimoroni Audio Amp Module for Yukon (PIM689, TI TAS2780, mono, I2S) | [Pimoroni](https://shop.pimoroni.com/products/audio-amp-module-for-yukon) (£10.00, in stock; ships from the UK); [Kamami](https://kamami.pl/en/amplifier-modules/1202082-audio-amp-module-25w-mono-audio-amplifier-module-for-yukon-769894024676.html) lists it in the EU | about €12 |
| Amplifier kit: Adafruit HUSB238 USB Type C Power Delivery Dummy Breakout (product 5807), set to 9 V and the 2A jumper: the power socket in the back of the base | [Eckstein](https://eckstein-shop.de/Adafruit-USB-Type-C-Power-Delivery-Dummy-Breakout-I2C-or-Fixed) (€7.95, 8–10 days), [The Pi Hut](https://thepihut.com/products/adafruit-usb-type-c-power-delivery-dummy-breakout-i2c-or-fixed-husb238) (£5.40, in stock; ships from the UK); Berrybase lists it at €6.55, unavailable on 8 December | €8 |
| Amplifier kit: Waveshare DC-DC Buck Mini Module (5 V out as shipped) | [Berrybase](https://www.berrybase.de/waveshare-dc-dc-buck-mini-module-bis-zu-4a-500khz-5-36v-eingang-3-3v-oder-5v-ausgang) (€4.90, 91 in stock) | €5 |
| For the amplifier kit a USB-C PD charger with a 9 V / 3 A profile in place of the Cube's 5 V supply (charger excluded from total) | any shop | |
| 4 × M4 × 10 screws with nuts (driver), 8 × M3 × 12 socket-head screws (ISO 4762) with washers (radiators), 4 × M3 × 25 socket-head screws (closing the base), a 2.5 mm hex key and a little non-hardening putty (plumber's putty or Blu Tack); for the amplifier kit 2 × M2 × 6 and 2 × M2 × 5 screws, 8 single pins with 2.0 mm pitch and thin silicone wire (AWG 30) in six colours | hardware store | €5 |
| 8 small rubber feet (about 8 mm, self-adhesive) for its foot ring | hardware store | €2 |
| About 400 g PLA or PETG instead of the Cube's 300 g | | €10 |

## Running costs

- **Relay:** none. It runs on a Mac you already have, which must stay awake.
- **Agent:** whatever the model you pick in OpenCode costs you now, through a ChatGPT plan or an API key. A new
  conversation sends about 6,000 tokens of instructions and tool descriptions, and each question adds its
  own words, the tool results and the answer.
- **Weather:** [Open-Meteo](https://open-meteo.com/) is free for non-commercial use and needs no key.

## Repository

| Folder | What |
|---|---|
| `case/` | The printed cases, one folder per device: STLs ready to print, the SolidCraft timeline, STEP, renders. Print and assembly guides: [`case/orb/README.md`](case/orb/README.md), [`case/orb-music/README.md`](case/orb-music/README.md), [`case/cube/README.md`](case/cube/README.md), [`case/cube-music/README.md`](case/cube-music/README.md), [`case/orb-mini/README.md`](case/orb-mini/README.md) and [`case/cube-mini/README.md`](case/cube-mini/README.md). |
| `firmware/` | Arduino-ESP32 sketch (`openhomehub/`), `setup_toolchain.sh` and `build.sh`. Build and flash notes in [`firmware/openhomehub/README_BUILD.md`](firmware/openhomehub/README_BUILD.md). |
| `relay/` | Node service on your Mac between the device and OpenCode: speech to text with Hex, OpenCode over ACP, the device tools as an MCP server, the voice (Qwen3-TTS, macOS, optional cloud voices), firmware updates. Notes in [`relay/README.md`](relay/README.md). |
| `tools/` | `screen_grab.py` (PNGs of the swipe screens over USB), `render_face_designs.py` (the face design sheets), `make_ui_fonts.sh` (the UI fonts), `fonts/` (OpenMono, SIL OFL 1.1), `wifi-setup.sh` (Wi-Fi setup over USB), [`device_bench.py` and `wake_speaker_test.py`](docs/benchmark.md) (USB measurements and per-model detection tests), `wakeword/` (trains a bot's wake word; the relay runs it). |

## Setup

1. **Print and assemble the case:** [`case/orb/README.md`](case/orb/README.md), [`case/orb-music/README.md`](case/orb-music/README.md), [`case/cube/README.md`](case/cube/README.md), [`case/cube-music/README.md`](case/cube-music/README.md), [`case/orb-mini/README.md`](case/orb-mini/README.md) or [`case/cube-mini/README.md`](case/cube-mini/README.md).
   Print `fit_test.stl` first.
2. **Install the relay on a Mac** with Node 24, Hex and OpenCode (with a model provider connected):
   `relay/scripts/install.sh`, then put your home location into its `config.json`
   ([`relay/README.md`](relay/README.md#install)). Devices are added by pairing (step 5); there is nothing to fill in
   for them.
3. **Install the firmware from the browser:** open the [web installer](https://lighthold.github.io/openhomehub/) in
   Chrome or Edge on a computer, pick your device, plug it in over USB and click install. No toolchain, no keys. The
   Orb Music and the Cube Music take the Orb's and the Cube's image, then `SPK PROFILE nd65` once over USB
   ([`docs/sound.md`](docs/sound.md)). A version ending in `-dev.<commit>` is a preview.
   Tagged [releases](https://github.com/lighthold/openhomehub/releases) include esptool images and a
   `-FLASH.txt` for each board.
4. **Wi-Fi:** with no saved network the device opens an `Orb-XXXX` hotspot and shows its password on the screen. Join
   it on a phone, pick your Wi-Fi in the page that opens, and it restarts on your network. If your network blocks
   multicast DNS (some mesh and guest networks), type the Mac's IP address into the same page.
5. **Pair:** on your Wi-Fi the device finds the relay and shows a six-digit code and its IP address. On the Mac, in
   `relay/`: `npm run pair -- <code> --name Küche --room kitchen`. Check that the address it prints is the one on the
   screen. The device restarts, connects and listens for "Okay Nabu"
   ([`relay/README.md`](relay/README.md#pairing-a-device), [`SECURITY.md`](SECURITY.md#pairing-and-finding-the-relay)).
6. **Lights and plugs (optional):** Home Assistant's address and a token in the relay's `config.json`
   ([`docs/home_assistant.md`](docs/home_assistant.md)).

**Building it yourself** (to change the firmware, or for a relay behind `wss://`): `firmware/setup_toolchain.sh`
once, then `BOARD=orb firmware/build.sh` (or `cube`, `orb-mini`, `cube-mini`) and flash over USB as
[`README_BUILD.md`](firmware/openhomehub/README_BUILD.md) says. Without `secrets.h` the image pairs like the
installer's; `make_secrets.sh` builds a relay address and a token in instead.

## Wake word

Every device listens for **"Okay Nabu"**, which talks to the default assistant. Each of your OpenCode agents can be
a bot of its own with its own wake word: put `#openhomehub` in the agent's description and the relay trains a wake word
for its name on your Mac (10 to 20 minutes), sends it to the devices, and the device shows "Kira ist bereit" once it
listens for it. Saying that name talks to that agent, in a conversation of its own. Delete the agent and the wake
word is gone. A trained name is weaker than "Okay Nabu", which was trained on recordings of real people: in tests
it catches about seven of ten calls by voices it never heard. The relay can store opt-in personal recordings (off by
default, kept on your Mac) so a retrain learns your household's voices, but the firmware does not send any recordings
yet, so for now there is nothing to store.

The device keeps the last 1.5 s of its microphone, so the relay hears the name too: it starts your question where
the name ended, checks with Hex that the name was really said (a wake word the television set off ends without a
word), and when two devices hear you, the one that heard you more clearly answers. On the minis, "Stopp" or "stop"
ends an answer or an alarm (a tap works everywhere). Details, limits and licences:
[Bots and wake words](relay/README.md#bots-and-wake-words).

## Credits and licence

Apache-2.0. Vendored third-party code (Espressif codec drivers, the TensorFlow Lite Micro audio frontend, KISS FFT),
the Waveshare display setup, the OpenMono font and the Okay Nabu wake-word model keep their own licences; `NOTICE`
names them all, together with what the installer downloads.

OpenHomeHub is an independent project. It is not affiliated with, endorsed by or certified by the Open Home
Foundation, Nabu Casa, Home Assistant, Apple, the Connectivity Standards Alliance (Matter), Waveshare, Espressif or any
other company or project named here; their names are used only to say what works with what.
