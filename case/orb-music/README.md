# Orb Music case

The Orb made for music: the same face, screen and camera as the [Orb](../orb/README.md), in a bigger ball (D155 mm
instead of D139, 143.7 mm tall) that holds a real bass system: a **Dayton ND65-4** 2.5" driver firing down into the
base as on the Orb, in a sealed box with **two Dayton DMA58-PR passive radiators** on its sides, facing left and
right so their forces cancel and the ball does not rock. They breathe through round grilles in the sides of the ball.
With no added tuning weights the box tunes to 73.4 Hz and reaches **81.2 Hz at −3 dB**
(the Orb's FRS 5 X box: about 235 Hz). These figures are model predictions.

An **amplifier kit** behind the box makes it loud: a USB-C PD trigger board in the base asks the charger for 9 V, a
small I2S amplifier module (TI TAS2780) drives the ND65-4 from that rail, and a buck converter feeds the board 5 V.
Without the kit the same printed parts build the plain version: 5 V into the board, the driver on the board's own
amplifier ([Fallback build](#fallback-build-without-the-amplifier-kit)).

It prints as five parts: the **bezel**, the **dome**, the **speaker box** with its **lid**, and a small **header
cup** that is screwed behind the lid. Nothing is glued: the lid and the cup close on foam gaskets with screws, and
putty seals the lead holes, so the box can be opened again. Modelled in SolidCraft: the source is
`orb-music.solidcraft.json` (the full timeline, forked from the Orb's), with `orb-music.step` for other CAD tools. The
firmware is the Orb's (`BOARD=orb`), with **speaker profile: nd65** (see [Firmware](#firmware)). Nothing of this has been printed or built: the numbers
below are checked in CAD and computed from data sheets.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back](renders/back.png)

![Base with the sound holes](renders/base.png)

![The USB-C mouth at the back of the base](renders/usb.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 4.7 mm of the bezel (the lip and the start of the glass seat), to check the glass. Print this first (about 1 h). | 1 |
| `stl/bezel.stl` | face down on the bed (the STL is already placed that way), no supports | 1 |
| `stl/dome.stl` | open front down (already placed), tree supports | 1 |
| `stl/speaker_box.stl` | flat back down, open front up (already placed), local supports under the driver seat | 1 |
| `stl/speaker_lid.stl` | flat face down, posts up (already placed), no supports | 1 |
| `stl/header_cup.stl` | flange down, its two screw bosses up (already placed), no supports | 1 |

## Shared with the Orb

- **The same board and camera:** the Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C, the SC2336 camera with its adapter
  board and ribbon. Nothing on the board is changed; the amplifier kit plugs into its header J8.
- **The same face:** the glass seat, the lip, the camera pocket and the mic holes sit where they are on the Orb
  relative to the screen; the face is the same D131.8 circle. The Orb's `fit_test.stl` checks the glass just as well.
- **The same build:** bezel screwed to the dome from the back, the box screwed to posts in the floor from below, the
  lid's posts holding the glass.
- **Different:** every printed part (the ball is bigger), the speaker (ND65-4 instead of the FRS 5 X, mounted from
  below), the two passive radiators and their grilles, four floor posts instead of three, the lower bezel screws at
  215° and 325° instead of 200° and 340°, no ledge at the bottom of the face (the lid's four posts hold the glass
  alone), a USB-C socket in the base in place of the cable slot, and the mounts for the amplifier kit.

## Speaker

The box is a passive-radiator system: the driver's back pushes the air in the sealed box, which moves the two
radiator cones. Their moving mass and the box's air spring resonate at the tuning frequency fb, where the radiators
make the bass and the driver hardly moves. `tools/pr_box_model.py` is a lumped-element Thiele-Small model of it
(Small, "Passive-radiator loudspeaker systems", JAES 1974): driver, box compliance with leakage losses (Ql 15) and
both radiators, radiating into half space at 1 m, at the firmware's ceiling for the amplifier kit (5.31 V rms, 8.1 W
into the driver's 3.5 Ω) and for the board's own NS4150B (2.57 V rms, 1.9 W), behind the firmware's protective
high-pass (4th-order Butterworth at 0.8 × fb). Standard library only:

```
python3 case/orb-music/tools/pr_box_model.py                        # this box (0.59 l)
python3 case/orb-music/tools/pr_box_model.py --sweep                # tuning, F3 and excursion over the box volume
python3 case/orb-music/tools/pr_box_model.py --hpf 0                # without the high-pass
python3 case/orb-music/tools/pr_box_model.py --hpf 59 --hpf-order 2 # another corner and order
python3 case/orb-music/tools/pr_box_model.py --svg case/orb-music/renders/response.svg
```

**Box volume.** SolidCraft measures **0.662 l** inside the printed box (`BoxAir`). Lowering the
driver 6 mm adds about 14 cm³ at the D54 opening. Subtract the estimated 90 cm³ below for about
0.586 l of usable air. The model rounds this to **0.59 l**. Two fixed D16 × 6 blocks would take
at most another 2.4 cm³.

| Part | Takes | How it was estimated |
|---|---|---|
| ND65-4, mounted from below | 33 cm³ | the motor as Dayton's drawing shows it (D35.6 × 24.6 mm: 24.5 cm³), the space under the cone above the box's floor (5.5 cm³), basket, spider and coil (3 cm³) |
| Each DMA58-PR, mounted from inside | 28 cm³ | Dayton's 3D model measured in SolidCraft: the part itself 21.9 cm³ (its cone's back is a solid D25.7 cylinder there), the air in front of its cone up to the wall 4.9 cm³, the foam gasket 1.1 cm³ |
| Nuts and screw ends | 0.5 cm³ | |

The volume occupied by the baskets and cones is uncertain by about 0.02 l. Measure fb on the
assembled speaker and set it in the [firmware](#firmware).

**Model results, 0.59 l net, computed:**

| | |
|---|---|
| Tuning fb | **73.4 Hz** (73.5 Hz with the firmware’s air constants) |
| F3 / F6 / F10 | **81.2 / 69.2 / 61.7 Hz** before the 59 Hz high-pass, 83.5 / 71.3 / 64.4 Hz after it |
| Peak above the reference | +1.5 dB at 180 Hz |
| Sensitivity (2.83 V, 1 m, half space, 400–800 Hz) | 82.4 dB |

| At the firmware's ceiling | Amplifier kit, 9 V (5.31 V rms) | Board's amplifier (2.57 V rms) |
|---|---|---|
| Level at 1 m, 400–800 Hz | 87.9 dB | 81.6 dB |
| Driver excursion without the high-pass | 6.27 mm at 41 Hz (Xmax 3.5 mm) | 3.03 mm at 41 Hz |
| Driver excursion behind the high-pass | 3.45 mm at 57 Hz; the limiter holds it at 3.15 mm | 1.67 mm |
| Each radiator behind the high-pass | 3.71 mm at 65 Hz (Xmax 7 mm) | 1.79 mm |
| Air speed in each grille / the exit holes / round the driver's rim | 2.4 / 4.1 / 4.8 m/s | 1.2 / 2.0 / 2.3 m/s |

So the radiators need about half of their travel, and the case gives them all 7 mm both ways (see
[Checks](#checks)). Below the tuning the radiators unload the driver, which is why the firmware's high-pass and its
excursion limiter are part of the speaker: with the kit the driver would pass Xmax below 63 Hz without them.

![Predicted response](renders/response.svg)

The model takes the parameters from Dayton's data sheets: ND65-4 Re 3.5 Ω, Le 0.44 mH, Fs 89.5 Hz, Qms 5.56,
Qes 0.68, Mms 2.5 g, Cms 1.26 mm/N, Sd 15.6 cm², Bl 2.68 Tm, Xmax 3.5 mm, 83 dB at 2.83 V/1 m
([data sheet](https://www.parts-express.com/pedocs/specs/290-204-dayton-audio-nd65-4-specifications.pdf)); DMA58-PR
Fs 39.8 Hz, Qms 3.93, Mms 6.7 g, Sd 14.5 cm², Rms 0.43 kg/s, Xmax 7 mm, all "with no additional mass"
([spec sheet](https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf),
[Dayton](https://www.daytonaudio.com/product/1625/dma58-pr-2-dma-series-passive-radiator)). As a check, the model
gives the driver alone 82.2 dB on a baffle against Dayton's 83 dB.

## Firmware

The same build as the Orb (`BOARD=orb firmware/build.sh`). The speaker is a runtime setting
([`docs/sound.md`](../../docs/sound.md)); after flashing, over USB:

```
SPK PROFILE nd65
```

**Speaker profile: nd65**, with the Orb Music's box built in: net volume 0.59 l, tuning 73.5 Hz with the two
radiators without added weights. The high-pass and the EQ follow the tuning. `SPK AMP auto` (the default) finds the amplifier module by
itself and uses the board's own amplifier when there is none. The tuning rests on the spec sheet alone. The
excursion limiter does not depend on it being right: it is designed for a set of boxes around the nominal one
(radiators ±10 %, suspensions ±20 %, ±0.05 l of air, and any two of these at once), and with the kit too every one of
them stays within the driver's and the radiators' Xmax in the firmware's host tests (computed, docs/sound.md). Measure
fb on the built box all the same (the impedance dip between the two peaks, or `SPK SWEEP` with a microphone) and set
it with `SPK FB <Hz>`: the bass EQ then fits the real box.

With the amplifier kit the USB-C socket in the base carries power only: the trigger board's data pads are not wired.
Flash the board and send the `SPK` commands through the board's own USB-C port while the bezel is still off (the
board hanging on its wires in front of the dome, powered through the base; its 5V pin does not feed back into the
computer).

## Print settings

- PLA or PETG, matte black for the bezel and graphite for the rest, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 15% gyroid infill. The parts are 305 cm³ in all (bezel 32,
  dome 142, box 99, lid 30, cup 1.4), about 378 g of solid PLA before supports. Give the box, the lid and the cup 4 walls so
  they stay stiff, quiet and airtight.
- The bezel stands on its flat face; the camera pocket and the screw holes print upright. No supports.
- The dome closes toward its top like a bowl turned over, and its floor, sound chamber, deflector and the two small
  posts for the trigger board hang over the open side. Use tree supports ("everywhere"); they stand inside the open
  front and come out through it. Keep them out of the screw holes, the grilles and the USB-C mouth.
- Print the **box** on its flat back with the open front up. Support the underside of the projecting
  driver seat from outside. Keep support out of the pilot holes. Elsewhere, its outer wall is the ball
  cut at 45° where it meets the bed, its floor bosses have a 45° slope underneath, the driver and radiator holes have
  45° teardrop tops, and the wire groove along its top runs upright in front and leans 37° at the back. What is left
  are bridges: the flat tops of the teardrops (17 and 20 mm), the small screw holes in the walls, and the flat
  ceilings of the recesses in the back (the amplifier's, 15 mm across, its pin pocket, 12.5 mm, and the buck
  converter's, 17 mm, the last only 0.8 mm above the bed). The seven bosses for the lid's screws hang from the rim;
  their ends slope at 50° and the lowest two run into the floor.
- The lid is a flat plate printed face down with the four posts up; its screw holes and the cup's two countersinks
  print upright. No overhang.
- The header cup prints on its flange with its two screw bosses up; its 9 mm wide roof is a bridge.
- A smooth PEI or glass bed gives the face a glossy finish.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C** (SKU 31523), SC2336 camera module with adapter board and ribbon | As for the Orb (see [its README](../orb/README.md#parts-besides-the-print)). |
| **Dayton Audio ND65-4** (part 290-204) | 2.5" aluminium-cone full-range driver, 4 Ω, 64 × 64 mm flange, 4 holes D4.2 on a D66 circle, 43 mm deep behind the flange. |
| 2 × **Dayton Audio DMA58-PR** (part 295-593) | 2" passive radiator, 56 × 56 mm flange, 4 holes on a 45.5 mm square, 35 mm deep behind the flange with its rod ([spec sheet](https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf)). Remove the wing nut and loose weights. Leave any fixed block intact. |
| 4 × M3 × 12 screws (pan head) | Hold the driver under the box's floor, from below; they cut their own thread in four bosses inside the floor. |
| 8 × M3 × 8 socket-head screws (ISO 4762) and a 2.5 mm hex key | Hold the radiators inside the box's sides, from inside; they cut their own thread in blind pilots in the side walls. |
| 4 × M3 × 16 screws | Hold the box to the four posts in the floor, from below. |
| 2 × M3 × 40 and 2 × M3 × 35 screws (pan or cylinder head) | Hold the bezel to the dome, from the back, the longer two at the top; they cut their own thread in the bezel. Use a D6 screwdriver shaft with 75 mm of reach through the D7.2 tunnels. |
| 7 × M3 × 10 pan-head screws (ISO 7045, A2: head D6 × 2.4) | Hold the lid on the box, through the lid and its gasket; they cut their own thread in blind D2.5 pilots in seven bosses inside the box's rim. |
| 2 × M2 × 8 countersunk screws (DIN 965 / ISO 7046, A2: head D3.8) | Hold the header cup behind the lid's window, from the lid's front, the heads flush; they cut their own thread in blind D1.6 pilots in the cup's two bosses. |
| Non-hardening putty (plumber's putty or Bostik Blu Tack) | A pea in the lead hole in the box's back round the speaker pair (and in the lid's lead hole). |
| 1 mm craft foam (EVA) | A gasket for the driver (the flange's outline with a D54 hole), one for each radiator (56 × 56 mm with a D51 hole, the corners cut off 2 mm short of the flange's), one for the lid (the box's rim, with a round tab over each of the seven screw bosses inside it), one for the header cup (its flange, 34.7 × 23.5 mm, with the 30.5 × 9 mm window), screw holes poked through, and four 5 mm pads on the lid's posts. |
| 1 mm double-sided foam tape | Holds the camera adapter board to the front of the lid and the buck converter to the back of the box. |
| 4 small rubber feet (optional) | Under the floor, so a push does not slide the ball. |

**The amplifier kit:**

| Part | Note |
|---|---|
| [Adafruit HUSB238 USB Type C Power Delivery Dummy Breakout](https://www.adafruit.com/product/5807) (product 5807) | The USB-C socket in the base. Asks the charger for 9 V. 20.3 × 23.5 mm, two 2.5 mm holes 15.24 mm apart beside the socket ([guide](https://learn.adafruit.com/adafruit-husb238-usb-type-c-power-delivery-breakout)). |
| [Pimoroni Audio Amp Module for Yukon](https://shop.pimoroni.com/products/audio-amp-module-for-yukon) (PIM689) | Mono I2S amplifier, TI TAS2780, 24 × 20 × 15.3 mm, on the 9 V rail ([schematic](https://cdn.shopify.com/s/files/1/0174/1800/files/PIM689_schematic.pdf), [TAS2780 data sheet](https://www.ti.com/lit/ds/symlink/tas2780.pdf)). |
| [Waveshare DC-DC Buck Mini Module](https://www.berrybase.de/waveshare-dc-dc-buck-mini-module-bis-zu-4a-500khz-5-36v-eingang-3-3v-oder-5v-ausgang) (5–36 V in, 5 V out as shipped) | 33 × 16 × 5.7 mm. Feeds the board through its header's 5V pin. |
| 2 × M2 × 6 pan-head screws, 2 × M2.5 × 5 socket-head screws (ISO 4762) and a 2 mm hex key | Hold the amplifier module by its two edge notches and the trigger board by its two holes; they cut their own thread. The trigger's two are turned with the hex key: a screwdriver is too long for the dome. |
| Two 2 × 3 pin strips, 2.54 mm, straight | Plug into the board's header J8. |
| Wire | 7 thin wires (AWG 28–30) of 28 cm for the signals, two of 0.25 mm² and 28 cm for 5 V, two of 0.25 mm² and 25 cm for 9 V, a 15 cm pair for the speaker. |
| USB-C cable and a PD charger rated for 9 V at 3 A | Check the 9 V profile on the specific port. |

Without the kit: a 90° USB-C cable, left/right angled, as for the Orb, and the lead with the PH2.0 plug from the
board's small speaker.

## Wiring

| From | To |
|---|---|
| Trigger + (9 V) | amplifier V+ (one of its V+ pins) and buck VIN |
| Trigger − | amplifier GND and buck GND |
| Buck 5 V out | J8 pin 38 or 40 (5V) |
| Buck GND | J8 pin 36 (GND) |
| J8 pin 23 (3V3) | amplifier 3V3 |
| J8 pin 22 (GND) | amplifier GND |
| J8 pin 37 (GPIO7, SDA) | amplifier SDA |
| J8 pin 35 (GPIO8, SCL) | amplifier SCL |
| J8 pin 19 (GPIO2) | amplifier BCLK |
| J8 pin 21 (GPIO3) | amplifier FSYNC (LRCK) |
| J8 pin 24 (GPIO4) | amplifier DIN |
| Amplifier screw terminal + / − | ND65-4 + / − |

**Header J8** is the 2 × 20 socket strip on the back of the board. Waveshare counts its pins differently from a
Raspberry Pi (J8 pin n is where a Pi has 40 − n for odd and 42 − n for even pins), so go by the GPIO names printed
beside it. In this case the board sits with its USB-C ports at the bottom, and the strip lies 16–21 mm above the
screen's centre. Seen from behind, the pins used are in two blocks of 2 × 3 left of the centre line: pins 19–24
(19 GPIO2, 21 GPIO3, 23 3V3 in the lower row; 20 unused, 22 GND, 24 GPIO4 in the upper row) 9–14 mm out, and pins
35–40 (35 SCL, 37 SDA, 39 unused in the lower row; 36 GND, 38 and 40 5V in the upper row) 29–34 mm out, at the
strip's left end. That layout is read from Waveshare's photo and schematic, not from a board. Never put more than
5.25 V on the 5V pin. The pin is the board's 5 V rail behind its USB-C diodes, so the feed does not reach a computer
plugged into the board's own USB-C port.

**Amplifier module.** Its 2 × 9 header (2.0 mm pitch) is underneath along one short edge; the screw terminal is on
top at the other. Pimoroni's pinout, not measured:

| Position | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|---|---|---|
| Row at the board's edge | GND | V+ | SDA | ENABLE | 3V3 | THERM (unused) | INT (unused) | V+ | GND |
| Row toward the middle | GND | V+ | SCL | DIN | BCLK | FSYNC | DOUT (unused) | V+ | GND |

Both ends are GND then V+, so find position 1 with a multimeter before soldering: **ENABLE (edge row, position 4)
measures 5.1 kΩ to GND.** Then bridge ENABLE to its neighbour 3V3 (edge row, positions 4 and 5) with a blob of solder:
the amplifier is switched over I2C only. The module has no pull-ups on SDA and SCL; the board's 2.2 kΩ serve.

**PD trigger.** With power disconnected, open the factory 5 V and 1A jumpers. Close only 9 V and 2A.
Use a USB-C PD supply listing **9 V at 3 A** on the port in use. Leave the I2C pads unconnected.
Solder the wires directly to + and −. The screw terminal does not fit under the driver.

The [power budget](../../docs/hardware.md#music-power) includes the display as well as the amplifier.
Before connecting either load, verify 9 V at the trigger and 5 V at the buck output. If the trigger
stays at 5 V, check the charger profile and jumpers. A buck fed from 5 V may leave the display below its
supply range. Use the separate 5 V build for a plain USB supply.

## Optional Thread radio

The optional headerless ESP32-H2-Zero sits on the raised land on the outside of the speaker lid.
The shallow wiring pockets are blind. Keep the seal and lid screws intact. Fit the lid first and attach the
radio through the open front with a 10 × 12 × 1 mm removable foam pad. Put the components toward the screen,
USB end up and antenna down. Remove the radio before servicing the lid.

Use flat, insulated J8 contacts. The model leaves only 0.15 mm between the UART contacts and camera ribbon.
Take 5 V and ground from the existing buck leads at J8. The board clears the PCB by 1.75 mm.
Check the actual solder joints and ribbon before closing. Do not force the bezel down.

![Thread radio on the speaker lid, with the camera ribbon and J8 leads](renders/radio.png)

See [wiring and setup](../../docs/hub.md) before assembly. These are CAD clearances. The fit and antenna range still need a physical test.

## Assembly

The box is finished outside the dome, the bezel on the bench, and the two are connected while both lie open; only
then does the box go into the dome, with the bezel following on its cables.

1. **Check the fit** with `fit_test.stl`: the glass should drop into the ring from behind and sit flat on the lip,
   with the picture fully inside the opening.
2. **Radiators.** Remove the wing nut and loose washers from each rod. Leave any fixed block intact.
   Check its dimensions against the [travel limits](#to-confirm-on-the-real-parts). Then peel the foam ring off the back of each flange. Lay a foam gasket on the flange's **front** face, bring the radiator into the box through the open
   front and set it against a flat side from inside, cone outward in the hole. Screw it on from inside with four
   M3 × 8 socket-head screws: the 2.5 mm hex key's long leg in the screw, its short leg turned by hand inside the
   box. They cut their own thread in the side wall. It fits any of the four ways round. Then the other side.
3. **Driver.** Fit the foam gasket over the basket and solder the 15 cm pair to the tabs on the bench
   (red to +). For the [5 V build](#fallback-build-without-the-amplifier-kit) use the board's lead instead.
   Guide the wires through the floor first. Insert the driver magnet first from below, tabs toward the
   open front. Keep the leads clear of the gasket and seat the flange against the 6 mm shoulder.
   Fasten it with four M3 × 12 screws from below.
4. **Speaker lead.** Feed the free end through the small hole in the back of the box and seal the hole
   around it with putty. Seal the unused lead hole in the lid too. Check that the wires clear both radiators.
5. **Cup and lid:** cut the cup's gasket from the foam (the flange's outline with the window and the two screw
   holes), lay it on the cup's flange and screw the cup behind the window in the lid with two M2 × 8 countersunk
   screws from the lid's front, the heads flush. Cut the lid's gasket: lay the box rim down on the foam and draw round
   the rim inside and out, with a round tab (D7) over each of the seven screw bosses inside it; cut it out and poke the
   screw holes through the tabs. Lay it on the rim, put the lid on and drive the seven M3 × 10 screws crosswise until
   the foam is squeezed to about half (the lid then sits 0.5 mm off the rim all round). Snug, not tight: they cut
   their own thread in plastic. The box must be airtight: the radiators only work if the only way out for the air is
   through them. Stick a foam pad on each of the lid's four posts.
6. **Amplifier and buck converter:** solder the wires to the amplifier module's pins (the table above) and to the
   buck converter's pads first. Set the module on the back of the box with its pins in the pocket and its screw
   terminal pointing away from the pocket, and screw it down with two M2 × 6 screws in its edge notches. Clamp the
   speaker pair in its terminal. Stick the buck converter into the shallow recess below it with foam tape. Lay the
   seven signal wires and the 5 V pair side by side up the back, into the groove over the top of the box and down
   the front of the lid, tape them down, and solder the two pin strips to their ends (about 10 cm should hang free
   in front of the lid).
7. **Trigger board:** set its jumpers, solder the 9 V pair to it, and screw it to the two small posts at the back of
   the dome's floor with two M2.5 × 5 socket-head screws, socket in the mouth: the 2 mm hex key's short leg in the
   screw, its long leg swinging level inside the dome. With the box still in front of the dome, join the 9 V pair to
   the buck converter's input and the amplifier's V+ and GND wires (solder and heat-shrink, or two lever
   connectors). The pair is 25 cm long for that; its slack folds into the space behind the box.
8. **Camera:** lay the bezel face down on a soft cloth. Turn the camera head so its flex points **up** and push it
   into the pocket in the band above the glass seat from behind, lens first, until the lens ring stops behind the
   lens hole. Lay the flex up through the slot.
9. **Board:** drop it into the bezel from behind, glass first, with its **USB-C ports at the bottom (6 o'clock)**.
   Plug the ribbon into the board's camera port, on its bottom edge beside the USB-C ports, from below.
10. **Connect:** stick the camera adapter board with foam tape flat on the front of the lid, centred, just above
    where the top edge of the board will be (37 mm above the screen's centre). Lay the box on its back beside the
    bezel, lid up, its top edge against the bezel's top edge. Plug the ribbon and the camera flex into the adapter,
    and the two pin strips into J8 (check the pins against the names on the board). Nothing goes on the board's SPK
    header or into its USB-C ports.
11. **Box into the dome:** fold the box over onto the bezel's back and slide it into the dome through the open
    front, back first, feeding the 9 V pair in behind it, the bezel following in front (the box has 0.5 mm round
    the bezel's screw tubes and 1 mm in the opening; the radiators' screw bosses pass with 1.4 mm), until it sits on
    the four posts. Put the bezel on the dome, the pin strips going into the lid's cup, and put the four M3 × 16
    screws in from below.
12. **Close:** screw the bezel down with the four screws from the back, M3 × 40 at the top and M3 × 35 at the
    bottom. The lid's posts now press the glass onto the lip. Snug, not tight: they cut into plastic.

![Cutaway](renders/cutaway.png)

The cutaway: the board (blue) behind the glass, the box with the driver (grey) hanging through its floor into the
sound chamber, the right-hand radiator (gold) inside the box's side wall with its rod passing over the driver's
magnet, the amplifier and the buck converter (green) on the box's back, and the trigger board with a USB-C plug in
the base.

![Electronics](renders/electronics.png)

The back of the dome taken away: the wires (orange) come over the top of the box in their groove to the amplifier;
the buck converter sits below it and the trigger board in the base.

### Fallback build without the amplifier kit

The same printed parts, without the trigger board, the amplifier module, the buck converter and their wires:

- **Cable:** a 90° USB-C cable goes in through the mouth at the back (it takes plugs up to 12.35 × 6.5 mm), over the
  two empty posts, along the floor of the sound chamber left of the driver (seen from the front), up through the
  slot in the chamber's front wall, and into the board's USB-C port marked "USB" (12.4 mm right of the middle of
  the board's bottom edge, seen from the front). Lay it in and plug it into the board before the box goes in
  (step 10).
- **Speaker.** Before step 3 cut the PH2.0 lead off the board's small speaker. Pass the cut ends through
  the lid hole 20 mm right of centre and down through the driver opening. Solder them to the loose
  driver (red to +). In step 4 seal the lid hole around the wire with putty. Plug it into the board's SPK header at step 10. Close the lead hole in the box's back with a pea of putty.
- The header cup is still screwed behind the lid on its gasket: it closes the window.
- The firmware finds no amplifier module and plays through the board's own (`SPK AMP auto`).

The kit can be fitted later: the driver comes out from below (its screws go into bosses in the box's floor), so a new pair can be soldered
to its tabs and pulled out through the lead hole in the back; the old lead is cut off at the lid.

## Tool access

`tools/tool_access.py` checks that every screw, nut and plug can be reached at its step of the assembly above, with
only the parts fitted by then in place: a screwdriver (a D6 shaft for M3, D4 for M2 and M2.5, 60 mm long from the
head or 75 mm for the bezel, then a D25 handle 80 mm long, swept over the screw's whole way in) must keep 0.5 mm from every part with its
shaft and must not touch with its handle; the screw itself is swept over its length plus 10 mm before it meets its
thread; where only an L hex key fits, the key (legs 20 and 60 mm) sits in the screw and its other leg is turned
round the screw's axis in 15° steps, and it needs 60° of free swing in one piece; a finger is a D16 probe with a
round end, 60 mm long, and a socket's latch is reached with a D5 probe. Smallest clearance of each, from the latest
run (51 checks, none failed):

| Screw, nut or plug | Step | Tool | Smallest clearance |
|---|---|---|---|
| H2 UART contacts on J8 | 10 | finger | 1.4 mm to PCB |
| 8 × M3 × 8 socket head, radiators to the flat sides, from inside the box | 2 | 2.5 mm L hex key, long leg in the screw, short leg swinging | 0.5 mm (screw to the box); the key swings 255° to all round |
| 4 × M3 × 12, driver into the floor bosses | 3 | screwdriver from below the box's floor | 4.6 mm (shaft to the box) |
| speaker pair onto the loose driver's tabs | 3 | finger, before mounting the driver | 0.5 mm to the basket |
| 2 × M2 × 8 countersunk, header cup to the lid | 5 | screwdriver from the lid's front | nothing in front; 2.4 mm (shaft to the cup's gasket, behind the lid) |
| 7 × M3 × 10 pan head, lid to the box | 5 | screwdriver from the front | nothing in front; 4.8 mm (screw to the lid's gasket, behind the lid) |
| 2 × M2 × 6, amplifier module | 6 | screwdriver from behind | 1.7 mm (screw to the module) |
| amplifier's terminal: speaker pair in, its two screws | 6 | finger and screwdriver from behind | 12.1 mm (finger), 11.6 mm (shaft) to the box |
| 2 × M2.5 × 5 socket head, trigger board to its posts | 7 | 2 mm L hex key, short leg in the screw, long leg swinging level | 0.9 mm (screw to the board); the key swings 135° |
| pin strips A and B onto J8 | 10 | finger, from behind (box beside the bezel) | 5.5 mm to the board |
| ribbon into the board's camera port, and its latch | 10 | finger and D5 probe, from below | 0.2 mm (finger) and 1.2 mm (probe) to the bezel |
| without the kit: USB-C plug into the board, speaker plug into SPK | 10 | finger, from below and from the left | 0.2 mm to the bezel |
| camera flex and ribbon into the adapter's sockets (three heights), and their latches | 10 | finger and D5 probe, from the front | 4.1 mm to the lid screws, 4.6 mm to the lid |
| 4 × M3 × 16, box to the posts | 11 | screwdriver from below the dome's floor | 0.6 mm (shaft in the D7.2 counterbore) |
| 4 × M3 × 40 (top) and M3 × 35 (bottom), bezel to the dome | 12 | screwdriver from the back through the dome | 0.6 mm (shaft in the D7.2 tunnel), handle clear of the dome |
| USB-C plug into the trigger board | 12 | the plug, from outside | 0.1 mm at the plug stand-in's sharp corners in the mouth |

The radiators' and the trigger board's screws take an L hex key because no straight driver fits: inside the box the
opposite flat side is 108 mm away, and the trigger board goes in before the box covers it.

What the check changed:

- **Radiator screws:** M3 × 12 screws went from outside the box through its flat sides, with nuts inside: from the
  open front, pliers reached two of the eight nuts. The screws now go in from inside the box with a 2.5 mm L key
  (M3 × 8 socket head through the flange), into blind D2.5 pilot holes in bosses D7 × 2.5 outside the flat sides
  (1 mm left at the end, so the box stays sealed); the bosses are 1.2 mm from the dome.
- **Driver screws:** M3 × 10 from below with nuts glued inside the box round the driver's basket, where no tool
  reaches them. The screws (M3 × 12) now cut their own thread in bosses D7 × 9.1 inside the floor, in blind pilot
  holes that leave 1.2 mm on top, so no nut is needed and the box stays sealed.
- **Bezel screws:** M3 × 10 with their heads 71 to 81 mm deep: a 60 mm shaft put the handle into the dome (up to
  2258 mm³) and the box, and the D6.8 tunnels left the shaft 0.4 mm all round. The screws are M3 × 40 (top) and
  M3 × 35 (bottom) now, with the heads seated 21 and 16 mm behind the device origin.
  The lower tunnels continue through the new band. A 75 mm shaft clears the dome with a D25 handle.
- **Box screws:** the D6.6 counterbores under the floor (0.3 mm round the shaft) are D7.2.
- **Trigger screws:** M2.5 pan head screws; a straight driver's handle cut into the dome (1542 mm³). They are socket
  head now, for the 2 mm L key.
- **Assembly order:** the camera flex went into the adapter on the lid with the box already in the dome and the bezel
  held 20 to 25 mm in front, where no finger reaches the socket. Now the box lies lid up beside the bezel, top edges
  together, while the flex, the ribbon and the pin strips are plugged (step 10), and is folded over and slid in with
  the bezel following (step 11).
- **Microphone holes:** moved to Waveshare's board (25.7 mm left and 24.1 mm right of the middle; they were at
  24.4 mm both sides).

Checks: `python3 case/orb-music/tools/checks.py write checks.json` and
`python3 case/orb-music/tools/tool_access.py write tools.json`, then
`solidcraft-cli run case/orb-music/orb-music.solidcraft.json --save orb-music.sc`,
`solidcraft-cli run checks.json --in orb-music.sc --results --json-out checks_out.json` and
`solidcraft-cli run tools.json --in orb-music.sc --results --json-out tools_out.json`, then
`python3 case/orb-music/tools/checks.py report checks_out.json` (collisions, the radiators' strokes, the box's way in,
overhangs, volumes) and `python3 case/orb-music/tools/tool_access.py report tools_out.json` (this table; it exits
with 1 on a failure).

## Design numbers

Coordinates: the ball's centre is the origin. "Device" numbers have y going back from the screen and z up the screen,
with the Orb's origin (the face is the plane y = −22, the ball's centre 18.7 mm behind the device origin); the
standing pose is the device tilted back by 24° about the ball's centre, with the floor at z = −66.2.

| What | Value |
|---|---|
| Ball | D155 with a 6 mm straight band above the base, 2.4 mm nominal wall; the face is the plane 40.7 mm in front of the centre (the Orb's D131.8 circle with a 0.8 mm round edge); 143.7 mm tall |
| Glass, camera, mics, seam | as on the Orb, in device coordinates: opening D112, seat D115.6 × 6.6 behind a 1.2 mm lip, camera 64 mm above the glass's centre, seam at device y = −14.2 |
| Screws | 4 bosses D10 round the glass's centre: 45° and 135° at 61 mm, 215° and 325° at 60.5 mm; D2.5 × 6 pilot holes in the bezel, D3.4 clearance and a D7.2 tunnel from the back in the dome, the heads seated 21 mm (top two) and 16 mm (bottom two) behind the device origin |
| Glass hold | four D5 posts on the lid press the glass's border at 30°, 150°, 235° and 305°, 55 mm out (inside the seat); 0.6 mm gap, so 1 mm foam is squeezed by 0.4 mm |
| Speaker box | the ball's inside less 1.5 mm, clipped by a D133 cylinder round the device's y axis (so it passes the opening), flat sides 114.4 mm apart for the radiators, a flat back for printing, notched round the bezel's screw tubes; 2.4 mm walls, 3 mm flat sides and floor; 0.662 l of air inside, about 0.59 l net. The lid is its 2.4 mm front wall, split on the plane of the box's inside face |
| Driver | ND65-4 face down under the box's floor, its axis through the ball's centre (standing pose): flange and a 1 mm gasket against a 6 mm seat under the 3 mm floor, the flange's back 52.8 mm below the centre, the magnet's top 10.8 mm below it; hole D54 with a 45° teardrop top; four bosses D7 × 9.1 inside the floor on a D66 circle, each with a blind D2.5 pilot hole that leaves 1.2 mm on top |
| Radiators | DMA58-PR inside the box's sides, facing ±x, their axis 8.7 mm behind and 1.0 mm below the centre (standing pose): a 1 mm gasket between the flange's front face (53.2 mm out) and the wall's inside (54.2 mm), the flange's rear 49.7 mm out; holes D51 with a 45° teardrop top; four bosses D7 × 2.5 outside each flat side on a 45.5 mm square, each with a blind D2.5 pilot hole 4.5 mm deep that leaves a 1 mm cap. The rods point at each other and end 14.7 mm from the middle at rest, 7.7 mm at full stroke. The D16 blocks clear the magnet by 1.76 mm |
| Radiator grilles | 127 holes D3.05 on each side in rings of 1, 6, 12, 18, 24, 30 and 36 at 4.55 mm pitch (27.3 mm outer radius to the hole centres, 1.50 mm minimum web). Open area 928 mm², 64% of the radiator's cone |
| Sound chamber | 18 mm tall between the dome's 2.4 mm floor and the box's floor, with a 12 mm front divider, 8 mm cable slot and 6 mm gap above it for insertion; the driver's flange and rim hang in it, 4.8 mm between the rim and the floor (784 mm² open round the rim; with the driver inside the box it was 10 mm and 1634 mm²); a deflector cone D28 × 2.5 under the driver; 92 holes D3.6 in two rows of 46 around the base, with gaps at the lower bezel screw tunnels and the USB-C socket, 936 mm² (60% of the driver's cone) |
| Floor | flat at 66.2 mm below the centre, D97.6; four D10 posts at x = ±38 and y = ±20 mm with M3 holes counterbored D7.2 × 9.8 from below, into four bosses on the box's floor |
| USB-C | a mouth 14 × 8 mm with R2.5 corners at the back of the base, its lower edge 1.3 mm above the chamber's floor; two posts D5.5 × 2.1 with D2 pilot holes 15.24 mm apart, 47 mm behind the centre, carry the trigger board 2.1 mm above the floor, its socket's face 1.7 mm inside the dome's wall |
| Amplifier mount | on the box's flat back, 12 mm above the device axis: a recess 2 mm deep under the module, a pocket 12.5 × 19.5 × 5.5 mm for its pins and their wires, two D1.6 pilot holes 20 mm apart for its edge notches, a D3 lead hole 7 mm from its terminal; the box's wall is thickened inside so 1.7 mm (recess) and 2.0 mm (pocket) are left |
| Buck converter mount | a recess 34 × 17 × 0.8 mm in the box's back below the amplifier (1.6 mm of wall left) |
| Wire groove | 10 mm wide and 2.5 mm deep along the top of the box, 21° right of the top seen from the front: level in front, falling 3 in 4 (37°) to the back face, where it is 4.6 mm deep; 2.4 mm walls |
| Lid joint | the box's rim 0.5 mm behind the lid, where a 1 mm foam gasket is squeezed to half; seven bosses D7 inside the rim, at device (x, z) = (0, 61.5), (±39.5, 47.1), (±39.5, −47.1) and (±15, −53) mm, joined to the wall and ending in a 50° slope (the lowest two run into the floor and stop 1 mm clear of the driver's hole), each with a blind D2.5 pilot 8.6 mm deep (1 mm of plastic round it and 0.9 mm beyond its end); D3.4 holes in the lid; M3 × 10 pan heads (7.1 mm of thread), their heads 2.5 mm from the camera adapter, 2.6 mm from the dome and 7.5 mm from the bezel |
| Header cup | a window 30.5 × 9 mm in the lid in front of J8's pins 19–24 and 35–40, and a cup 1.2 mm thick behind it on a 1 mm foam gasket squeezed to half, its flange 34.7 × 23.5 mm with two bosses D5.5 (below the window's one end and above its other, at device (x, z) = (11, 9.5) and (32, 27.5) mm), each with a blind D1.6 pilot 5.6 mm deep; two M2 × 8 countersunk screws from the lid's front (countersinks D4.1 × 90°): 5.8 mm of room behind the PCB envelope for the two pin strips, 0.57 mm from the cup's flange to the box's wall round one of the bezel's upper screw tubes |

### Checks

SolidCraft checked the following fits with `inspect.clearance`. The report flags unexpected collisions
and requires at least 1 mm between each moving radiator assembly and the driver at full inward travel.

- the glass, the PCB envelope (85.5 × 65 × 9.5 mm, 28 mm below and 37 mm above the screen's centre), the 90° USB plug
  of the fallback build, the camera adapter board, the camera head and its 66° view cone clear the bezel, the dome,
  the box, its lid and the cup, except the camera holder's three crush ribs (0.54 mm³, as meant and as on the Orb)
- the driver stand-in (rim, flange with gasket, basket, magnet and screw heads) clears the box, the lid and the dome;
  its flange is 1.0 mm from the floor posts
- each radiator stand-in at rest (flange, gasket, surround, basket with its side tab in all four positions, rod,
  D16 block and screw heads inside) clears the box, the lid, the cup, the dome and the driver: 1.0 mm to the lid; the screw bosses
  outside the flat sides are 1.2 mm from the dome
- **inward, full 7 mm stroke** (the cone's back, D25.7, to 28 mm behind the flange, and the rod to 42 mm, with a
  3.5 mm flange). The D16 × 6 mm block on either rod clears the magnet by 1.76 mm. The rods remain
  15.4 mm apart and the moving parts stay at least 12.8 mm from the cup, the lid and the box
- **outward, full 7 mm stroke** (a D48 cylinder to 9.5 mm in front of the flange's front face, plus 0.5 mm for a
  squeezed gasket): 3.9 mm to the inside of the dome and its grille, 1.5 mm all round in the box wall's D51 hole.
  The whole outward travel is usable
- the trigger board on its posts, a straight USB-C plug (12.35 × 6.5 mm) in the mouth, the amplifier module, the
  buck converter, the two pin strips on J8 and the wires at their tight spots (in the groove, on the lid, on the
  box's back) clear everything: 8.2 mm from the amplifier's terminal to the dome, 10.3 mm from the buck converter,
  2.5 mm from the wires where they leave the groove at the back, 0.8 mm from the pin strips to the cup's floor,
  0.1 mm between the flat row of wires on the lid and the PCB envelope, 0.08 mm at the plug stand-in's sharp corners
  in the mouth (a real plug's are round)
- the lid's screw heads clear the camera adapter (2.5 mm), the dome (2.6 mm), the bezel (7.5 mm), the wires on the lid
  (7.8 mm), the glass (8.1 mm) and the PCB envelope (10.1 mm); the radiators are 3.7 mm from the cup and 0.54 mm
  from the lid's gasket (1.0 mm from the lid)
- SolidCraft could not resolve the exact contact between the box rim and the compressed foam gasket.
  Moving the gasket forward by 0.05 and 0.10 mm gave 0.0500 and 0.1000 mm gaps at the rim
- the box clears the dome; the box with its lid, its gasket and screws, the cup, the driver, both radiators, the amplifier, the buck
  converter and the wires fitted clears the dome and the trigger board 5, 10, 15, 20, 25, 45 and 75 mm further
  forward along the face normal. At the tightest sample, 10 mm out, the harness passes the dome by 0.36 mm.
  Keep the wires flat in their channel. The front posts sit 38 mm either side of centre to clear the
  64 mm driver flange as it passes between them
- overhangs at 45° (`inspect.overhang.report` on the print-placed parts): box 2170 mm² including the new seat, bridges and the undersides of the radiator bosses (see
  [Print settings](#print-settings)); lid 0 mm² (only its face on the bed); cup 279 mm² (its roof, and the ends of its two pilot holes). On the box the
  check could not measure two trimmed faces
- wall thickness where walls changed, measured with a probe through each: flat sides 3.0, floor 3.0, back 2.4, lid
  2.4, under the wire groove 2.4, over the pin pocket 2.0, under the amplifier's recess 1.7, under the buck
  converter's recess 1.6, the cup 1.2 mm; round every pilot hole of the lid's and the cup's screws 0.95 mm and beyond
  their ends 0.9 mm (probes cut round each in SolidCraft: every one took the full volume of plastic)

**Airtight:** the box is one print with closed walls; the lid and the cup close on 1 mm foam gaskets squeezed to half
(the lid's covers the rim and the faces of its seven screw bosses, so air cannot reach the screw holes from inside),
their screws go into blind pilot holes, both lead holes are stopped with non-hardening putty, the driver and the radiators sit on foam gaskets that cover their screw holes, the recesses in the back are
closed by 1.6 mm of wall or more, the amplifier's pilot holes end 1.5 mm inside the thickened wall, the four floor
bosses' pilot holes end 0.4 mm under the bosses' tops, and the driver's and the radiators' screws go into blind
pilot holes (1.2 mm and 1.0 mm left at their ends).

**Open areas.** Each radiator grille has 928 mm² of openings. The base has 936 mm², with two rows
of 46 holes. The lower row spans 278.4° at 4.8° pitch and the upper row spans 275.53° at 4.67° pitch.
Both skip the two lower bezel tunnels and the USB-C opening. Sampling the vent edges through the
wall gives about 0.94 mm of plastic at the closest tunnel. The 4.8 mm gap around the driver's rim
provides 784 mm², half the cone area. Peak air speed there is 4.8 m/s in the model.

**Stability.** The D97.6 floor is unchanged. The driver sits 6 mm lower relative to the glass, and
the shell above the base is 6 mm taller. The five printed parts would weigh about 378 g in solid PLA.
Infill, cable drag and feet affect the result. Test a tap at the top of the screen and sideways cable
pull on the assembled unit before relying on its resistance to sliding or tipping.

### To confirm on the real parts

- **The radiator's rod.** The stand-ins cover Dayton’s D3.9 rod ending 35 mm behind the flange and
  the D16 × 6 mm block in the [drawing](https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf).
  At rest the nearest end of each block is 22.7 mm from the centre plane. Check this dimension and the
  block diameter. Leave factory-fixed parts in place. Check for rubbing or contact before applying power.
  A different block or a retained tuning weight needs a new travel check.
- **The radiator's flange:** 3.0 mm thick on the drawing, 3.5 mm in the 3D model (the design takes 3.5 mm; the
  M3 × 8 screws reach 3.5 mm into the boss with it, 4.0 mm with a 3.0 mm flange); holes D3.3 on the drawing, D3.5 in the model (M3 passes both); the one tab on the side of
  its basket (0.5 mm proud of the D50 body) is inside the box here and clears in any position.
- **The box's net volume:** whether the cone's back is solid, as in Dayton's model, or open to the box (then the net
  volume is up to 0.02 l larger). Measure fb and set `SPK FB`.
- **The driver:** the motor's size (D35.6 × 24.6 mm, read from the drawing; the stand-in takes D38) and how far its
  dust cap comes out of the rim at full stroke: the deflector's tip is 2.3 mm below the rim's plane.
- **The amplifier module's pin order** (the multimeter rule above), and that its pins are about 4 mm long: the
  pocket is 5.5 mm deep.
- **Header J8's height.** Waveshare's drawing gives 15.1 mm for the whole board (9.1 mm behind the glass) but not the
  socket strip alone; the cup leaves 5.7 mm above a strip that reaches the full 9.1 mm, enough for a straight pin
  strip with the wires soldered flat onto its tails.
- **The board's position behind the glass.** Waveshare's drawing puts the PCB 4.5 mm off-centre (its USB-C edge
  28 mm from the screen's centre, its header edge 37 mm), and the stand-ins here follow it; the Orb uses the same offset. With the USB-C ports at the bottom the PCB reaches 37 mm above the centre: check that the camera adapter
  board has its place above it, that the two mic ports sit under the mic holes (25.7 mm left and 24.1 mm right of
  the middle, scaled off Waveshare's board photo, ±0.3 mm), and that the camera ribbon has room behind the board on its
  way down to the camera port at the bottom edge.
- **The camera flex** (50 mm) spans the bezel's and the box's top edges laid together at step 10.
- **The trigger board:** that its socket stands about 0.9 mm proud of the board's edge, as the stand-in takes it,
  which side its jumpers are on, and that it comes with its screw terminal loose.
- **The buck converter's output on a 5 V input** (dropout during startup).
- **The heights under the driver:** the trigger board's inner end lies under the driver's flange with 6.1 mm above
  the board: enough for wires soldered on top, not for its screw terminal.

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-music/tools/render.py -- <stl_dir> case/orb-music/renders`
with these STLs exported from SolidCraft in the standing pose into `<stl_dir>`: `asm` (Bezel, Orb, Box and BoxLid);
for the cutaway `half` (their halves cut at x = 0, the x ≥ 0 half, LidGasket's half, HeaderCup and CupGasket), `driver_half`, `radiator` (PrR),
`boards_half` (Amp, Buck and Trigger cut the same way), `plug_half` (PlugC), `wires` (Harness) and `j8` (J8Plug,
J8PlugB); for the electronics view `open` (Bezel, and Orb less everything behind y = 4 above z = −44), `box` (Box,
BoxLid, LidGasket), `driver`, `radiators` (PrR, PrL), `boards`, `plug` and `wires`.

For the radio view, export these additional STLs in the same pose and directory. Use `seat` (BoxLid),
`ribbon` (Ribbon and Adapter), `pins` (RadioPins and RadioPower), `radio` (Radio), `chip` (RadioParts),
`socket` (RadioUSB) and `antenna` (RadioAntenna). The STEP file contains the case parts only.
