# Cube Music case

The Cube with a bigger speaker: the same head, camera and friction hinge, on a larger round dome built for music. A
**Dayton Audio ND65-4** (2½" aluminium cone, 4 Ω) fires down into a sound chamber, as the Cube's driver does, with the
sound leaving through the perforated band round the foot. Two **Dayton Audio DMA58-PR** passive radiators sit inside
the dome's left and right walls, facing away from each other behind round grilles that follow the dome's curve, so
nothing sticks out. They give it about an octave more bass than a sealed box of the same size: the computed response
is 3 dB down at about 79 Hz against the Cube's 5 cm driver.

An **amplifier kit** in the base drives it. A USB-C PD trigger board behind the power socket asks the charger for
9 V; an I2S amplifier module (TI TAS2780) on that rail drives the ND65-4 with up to 8 W; a small buck converter makes
the head's 5 V from the same rail. All three sit outside the sealed box. The same printed parts also build without
the kit: see [Without the amplifier kit](#without-the-amplifier-kit).

The base is the Cube's dome, scaled up: a D142 cylinder rising into a half sphere, 134 mm tall, on a perforated foot
band. The head tilts from upright (0°) to 30° back (15° in the middle), as on the Cube. Power comes in through a USB-C
socket in the back of the foot band, as on the Cube.

The whole thing is 142 mm wide and 134 mm tall (the dome; the head's top is at 127.3 mm). At 15° it is 187.0 mm deep
(176.7 mm upright, 194.7 mm at 30°), and it weighs about 920 g.

The firmware is the Cube's: build it with `BOARD=cube`. **Speaker profile: nd65.** Set it once over USB serial with
`SPK PROFILE nd65` (see [`docs/sound.md`](../../docs/sound.md)); the profile has this box built in (0.70 l, tuned to
69.3 Hz). `SPK AMP auto`, the default, finds the amplifier module by itself and falls back to the module's own
amplifier without it. The profile puts a 55 Hz high-pass (0.8 × fb, 4th order) and a bass excursion limiter ahead of
the amplifier; without them, deep bass at full volume drives the cone past its 3.5 mm limit (see Speaker below).

Nothing here has been printed or built yet: the fits are checked in CAD and the sound figures are computed.

![Front](renders/front.png)

![Three-quarter view, with the left radiator's grille](renders/three_quarter.png)

![Back, with the power socket in the foot band](renders/back.png)

![Base with the sound holes](renders/base.png)

![Upright, at 0°](renders/side_0.png)

![At 15°, the middle](renders/side_15.png)

![Tilted back 30°](renders/side_30.png)

## Why D142

The brief was a dome of about D110 to D125. The two radiators set the size instead:

- **Opposed on one axis.** They face left and right on one axis, so their reaction forces cancel and the base does
  not rock on the desk.
- **Inward.** Each DMA58-PR has a D50 body 21 mm deep behind its flange, and the two bodies must pass the driver's
  basket. With the flanges' front faces 51 mm from the middle they clear it by 2.5 mm.
- **Outward.** The cones also move 7 mm outward, which carries the surround's crest to 9.5 mm in front of the flange,
  through a 3 mm seat plate. With 1.5 mm left to the wall, the wall's inside is 68.6 mm from the axis: D142.
- **A smaller base fails.** A D125 dome has 60 mm inside the wall. The radiators would have to sit 9 mm further in,
  inside the driver's basket, or on separate axes, so their forces would rock the device, or stick out of the wall.

The dome is still as low as the head allows. The driver sits 26 mm forward of the dome's axis and the radiators 5 mm
back, so the radiators' bodies pass behind the driver's basket and their rods 10.6 mm behind its magnet. That lets the
radiators sit low (axis 54 mm above the desk) and the half sphere start at 63 mm. A centred layout would need the
radiators above the magnet: a dome about 20 mm taller, with a neck under the head.

The first version of this base carried two ND65-PR with their weights. Their deeper frames gave the same D142, so the
outside has not changed: only the seats, the box's back wall and the bay behind it are new.

## Shared with the Cube

Everything above the base is the Cube's, unchanged, and is printed from the Cube's files:

| Part | Shared | Where |
|---|---|---|
| shell, cover (the head) | yes | [`../cube/stl/shell.stl`](../cube/stl/shell.stl), [`../cube/stl/cover.stl`](../cube/stl/cover.stl), and [`fit_test.stl`](../cube/stl/fit_test.stl) |
| boss and yoke (the hinge) | yes | [`../cube/stl/boss.stl`](../cube/stl/boss.stl), [`../cube/stl/yoke.stl`](../cube/stl/yoke.stl) |
| hinge hardware, camera, camera adapter, module | yes | as in the [Cube's parts list](../cube/README.md#parts-besides-the-print) |
| power socket board | only without the amplifier kit | the kit's PD trigger takes its place on the same two standoffs |
| dome (the sealed box), baffle, bottom | no: this folder | `stl/base_dome.stl`, `stl/base_baffle.stl`, `stl/base_bottom.stl` |
| driver | no | ND65-4 instead of the FRS 5 X, plus two DMA58-PR |

The timeline is a fork of the Cube's:

- `tools/gen_music.py` runs the Cube's own generator ([`../cube/tools/gen_cube.py`](../cube/tools/gen_cube.py)) for
  the head, the checks' stand-ins, the placement and the hinge, and adds only its own base.
- In the exported `cube-music.solidcraft.json`, the first 122 steps (the head, the boss, the yoke, the hardware and
  their placement) match `../cube/cube.solidcraft.json` step for step.
- The Hinge step also matches, apart from its internal id and parameter names. One step follows it: the head's half
  of this device's eight-wire stand-in turns with the head.

Change the head or the hinge in `gen_cube.py`, and both devices follow.

## Files

| File | Print | Count |
|---|---|---|
| `stl/base_dome.stl` | upright, on its open bottom (already placed), no supports | 1 |
| `stl/base_baffle.stl` | flat (already placed), no supports | 1 |
| `stl/base_bottom.stl` | floor down (already placed), no supports | 1 |
| the Cube's `shell`, `cover`, `boss`, `yoke` (and `fit_test`) | as in the [Cube's table](../cube/README.md) | 1 each |

The source is `cube-music.solidcraft.json`, the full SolidCraft timeline, with `cube-music.step` for other CAD tools.
In `tools/`:

- `gen_music.py` writes the batch files the timeline was built from, the checks, and the export batches for the STEP
  file, the STLs and the render meshes (its first lines list the `solidcraft-cli` commands);
- `pr_box.py` is the speaker model;
- `stability.py` holds the tipping numbers;
- `tool_access.py` checks that every screw, nut and plug can be reached at its step (see [Tool access](#tool-access));
- `render_kit.py` renders the view of the amplifier kit.

The renders come from the Cube's Blender script, run as
`Blender -b -P case/cube/tools/render.py -- <meshes> case/cube-music/renders 80`, and the view of the kit from
`Blender -b -P case/cube-music/tools/render_kit.py -- <meshes> case/cube-music/renders`. The meshes are the ones the
Cube's README describes, plus `extra_<t>.stl` with the two radiators and the socket board, and `kit_case.stl` and
`kit_boards.stl` for the kit's view. The response plot comes from
`uv run --with numpy --with matplotlib python case/cube-music/tools/pr_box.py case/cube-music/renders/response.png`.

## Print settings

Use PLA or PETG, matte black for the shell and graphite for the other six parts as shown, or one colour
throughout. Use a 0.4 mm nozzle, 0.2 mm layers, 3 walls and 15% gyroid. Give the dome and the baffle 4 walls
so they stay stiff and quiet, and the boss and the yoke 4 walls and 40% infill.

The dome is a hollow box inside a closed solid. Three regions are closed off and print as plain infill:

- everything above the box's roof;
- the two blocks that carry the radiators' seats;
- the back behind the box's back wall, round the bay for the amplifier.

So the dome is 541.5 cm³ in CAD but about 200 cm³ of plastic: its 117,200 mm² of surface at about 1.2 mm of walls and
skins, plus 15% of the rest. The baffle is 32.1 cm³ and the bottom 57.4 cm³. With the Cube's head and hinge parts
(49.0 cm³ solid), the device takes about 320 cm³, or about 400 g of filament.

No supports anywhere:

- **Box roof:** two 45° slopes meeting in a ridge 119.5 mm above the desk, along the radiators' axis. At the ridge's
  two ends the roof runs into the dome's inner sphere, which is up to 55° from vertical there on about 100 mm².
- **Radiator chambers:** the chambers between the seats and the grilles are round with a 45° point on top. The seat
  plates' D51 holes bridge only the plates' 3 mm.
- **Bay:** a shaft with straight walls and a 45° roof, open to the dome's underside. The two ledges the amplifier
  seats on are the only flat overhangs in it: 7 mm wide and 2.3 mm deep, over a 4 mm round groove.
- **Box foot:** the box's foot widens at 45°. Where the floor is notched for the driver's frame, the overhang is
  under 2 mm.
- **Pads:** the two front screw pads taper 45° at their tips.
- **Yoke seat:** the seat has two shallow reliefs, for the cheeks and for the boss's swing, which bridge at most 28 mm.
- **Grilles and band:** the grilles' 2 × 173 holes and the foot band's 431 holes are D2. The power socket's mouth
  bridges 9.4 mm.

## Parts besides the print

Everything in the [Cube's list](../cube/README.md#parts-besides-the-print) except:

- the Visaton driver;
- the two M3 × 10 driver screws;
- the four M3 × 25 bottom screws;
- the putty (the Music needs its own, below);
- the silicone sheet cut to the Cube's plinth (the Music has no plinth);
- the power socket board, when you build with the amplifier kit.

Instead, add:

| Part | Note |
|---|---|
| Dayton Audio ND65-4 | 2½" aluminium-cone full-range driver, 4 Ω, Xmax 3.5 mm, 64 mm square frame, four D4.2 holes on a D66 circle, 52 mm cut-out, 48 mm deep, about 181 g ([Dayton](https://www.daytonaudio.com/product/63/nd65-4-2-1-2-aluminum-cone-full-range-driver-4-ohm), [Parts Express](https://www.parts-express.com/Dayton-Audio-ND65-4-2-1-2-Aluminum-Cone-Full-Range-Driver-290-204)). |
| 2 × Dayton Audio DMA58-PR | 2" passive radiator, Fs 39.8 Hz, Mms 6.7 g, Xmax 7 mm. A 56 mm square flange with four D3.3 holes on a 45.5 mm square, a D50 body, 38 mm deep with its rod ([Dayton](https://www.daytonaudio.com/product/1625/dma58-pr-2-dma-series-passive-radiator), [spec sheet](https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf)). Used bare: take the wing nut off the rod and add no mass. |
| 4 × M4 × 10 screws with nuts | Hold the driver to the baffle, from below. |
| 8 × M3 × 12 socket-head screws (ISO 4762) and 8 M3 washers | Hold the radiators to their seats from inside the dome; they cut their own thread in the 9 mm deep D2.5 pilots. The washers keep the heads from sinking into the gasket on the flange's rear. An L-shaped 2.5 mm hex key turns them: a screwdriver does not fit between the two radiators. |
| 4 × M3 × 25 socket-head screws (ISO 4762) | Clamp the bottom, the baffle and the dome together, from below. They cut their own thread in the dome's 10 mm deep D2.5 pilots. |
| 1 mm craft foam (EVA) | Three gaskets. One D142 disc on the baffle seals the dome and is the driver's gasket too; cut a D52 hole at the driver's centre and holes at the baffle's eight screw holes, and a slit for the two supply wires at its round hole at the back. One 56 mm square with a D51 hole and four D3.5 corner holes on a 45.5 mm square goes on each radiator seat. |
| Non-hardening putty (plumber's putty or Blu Tack) | Seals the three wire holes and the four driver nuts. |
| 8 small rubber feet (about 8 mm, self-adhesive) | Evenly round the foot ring. Rubber, not felt: felt lets it slide when you touch the screen. |

The amplifier kit:

| Part | Note |
|---|---|
| Adafruit HUSB238 USB Type C Power Delivery Dummy Breakout ([product 5807](https://www.adafruit.com/product/5807), [guide](https://learn.adafruit.com/adafruit-husb238-usb-type-c-power-delivery-breakout)) | The power socket and PD trigger: 20.3 × 23.5 mm, two D2.5 holes 15.24 mm apart beside the socket, as on the Cube's socket board. It comes with a loose 3.5 mm two-pole terminal block, which goes on top at the end away from the socket. Set to 9 V with its solder jumpers. |
| Pimoroni Audio Amp Module for Yukon ([PIM689](https://shop.pimoroni.com/products/audio-amp-module-for-yukon), [schematic](https://cdn.shopify.com/s/files/1/0174/1800/files/PIM689_schematic.pdf)) | The amplifier: TI TAS2780 ([datasheet](https://www.ti.com/lit/ds/symlink/tas2780.pdf)), mono, I2S in, 24 × 20 × 15.3 mm, with a screw terminal for the speaker on one side and a 2 × 9 pin header (2.0 mm pitch) on the other. |
| Waveshare DC-DC Buck Mini Module ([Berrybase WS-29036](https://www.berrybase.de/waveshare-dc-dc-buck-mini-module-bis-zu-4a-500khz-5-36v-eingang-3-3v-oder-5v-ausgang)) | 33 × 16 × 5.7 mm, 5 V out as shipped, solder pads. Feeds the head. |
| 2 × M2 × 6 pan-head screws | Hold the amplifier module at its two edge notches; they cut their own thread in the bay's two ledges. |
| 2 × M2 × 5 screws | Hold the trigger board on its two standoffs (the Cube's two). |
| Wire | Flexible stranded wire with silicone insulation. 0.25 mm² red and black: 2 × 40 cm for 5 V and GND to the head, 6 × 10 cm for the 9 V wiring in the base, 2 × 15 cm for the driver. AWG 30 in six colours, 40 cm each, for 3V3, SDA, SCL, BCLK, FSYNC and DIN. Heat-shrink tube. |
| 8 single pins, 2.0 mm pitch (cut from a pin strip) | For the module's header P3; see Wiring. |
| 1 mm double-sided foam tape | Holds the buck in the bay (and the amplifier on its ledges, if they print badly). |
| USB-C cable and a PD charger rated for 9 V at 3 A | Check the 9 V profile on the specific port. |

## Wiring

| From | To |
|---|---|
| Trigger + (9 V) | amplifier V+ (one of its V+ pins), buck VIN |
| Trigger − | amplifier GND, buck GND |
| Buck 5 V out | module header P3, pin 2 (5V) |
| Buck GND | P3 pin 4 (GND) |
| P3 pin 1 (3V3) | amplifier 3V3 (bridged to ENABLE on the amplifier module) |
| P3 pin 3 (GPIO7, SDA) and pin 5 (GPIO8, SCL) | amplifier SDA and SCL |
| P3 pin 7 (GPIO2) | amplifier BCLK |
| P3 pin 9 (GPIO3) | amplifier FSYNC (LRCK) |
| P3 pin 11 (GPIO4) | amplifier DIN |
| Amplifier screw terminal + and − | ND65-4 + and − |

Eight wires run up to the head: 5V, GND, 3V3, SDA, SCL, BCLK, FSYNC and DIN. The driver's pair stays in the base.

**The module's header P3.** The 4B's back has a socket strip of 2 × 14 contacts at 2.0 mm pitch: two 2 × 7 headers
end to end. In Waveshare's drawing it lies 20.4 mm above the module's centre and runs from 6.9 to 34.9 mm from the
centre toward the side with the USB-C ports. P3 is the half nearer the ports. Its labels read `3V3 7 8 2 3 4 5` along
the upper row (pins 1, 3, 5 … 13, pin 1 at the ports' end) and `5V GND 37 38 20 21 22` along the lower (pins 2 to
14). Go by the labels, not by counting. The 5V pin is the board's 5 V rail behind its USB-C inputs' ideal diodes, so
the buck does not feed back into a computer on the module's own port. Never put more than 5.25 V on it.

The cover leaves 5 mm behind the module, which is too little for a plug: a straight 2 × 7 pin header is 2.0 mm of body
and 2.8 mm of tails before any wire. Solder each wire to the side of a single 2.0 mm pin so that it leaves along the
module's back, sleeve it, and push the eight pins into their contacts. Keep everything within 4 mm of the module's
back, as the model's stand-in does.

**The amplifier module's header** (from Pimoroni's Yukon pinout and the module's schematic; not measured). Hold the
module with the header along one edge. The row at the board's edge and the row toward its middle have nine pins each:

| Position | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|---|---|---|
| Edge row | GND | V+ | SDA | ENABLE | 3V3 | THERM | INT | V+ | GND |
| Middle row | GND | V+ | SCL | DIN | BCLK | FSYNC | DOUT | V+ | GND |

- Both ends are GND, then V+. To find the end where position 1 is, use a multimeter: ENABLE (edge row, position 4)
  measures 5.1 kΩ to GND. Do this before any soldering.
- Bridge ENABLE to the 3V3 pin beside it (edge row, positions 4 and 5) with solder, so the amplifier is switched
  over I2C alone.
- THERM, INT and DOUT stay open. The I2C address is 0x38, and the module has no pull-ups: the 4B has them.

**PD trigger.** With power disconnected, open the factory 5 V and 1A jumpers. Close only 9 V and 2A.
Use a USB-C PD supply listing **9 V at 3 A** on the port in use. Leave the I2C pads unconnected.
Fit the two-pole terminal on top, away from the USB socket.

The [power budget](../../docs/hardware.md#music-power) includes the display as well as the amplifier.
Before connecting either load, verify 9 V at the trigger and 5 V at the buck output. If the trigger
stays at 5 V, check the charger profile and jumpers. A buck fed from 5 V may leave the display below its
supply range. Use the separate 5 V build for a plain USB supply.

## Optional Thread radio

Use the shared [Cube shell](../cube/stl/shell.stl). Fix a headerless ESP32-H2-Zero to the flat inside
the top of the camera band with a 12 × 12 × 1 mm removable foam pad. Face the components down, USB toward the
side with the buttons and antenna toward the camera. Route the four short leads under the USB end to P2.
The wires stay in the moving head. No wire goes through the hinge.
Seat the P3 amplifier loom first and keep it below P2. Its model clears the radio leads by just 0.2 mm.

The radio envelope clears the shell by 0.5 mm and the cover by 0.75 mm. The lead envelope ends 0.1 mm from
the module at P2. Dry-fit the actual plug and check the cover through the full tilt range.

![Radio and internal lead path in the camera band, viewed from the back](renders/thread.png)

See [wiring and setup](../../docs/hub.md) before assembly. These are CAD clearances. The fit and antenna range still need a physical test.

## Assembly

The box is sealed with gaskets, screws and putty, not glue, so it can be opened again. As the
[Cube's assembly](../cube/README.md#assembly), with these changes:

1. **Fit test** (Cube step 1): unchanged.
2. **Trigger** (in place of Cube step 2):
   1. Set the trigger to 9 V and 2A and check its output (see Wiring).
   2. Solder the terminal block onto its top, at the end away from the socket, with the wire openings toward that
      end.
   3. Set the board on the bottom part's two standoffs at the back, socket out through the mouth in the foot band,
      and screw it down with the two M2 × 5 screws. Its far end rests on the low rib.
3. **Amplifier and buck:**
   1. Find position 1 on the amplifier module's header and bridge ENABLE to 3V3 (see Wiring).
   2. Solder the wires to the header's pins, each leaving sideways, flat over the board: red to a V+ pin and black
      to a GND pin (10 cm each), and the six thin wires to 3V3, SDA, SCL, BCLK, FSYNC and DIN (40 cm).
   3. Solder two wires to the buck's input (10 cm) and the 40 cm red and black pair to its 5 V output.
   4. Join three red wires for 9 V with solder and heat-shrink: the amplifier's V+ wire, the buck's input wire and a
      free 10 cm one that will go down to the trigger. Join the three black ones the same way.
4. **Radiators:**
   1. Remove the wing nut and loose tuning weights from each radiator. Leave any fixed block intact.
   2. Turn the dome upside down. Lay a foam square on the inside of one side seat, round its D51 hole.
   3. Lower a radiator in through the open bottom, cone first towards that seat. Lift it to the seat's height and
      slide it out against the gasket, so its surround sits in the hole.
   4. Screw it down with four M3 × 12 screws and washers from inside, evenly, until the foam is about half
      compressed. There are about 90 mm between the two radiators' flanges, too little for a screwdriver: put the
      2.5 mm hex key's long leg in the screw and turn it by its short leg.
   5. Do the other side the same way.
5. **Speaker** (Cube step 3):
   1. Lay the D142 foam disc on the baffle's top, holes over holes. Leave it whole over the baffle's window at the
      back.
   2. Set the ND65-4 on it face down over the big hole, and screw it down with the four M4 × 10 screws from below,
      nuts on top. Hold each nut with flat pliers from the frame's corner, tilted up a little so they pass over the
      baffle.
   3. Press a pea of putty over each nut, so the screw holes stay airtight.
   4. Solder 15 cm of red and black wire to its tabs (red to +) and twist the pair.
6. **Bay** (the dome still upside down; the bay is the shaft at its back):
   1. Stick the buck with foam tape to the outer side wall of the wider wing, the one with the larger hole in the
      box's wall.
   2. Hold the baffle beside the dome. Pass the driver's pair from inside the box through the smaller hole in its
      back wall into the bay and out of the bay's open bottom, and clamp it in the amplifier module's terminal
      (red to +) with the module in your hand: in the bay the terminal faces the narrow wing, where no finger fits.
   3. Lower the module into the pocket in the middle, header first and toward the buck, until its board rests on the
      two ledges. Its speaker terminal now faces you, with its wire openings toward the narrow wing.
   4. Fix it with the two M2 × 6 screws, one up each round groove. Each screw passes in the board's edge notch and
      its head holds the board's edge.
   5. Pass the eight wires for the head (two from the buck, six from the amplifier) through the larger hole into
      the box.
7. **Close the box** (Cube steps 4 and 5):
   1. Lead the eight wires across the box and out of the dome through the hole 7 mm below the centre of the yoke's
      seat. Their way is low along the baffle, under the radiators' rods, then up beside the driver's magnet. Tape
      them to the magnet so that they cannot touch a cone or a rod, and leave no loose slack in the box.
   2. Fill all three wire holes with putty, from both sides where you can reach.
   3. Pass the free red and black 9 V wires down through the slit in the foam and the baffle's round hole at the
      back, and set the dome on the baffle, its floor's notch over the driver's frame.
   4. Clamp the two wires in the trigger's terminal block (red to +), the dome and the baffle held aside, and set
      the baffle on the bottom part, the holes lined up.
   5. Screw the stack together with the four M3 × 25 screws from below, crosswise and evenly, until the gap between
      the dome and the baffle is about 0.5 mm all round.
   6. Check for leaks: push a toothpick gently through a grille's centre hole onto the radiator's cone. It should come
      back slowly, not spring straight back.
   7. Stick the eight rubber feet evenly round the foot ring.
8. **Yoke** (the first part of Cube step 6): thread the eight wires through the yoke's slot one after another, not as
   a bundle, set the yoke into the dome's seat and screw it down with its two M3 × 12 countersunk screws. Push the M4
   nylock into the pocket in its left cheek.
9. **Head, on the bench** (Cube step 6's boss and cover, then Cube steps 8 to 11; leave Cube step 7 out): thread the
   wires through the boss's window and the cover's hole, and screw the cover onto the boss as on the Cube. Fit the
   camera and the module as in Cube steps 8 and 9. In Cube step 10, push the eight pins into P3 (see Wiring) instead
   of splicing a speaker lead and soldering two power wires. Close the head as in Cube step 11, with its two
   M3 × 10 screws at the top: here the head is still in your hands, because with the head on the hinge the Music's
   dome stands behind those two screws at every angle. The module stays closed, and its built-in speaker stays
   silent, because the firmware keeps the module's own amplifier off while the kit's amplifier plays.
10. **Hinge** (the rest of Cube step 6): bring the closed head to the yoke from the front, its boss's tongue into the
    yoke's trough with an M4 washer on each side of it, and push the bolt in from the right through, in order, a
    washer and the two disc springs (outer edges together) under its head, the right cheek, a washer, the tongue, a
    washer and the left cheek, into the nut. Set the friction as in the
    [Cube's Hinge section](../cube/README.md#hinge): tighten until the disc springs are flat, then back off ¼ turn.

To open it later, take out the four screws and lower the bottom part: it hangs on the two 9 V wires, which come out
of the trigger's terminal block. The amplifier's terminal screws are then within reach of a small screwdriver through
the baffle's window and the foam.

![Cutaway through the middle: the driver firing down into the sound chamber, the right radiator on its seat, the gable roof, the bay with the amplifier and the buck behind the box, the trigger in the bottom part, the wires through the box and the hinge](renders/cutaway.png)

![The amplifier kit, the base cut open across the bay and seen from behind: the buck on the wing's wall, the amplifier hanging from its ledge with its terminal down, the trigger on its standoffs below the baffle](renders/electronics.png)

![The hinge at 0°](renders/hinge_0.png)

![At 15°](renders/hinge_15.png)

![At 30°](renders/hinge_30.png)

## Without the amplifier kit

The same printed parts build the device as it was before the kit, on a plain 5 V supply:

- The Cube's socket board (Adafruit 4090) goes on the same two standoffs, as in Cube step 2, with 40 cm of red and
  black wire on its VBUS and GND pads.
- Its two wires go up through the baffle's round hole into the bay and through the larger hole in the box's back
  wall. Close the smaller hole with putty.
- The driver's pair is 40 cm long and joins them: four wires cross the box and the hinge, as on the Cube.
- In the head, follow Cube steps 7 and 10: 5 V and GND to P3's pins 2 and 4, the driver's pair to the module's
  speaker lead.

The firmware needs no change: `SPK AMP auto` finds no amplifier module and uses the module's own NS4150B, which
gives 2.57 V rms at the firmware's ceiling, 1.9 W into the ND65-4. The bay stays empty.

## Speaker

A lumped Thiele-Small model of the driver, the two radiators (moving together) and the box's air spring with
leakage (QL 15), solved at each frequency (`tools/pr_box.py`). Every figure in this section is computed, none measured.

- **Driver and radiator data** are Dayton's:
  - ND65-4: Re 3.5 Ω, Le 0.44 mH, Fs 89.5 Hz, Qms 5.56, Qes 0.68, Mms 2.5 g, Cms 1.26 mm/N, BL 2.68 T·m,
    Sd 15.6 cm², Xmax 3.5 mm.
  - DMA58-PR: Fs 39.8 Hz, Qms 3.93, Mms 6.7 g, Cms 2.4 mm/N, Rms 0.43 kg/s, Sd 14.5 cm², Xmax 7 mm, bare.
- **Drive:** the firmware's ceiling. With the kit that is 5.31 V rms (7.51 V peak, 8.1 W into the driver's 3.5 Ω);
  with the module's own amplifier 2.57 V rms (1.9 W).
- **Level:** at 1 m, with the device on a desk (half space).
- **High-pass:** the firmware's nd65 profile, at 55 Hz, 4th-order Butterworth.

![Modelled response and excursion, 0.70 l net](renders/response.png)

**Net volume.** SolidCraft measures 604.4 cm³ of air in the box, counting the driver and the radiators as solid
stand-ins. Their real baskets are open, which adds about 96 cm³:

- each radiator's stand-in fills 54.7 cm³ of the box, and Dayton's own model of the part holds 21.8 cm³ of material:
  32.9 cm³ more air each, 66 cm³ for the two;
- the driver's stand-in fills 72.5 cm³, and the real driver is taken as about 43 cm³ (its motor and frame from its
  181 g, and the air in front of its cone): about 30 cm³. This one is an estimate, good to about 10 cm³.

That makes 0.70 l net, the figure the firmware's profile has built in. Over the range 0.65 to 0.75 l, F3 changes by
less than 2 Hz and the tuning by less than 2 Hz either way.

| Net volume | Tuning | F3 | Bass peak | F3 with the high-pass | Peak excursion with the high-pass and the kit: driver / each radiator | The same with the module's own amplifier |
|---|---|---|---|---|---|---|
| 0.50 l | 77.4 Hz | 84.2 Hz | +1.9 dB | 85.0 Hz | 4.01 / 3.85 mm | 1.94 / 1.87 mm |
| 0.60 l | 72.5 Hz | 79.9 Hz | +1.5 dB | 81.3 Hz | 3.83 / 3.97 mm | 1.86 / 1.92 mm |
| 0.65 l | 70.5 Hz | 78.4 Hz | +1.4 dB | 80.0 Hz | 3.75 / 4.00 mm | 1.81 / 1.93 mm |
| **0.70 l** | **68.8 Hz** | **77.3 Hz** | **+1.3 dB** | **79.1 Hz** | **3.67 / 4.01 mm** | **1.78 / 1.94 mm** |
| 0.75 l | 67.2 Hz | 76.4 Hz | +1.2 dB | 78.8 Hz | 3.59 / 4.01 mm | 1.74 / 1.94 mm |
| 0.80 l | 65.8 Hz | 76.1 Hz | +1.1 dB | 78.6 Hz | 3.57 / 4.00 mm | 1.73 / 1.93 mm |

- **Tuning**: 68.8 Hz in this script. The firmware's model gives 69.3 Hz for the same box, because it takes the
  air's stiffness as 141.65 kPa where the script takes 138.8 kPa. The firmware's excursion limiter covers a box off
  its tuning (radiators ±10 %, suspensions ±20 %, ±0.05 l of air, and any two at once: within Xmax for every one, with
  the kit too, computed in its host tests, [`docs/sound.md`](../../docs/sound.md)). The real figure should still be
  measured and set with `SPK FB`, so that the bass EQ fits the box (see To confirm).
- **Response**: F3 77 Hz, a flat bass with a 1.3 dB rise; 79 Hz with the high-pass. Without the radiators, a sealed
  box of 0.70 l would be 3 dB down at 107 Hz.
- **Level**: about 88 dB at 1 m from 300 Hz to 1 kHz at the kit's ceiling, 6 dB more than the 81 dB of the module's
  own amplifier.
- **Excursion with the kit**: without a filter the driver would reach 6.3 mm at 39 Hz, where the radiators no longer
  load it, and pass its 3.5 mm Xmax everywhere below 62 Hz. With the 55 Hz high-pass it peaks at 3.67 mm, just over
  Xmax between 52 and 58 Hz: that is what the firmware's excursion limiter takes off (it holds the driver at
  3.15 mm, for the boxes of its tolerance set too). Each radiator peaks at 4.0 mm
  at 62 Hz, of the 7 mm it has. [`docs/sound.md`](../../docs/sound.md) has the firmware's own figures, which include
  its bass equaliser.
- **Excursion with the module's own amplifier**: 1.78 mm for the driver and 1.94 mm for each radiator with the
  high-pass.
- **Forces**: the two radiators face opposite directions on one axis and move together, so their reaction forces
  cancel and the base does not rock on the desk. The driver's force is vertical, into the desk.
- **Air speed** at the kit's ceiling, with the high-pass and the limiter:
  - each grille has 173 holes, 543 mm² open, 37% of the radiator's cone area, and carries its air at 4.3 m/s peak;
  - the foot band's 431 holes (1,354 mm²) carry the driver's air at 2.8 m/s peak.

  Both are well below the speed at which holes start to chuff. With the module's own amplifier they are 2.1 and
  1.4 m/s.
- **Not in the model**: the sound chamber and its holes form a small resonator, estimated near 2 kHz. The bay is
  closed off from the chamber by the foam disc, apart from the slit for two wires.

## Radiators and sealing

- **Seats:** each radiator is screwed from inside onto a flat seat, a 3 mm plate 52 mm from the middle with a D51
  hole. Its 1 mm foam gasket compresses to about half; 2.5 mm of gasket is left between the hole and the middle of
  each flange edge, much more at the corners where the screws are. The plate is the face of a solid block that fills
  the dome's side from the floor to 42 mm above the radiator's axis and back to the box's back wall, so the round
  wall needs no flat.
- **Chambers and grilles:** in front of each plate a round chamber, D55 with a 45° top, runs out to the wall. The wall
  in front of the cone is the grille: a centre hole and seven rings of D2 holes at 3.6 mm, inside a D54 circle,
  drilled straight through the curved wall. The grille is flush with the dome, and nothing sticks out.
- **Stroke:** the radiators have their full 7 mm both ways.
  - Inward, at 7 mm: the rods' tips are 11.0 mm apart, the rods 10.6 mm from the driver's magnet, and the radiators'
    bodies 2.5 mm from the driver's basket.
  - Outward, at 7 mm: the cone and surround, taken as a D48 envelope reaching 9.5 mm in front of the flange, stay
    1.5 mm behind the grille wall and 1.5 mm inside the plate's hole.
- **Screws:** each radiator's four screws go into blind pilots in the solid block, so they are no leak path.
- **Box joint:** the dome's floor rests on the baffle through a D142 foam disc pressed to 0.5 mm, and the four M3
  screws clamp the stack.
  - The disc's seal is 6.4 mm wide, 2.7 mm at the corners of the notch the floor needs round the driver's frame, and
    4.36 mm along the back wall, between the box and the bay (1.6 mm at the groove for the amplifier's front screw).
  - The two front screws pass through pads inside the box. The pads press the same foam round their holes, and their
    pilots are blind.
  - The two back screws are under the solid back, beside the bay.
- **Electronics outside the box:** the trigger sits in the bottom part, the amplifier and the buck in the bay. The
  bay is cut into the solid back behind the box's back wall and opens only downward, onto the baffle.
- **Remaining leak paths** are sealed with putty: the driver's four screw holes (under their nuts), the two holes in
  the box's back wall (D5.5 for the head's eight wires, D3.5 for the driver's pair) and the head wires' hole in the
  yoke's seat.

## Amplifier kit in the base

- **Trigger:** on the Cube's two standoffs, D2.5 holes 15.24 mm apart. The board file puts its socket's face 3.68 mm
  in front of the holes where the Cube's board has 2.64 mm, so the socket ends 4.6 mm inside the foot band instead of
  5.6 mm, and it sits 0.13 mm off the middle of the two holes. The mouth is 14.4 × 8 mm (the Cube's is 14 × 8) to
  keep room for the largest plug. The board reaches 9.5 mm further in than the Cube's, and a low rib carries that
  end. Its terminal block's top is 1.4 mm under the baffle.
- **Sound chamber:** the chamber is 13.6 mm tall and the amplifier 15.3 mm, so the amplifier is not in it. Only the
  trigger is, where the Cube's board was: its near edge is 68 mm behind the driver's axis. The wider mouth costs
  four of the band's holes, the two nearest it on each side: 431 holes and 1,354 mm² open, against 435 and 1,367 mm²
  before, 0.9% less. No other hole is covered.
- **Bay:** 48.5 mm wide and 20.6 mm deep in the middle (17.7 mm in the wings), from the dome's underside up to a 45°
  roof at 65 mm. The box's back wall moved 10.4 mm forward to make room for it, and is 4.36 mm thick there.
- **Amplifier:** upside down in the middle pocket, its board's header side 32 mm above the desk on two ledges. An M2
  screw stands 0.5 mm outside each long edge, its shank in the board's notch and its head on the board's edge; a
  D5.1 groove under each ledge takes the screw and a D4 screwdriver with 0.55 mm all round. The
  speaker terminal hangs down to 2 mm above the baffle, its screws facing down over a 15 × 14 mm window in the
  baffle; the header and its soldered wires have the shaft above the board.
- **Buck:** on foam tape on the side wall of the wider wing, 8.8 mm from the amplifier.
- **Wires:** the 9 V pair comes up through a D5 hole in the baffle under that wing. The head's eight wires and the
  driver's pair pass the box's back wall through their two holes.

## Hinge

The Cube's hinge, unchanged: see the [Cube's Hinge section](../cube/README.md#hinge) for the axis, the stops, the
friction clamp and its setting.

The dome's front is a cylinder of R71 where the Cube's is a sphere of R38, so it curves away less beside the seat. The
seat for the yoke therefore has two extra reliefs, moved with the head:

- one round the yoke's cheeks: ±18.6 mm wide, 6.2 mm above and below the axis;
- one 28 mm wide over the boss's swing to 30°.

The seat stays 4.6 mm from the air in the box.

**Eight wires through the Cube's openings.** The openings are the Cube's and cannot grow: the cover's D5 hole, the
boss's 6 × 22 mm window, the yoke's 6 × 8 mm slot and the dome's D5 hole, with 5 mm between the module and the cover.
The model's stand-in is a round bundle of D4.4: two wires of D1.6 (0.25 mm²) and six of D1.2 (AWG 28 with silicone
insulation) pack into that. It passes all of them at every angle:

| | D4.4 (six AWG 28) | D3.5 (six AWG 30) | The Cube's four wires, D3 |
|---|---|---|---|
| cover's hole and dome's hole, all round | 0.3 mm | 0.75 mm | 1.0 mm |
| boss, at the sleeve round the bolt | 0.3 mm | 0.75 mm | 1.0 mm |
| yoke's slot, each side | 0.8 mm | 1.25 mm | 1.5 mm |
| yoke's stop faces at 0 / 7.5 / 15 / 22.5 / 30° | 0.8 / 1.2 / 1.9 / 2.5 / 3.2 mm | 1.25 / 1.65 / 2.3 / 2.95 / 3.6 mm | 1.5 / 1.75 / 2.3 / 2.9 / 3.55 mm |
| behind the module (5 mm) | 0.3 mm each side | 0.75 mm | 1.0 mm |

The D4.4 and D3 columns are measured in SolidCraft; the D3.5 column is the D4.4 one with the smaller radius. AWG 28
passes, but with 0.3 mm in the two round holes it leaves no room for the putty in the dome's hole to flow round the
wires. So the parts list has AWG 30 for the six signal wires (D0.8, six of them with the two power wires pack into
about D3.5).

## Stability

The method is the Cube's (`tools/stability.py`, which imports the Cube's and swaps in this base).

- **Head and hinge hardware:** the Cube's.
- **Bottom and baffle:** SolidCraft's volumes at 85% density (PLA 1.24 g/cm³).
- **Dome:** 249 g as printed (see Print settings), taken at its solid's centre of mass. That point is higher than the
  printed part's, so the estimate errs on the safe side.
- **Bought parts:** the ND65-4 is 181 g
  ([Audiophonics](https://www.audiophonics.fr/en/midrange-midbass-full-range/dayton-audio-nd65-4-speaker-driver-full-range-aluminium-15w-4-ohm-83db-85hz-20khz-o63cm-p-12827.html)),
  each DMA58-PR 68 g (Dayton's page gives 0.15 lb and does not say whether that is the part or the parcel), the
  amplifier kit with its wires about 20 g, low at the back, the module 150 g, and the screws, nuts and gaskets about
  25 g.
- **Desk contact:** the base stands on its 140.4 mm foot ring, and the rubber feet have μ 0.6.
- **Design tap:** 2 N, which with a 1.5× margin means every case must hold 3 N.

| Screen at | Mass | Centre of mass behind the front edge | Tips forward (pressing down on the picture's lower edge) | Tips backward (pushing square to the glass at the upper edge) | Slides |
|---|---|---|---|---|---|
| 0° | 922 g | 45.9 mm | 12.2 N | 8.3 N | 5.4 N |
| 15° | 922 g | 46.2 mm | 9.8 N | 13.6 N | 6.7 N |
| 30° | 922 g | 46.8 mm | 8.7 N | 41.0 N | 9.6 N |

- **No ballast:** every case holds at least 8.3 N, 2.8 times the 3 N target, and it slides only above 5.4 N, against
  the 2 N target.
- **Lighter parts:** with the dome printed lighter (150 g, not 249 g) it still tips only at 7.3 N or more, and with
  radiators of 30 g each at 7.6 N or more.
- **Square tap:** a tap square to the glass never tips it forward.
- **Hinge torque:** the budget is the Cube's: 103 to 111 N·mm, a clamp of 49 to 53 N (74 to 80 N with the 1.5×
  margin).

## Design numbers

| | |
|---|---|
| Dome | D142 (R71), a cylinder to 63 mm with a half sphere on top, 134 mm tall; axis at y = 103.26 (its front, y = 32.26, meets the boss's axis 11.5 mm behind the head, as on the Cube); 2.4 mm walls |
| Box | inside the dome from 18.9 mm, below a 45° gable roof (ridge at 119.5 mm, along x) and in front of a back wall at y = axis + 41.6; solid seat blocks at x beyond ±52; 604.4 cm³ of air with solid stand-ins, 0.70 l net |
| Radiators | axis 54 mm up, 5 mm behind the dome's axis; flanges' front faces at x = ±51, seat faces at ±52 (3 mm plates, D51 holes); four M3 pilots on a 45.5 mm square; chambers D55 with a 45° top; grilles of 173 D2 holes |
| Driver | 26 mm in front of the dome's axis, face down on the 2.4 mm baffle (16 to 18.4 mm) and the 1 mm foam disc, four M4 on a D66 circle at 45° |
| Joint | baffle D142 between the bottom (to 16 mm) and the dome (from 18.9 mm), 1 mm foam pressed to 0.5 mm; four M3 at (±46, axis − 42) and (±30, axis + 58), from below through D8 spacers on D10.4 feet with D7.2 counterbores |
| Sound chamber | 13.6 mm, deflector cone D32 × 9 under the driver, 431 holes D2 in four rows (the lower three rows leave out 17 round the socket) |
| Power socket | the trigger board on the Cube's two standoffs, its socket 4.6 mm inside the foot band at the back, in a 14.4 × 8 mm mouth; the Cube's board fits the same standoffs, 5.6 mm inside |
| Bay | behind the box's back wall, from y = axis + 45.96: the amplifier's pocket x −15.3 to 9.3, 20.6 mm deep, and two wings out to x −24 and 24.5, 17.7 mm deep; 45° roof with its ridge at 65 mm; two ledges at 32 mm with D1.7 pilots for M2, over D5.1 grooves for the screws and the screwdriver |
| Wire holes | through the back wall: D5.5 at x 13.5, 27 mm up (the head's wires) and D3.5 at x −19.7, 25 mm up (the driver's pair); in the baffle under the bay: D5 at x 13.5 (the 9 V pair) and a 15 × 14 mm window under the amplifier's terminal |
| Hinge | the Cube's: axis at y 27.43, z 66.22; the head's parameter `hinge` from -15° (upright) to +15° (30° back) |

## Checks

All in SolidCraft on `cube-music.solidcraft.json` (`tools/gen_music.py` writes the check batches), with stand-ins for:

- the module, the camera and the plug in the module's port;
- the driver: frame, basket D52 × 20, and magnet D38 to 43 mm behind the frame;
- the radiators at both ends of their stroke: the flange (3.5 mm, with the 2 mm gasket on its rear), the body
  D50 × 21, the rod D3.9 to 42 mm behind the flange, and the cone and surround as a D48 envelope to 9.5 mm in front;
- the trigger with its socket and terminal block, a plug in it, the amplifier module (board, terminal, header to
  3.7 mm, chip) and the buck;
- the head's eight wires as a D4.4 bundle: from P3 behind the module through the hinge, and on through the box and
  its back wall up to the amplifier's header;
- for the build without the kit, the Cube's socket board, a plug in it and the Cube's D3 bundle of four wires.

The checks:

- **Collisions** at 0, 7.5, 15, 22.5 and 30°, with the optional radio, its foam pad and the P2 leads
  included in both configurations. The amplifier build has 31 bodies and the standard build has 28.
  The radio and leads clear the other parts. The overlaps that remain are as on the Cube: the camera lens ring in
  its pocket (0.81 mm³), and the two halves of a wire stand-in under the axis at 0° and 7.5°. The wires in the box
  are drawn as a continuation of the dome's half and overlap its end. The yoke touches the dome only in its seat.
- **Closest gaps** at 0 / 7.5 / 15 / 22.5 / 30°:
  - boss to dome: 3.50 / 3.50 / 3.50 / 3.50 / 3.20 mm;
  - head shell to dome: 11.3 / 16.9 / 17.7 / 11.5 / 5.1 mm;
  - cover to dome: 11.3 / 12.1 / 9.6 / 6.8 / 2.8 mm;
  - camera view cones (66° and 80°) to the dome: 44.2 / 40.2 / 35.7 / 30.7 / 25.4 mm.
- **Clearances at every angle:**
  - bolt head, washer and nut to the dome: 3.6 / 3.0 / 3.5 mm;
  - the yoke's seat to the air in the box: 4.6 mm;
  - the radiators at full inward stroke: rods' tips 11.0 mm apart, rod to the driver's magnet 10.6 mm, body to the
    driver's basket 2.5 mm;
  - the radiators at full outward stroke: envelope to the grille wall 1.5 mm, and to the plate's hole 1.5 mm;
  - the driver's frame to the dome's floor notch: 1.4 mm;
  - the trigger's terminal block to the baffle: 1.4 mm; the largest plug USB-C allows (12.35 × 6.5 mm, square
    corners) in the trigger to the mouth: 0.11 mm, and in the Cube's board 0.21 mm;
  - the amplifier to the baffle 2.0 mm, to the buck 8.8 mm, to the trigger 7.2 mm; the buck to the bay's wall 0.85 mm
    and to the baffle 3.1 mm;
  - the eight wires in the box: 2.25 mm from the driver, 2.7 mm from a radiator, 0.55 mm all round in the back
    wall's hole, 2.3 mm from the amplifier and 1.95 mm from the buck. Through the hinge: see Hinge.
- **Wall thickness** (SolidCraft's thickness analysis, 1.6 mm minimum):
  - the baffle is 2.4 mm everywhere (2,258 points measured);
  - the dome's walls are 2.4 mm, its seat plates 3 mm and its grille webs 1.6 mm. Round the bay, measured between
    the voids: 1.61 mm to the air in the box at the groove for the amplifier's front screw (4.36 mm elsewhere), and
    1.62 mm to the outside at the groove for the back screw (2.4 mm or more elsewhere). The pilots in the two ledges
    have 1.65 mm of plastic round them;
  - the analysis flags 3,581 of the dome's 70,554 sample points as under 1.6 mm and leaves 9,693 unmeasured. The dome
    before this change gave 3,533 of 69,647. They are points at hole edges and sharp edges: the thinnest, 0.002 mm, is
    on the rim of a grille hole in both. On the dome's back alone, cut out with the bay and without the grilles, it
    flags 59 of 1,527 points, the thinnest 0.4 mm on the rim of a screw groove. These counts are from before the
    screw grooves went from D4 to D5.1 and the bottom part got its spacer feet ([Tool access](#tool-access)): the
    analysis takes tens of minutes per part and was not run again; the walls round the bay above are measured again;
  - the bottom part's thinnest measured wall is 1.61 mm, but the analysis measures only 600 of its points and leaves
    74,241 out. By its dimensions two places are thinner, both as before and as on the Cube: the webs between the
    band's holes are 1.60 mm at the outside of the wall and 1.55 mm at its inside, because the holes are radial, and
    the three holes of the top row over the socket's mouth leave 1.0 mm of plastic under them.
- **Overhangs** (SolidCraft's overhang report, 45°): new in the dome are only the two ledges' undersides (21 mm² each)
  and the tops of the two wire holes; in the bottom part the mouth's top, which bridges 9.4 mm. As before, the dome's
  inner sphere is up to 55° from vertical on about 100 mm² at the two ends of the roof's ridge. The wider screw
  grooves add 6 mm² under the ledges (the dome 2,164 mm² in all, was 2,158), and the D7.2 counterbores 26 mm² at
  their bridged tops (the bottom part 3,129 mm², was 3,103).
- **Box volume**: 604.4 cm³ of air with solid stand-ins (see Speaker).
- **Desk**: the head's lower edge is the Cube's, 24 mm above the desk at 15°.
- **Timeline**: `cube-music.solidcraft.json` rebuilds to 35 bodies. Its first 124 steps are the Cube's timeline
  feature for feature (with other feature ids from step 83 on, where the Cube's timeline got the yoke's recesses
  later).

## Tool access

`tools/tool_access.py` checks that every screw, nut and plug can be reached at its step of the assembly above, with
only the parts fitted by then in place (the hinge's bolt at the hinge's three positions), as on the Cube: a
screwdriver (a shaft 60 mm long from the head, D4 for M2 and D6 for M3 and M4, never thinner than the head, then a D25
handle 80 mm long, swept over the screw's whole way in) must keep 0.5 mm from the walls of any hole or groove its
shaft goes down and must not touch anything with its handle; the screw itself is swept over its length plus 10 mm
before it meets its thread; where only an L hex key fits, the key (legs 20 and 60 mm) sits in the screw and its other
leg is turned round the screw's axis in 15° steps, and it needs 60° of free swing in one piece; flat pliers are a
10.5 × 6 mm nose 35 mm long on a 25 × 15 mm grip; a finger is a D16 probe with a round end, 60 mm long, and a
socket's flip lock is reached with a D5 probe. Smallest clearance of each, from the latest run (126 checks, none
failed):

| Screw, nut or plug | Step | Tool | Smallest clearance |
|---|---|---|---|
| H2 leads on P2 | 9 | D2 probe | 0.41 mm to P3 loom |
| 2 × M2 × 5, trigger to its standoffs (and the Cube's socket board without the kit) | 2 | D4 screwdriver from above | 1.02 mm (shaft to the board); handle and screw clear |
| 8 × M3 × 12 socket head, radiators to their seats from inside | 4 | 2.5 mm L hex key, long leg in the screw, short leg turning | 2.60 mm (key to the dome); the key swings 210° to all round; screw clear |
| 4 × M4 × 10, driver to the baffle | 5 | D8 screwdriver from below the baffle | 3.10 mm (shaft); handle clear; screw 0.20 mm in its hole |
| 4 × M4 nuts on the driver's frame | 5 | flat pliers from the frame's corner, tilted up 20° | 0.10 mm to the driver |
| speaker pair into the amplifier's terminal, and its two screws | 6 | finger and D4 screwdriver, module in hand | nothing within 40 mm |
| 2 × M2 × 6, amplifier to its ledges | 6 | D4 screwdriver up the grooves | 0.55 mm (shaft in the D5.1 groove); handle clear; screw 18.8 mm |
| 9 V pair into the trigger's terminal block, and its two screws | 7 | finger from the front, D4 screwdriver from above, dome held aside | 0.60 mm (finger to the bottom part); 10.25 mm (shaft) |
| 4 × M3 × 25 socket head, bottom to the dome | 7 | screwdriver from below | 0.60 mm (shaft in the D7.2 counterbore); handle clear; screw 0.20 mm |
| USB-C plug into the trigger (or the socket board) | 7 | the plug, from outside | 0.11 mm (0.21 mm) to the mouth, at the plug stand-in's square corners |
| 2 × M3 × 12 countersunk, yoke to the dome | 8 | screwdriver from the front, into the trough | 0.60 mm (shaft in the D7.2 recess); its tip 0.42 mm from the countersink's rim; handle clear; screw 0.20 mm |
| M4 nylock into the yoke's pocket | 8 | finger from the left | 1.20 mm to the dome |
| 4 × M3 × 8 countersunk, cover to the boss | 9 | screwdriver on the cover's front (on the bench) | heads flush with the face: the shaft meets the face round the head without cutting in; handle clear; screw 0.20 mm |
| ribbon into the module's camera port, and its latch | 9 | finger and D5 probe from behind, module on the bench | nothing within 40 mm |
| camera flex and ribbon into the adapter's sockets, and their latches | 9 | finger and D5 probe from behind, adapter held 30 mm behind the module | 34.5 mm to the module |
| the eight pins into P3 | 9 | finger from behind | 8.25 mm to the shell |
| 2 × M3 × 10, head to the cover at the top | 9 | screwdriver from behind, head on the bench | 2.40 mm (shaft); handle clear; screw 0.20 mm |
| the closed head onto the yoke | 10 | the head itself, 2 to 40 mm in front of its place | 0.90 mm to the yoke |
| M4 × 40 hinge bolt, with the head on | 10 | 2.5 mm hex screwdriver from the right (shaft D7.6), at 0°, 15° and 30° | 2.20 mm (shaft to the disc springs); handle 31.6 mm from the dome; bolt 0.10 mm |

The radiators' screws take an L hex key because no straight driver fits: the other radiator's gasket is about 90 mm
away, less than the 60 mm shaft and the handle.

What the check changed:

- **Head:** the Cube closes the head on the hinge, with the two M3 × 10 screws at its top put in from behind. Behind
  the head the Music's dome stands in the way at every hinge angle: the screwdriver's shaft (up to 766 mm³), its
  handle and even the screw cut into it. The head is now closed on the bench and then hung on the hinge (steps 9 and
  10); the closed head comes onto the yoke from the front with 0.9 mm to spare, and the hinge's bolt is reached from
  the right with the head on, as the Cube's friction setting already was.
- **Amplifier screws:** the D4 grooves under the ledges left a D4 screwdriver no room (0.0 mm). They are D5.1, and
  the pocket moved 0.34 mm toward the box so that both walls round the grooves stay 1.6 mm (1.61 mm to the box's
  air, 1.62 mm to the outside; at D5.2 the outer one would be 1.23 mm). The box's back wall is 4.36 mm thick there
  instead of 4.7.
- **Bottom screws:** the D6.6 counterbores (0.3 mm round a D6 shaft) are D7.2, and each spacer has a D10.4 foot 2 mm
  tall round the counterbore's top, so 1.4 mm of wall is left.
- **Speaker pair:** it was clamped into the amplifier's terminal with the module in the bay, where the terminal
  faces the 8.7 mm wide narrow wing and no finger reaches it. The driver goes on the baffle before the bay (step 5),
  and its pair is clamped while the module is still in hand (step 6).
- **Driver nuts:** level flat pliers met the baffle with their grip; held from the frame's corner and tilted up 20°
  they pass.

The amplifier's terminal screws are taken 5 mm apart in the middle of the terminal (Pimoroni gives no drawing), the
trigger terminal block's wire openings 5 mm above the board.

Checks: `python3 case/cube-music/tools/gen_music.py <dir>/` and
`solidcraft-cli run <dir>/all.json --save <dir>/cube-music.sc` (or `solidcraft-cli run case/cube-music/cube-music.solidcraft.json --save <dir>/cube-music.sc`),
then `solidcraft-cli run <dir>/verify.json --in <dir>/cube-music.sc --results` (the interference at five hinge
positions, the base's clearances, the walls round the bay and the volumes); tool access:
`python3 case/cube-music/tools/tool_access.py write tools.json`,
`solidcraft-cli run tools.json --in <dir>/cube-music.sc --results --json-out tools_out.json` and
`python3 case/cube-music/tools/tool_access.py report tools_out.json`.

## To confirm on the real parts

- **The DMA58-PR's flange.** Dayton's drawing gives it 3.0 mm and Dayton's 3D model 3.5 mm; the model here uses
  3.5 mm. The drawing gives the holes D3.3, the 3D model D3.5. With a 3.0 mm flange the bodies sit 0.5 mm further
  from the driver; the M3 × 12 screws reach 6 to 7 mm into the plastic either way.
- **The flange's front.** The seat assumes the surround's edge clears a D51 hole and the flange is flat outside it.
  Dayton's model has D6.5 counterbores round the holes on that face; the gasket bridges them.
- **The side tab.** One tab on the body reaches 25.5 mm from the axis, 7.5 to 12 mm behind the flange. It is inside
  the box here and touches nothing, but check that it passes the dome's open bottom at the angle you slide the
  radiator in.
- **The rod.** 35 mm behind the flange's rear at rest, by the drawing, and that the wing nut comes off. The drawing
  also shows a D16 × 6 mm block under the wing nut that Dayton's 3D model does not have; on Dayton's product photos
  it looks like a stack of washers, which come off with the nut. If a block of that size stays fixed to the cone,
  allow for the extra radius over the D3.9 rod. The estimated magnet clearance at full inward travel is
  10.6 − (8 − 1.95) ≈ 4.6 mm. Check the moving assembly and wires for contact before applying power.
  The Cube Music CAD model includes the rod only.
- **Fit when sliding the radiators onto their seats.** The path through the open bottom has room in CAD for the
  stand-ins.
- **The amplifier module.** Its pin order (see Wiring), its 15.3 mm height and where its terminal and header sit:
  read from Pimoroni's photos, not measured. The pocket gives the terminal 2 mm to the baffle and the header 20 mm of
  shaft.
- **The amplifier's seat.** The two ledges are 2.3 mm flat overhangs with an M2 pilot 1.65 mm from their inner edge,
  and the screws stand 0.5 mm outside the board's edges, where the notches are assumed 1.5 mm deep. If the ledges
  print badly, a strip of the 1 mm double-sided foam tape between each ledge and the board's edge holds it instead
  and peels off again; the board then hangs 1 mm lower, its terminal 1 mm above the baffle.
- **The trigger.** That its terminal block fits on top with the wire openings toward the board's end, and that its
  top is no more than 10 mm above the board (8.6 mm assumed).
- **The buck's output on a 5 V input**, during startup.
- **Eight wires through the hinge**, with putty round them in the dome's hole, and that they move freely from stop to
  stop with 2 cm of slack in the head.
- **The I2S signals over about 40 cm of plain wire**: a 1.5 MHz bit clock with one ground wire for all three. If
  the sound crackles, 33 Ω in series with each signal at the module's end is the usual cure.
- **The header P3**: that its contacts end at or below the module's back, and that eight pins with their wires stay
  within 4 mm of it.
- **The tuning.** Measure fb (the dip between the two impedance peaks, where the driver's cone moves least) and set
  it with `SPK FB`; the profile's 69.3 Hz is computed.
- **The seal:** the foam disc at the narrow corners of the floor's notch (2.7 mm), the putty in the three wire holes
  and on the driver's nuts. Do the slow-return test in the assembly. A leak shifts the tuning and adds noise at the
  radiators.
- **The masses**: the dome's printed mass, which the stability numbers estimate at 249 g, and the radiators' 68 g.
- **The response.** Measure it on the desk at 1 m with the nd65 profile on, and compare it with the plot.
