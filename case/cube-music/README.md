# Cube Music case

The Cube with a bigger speaker: the same head, camera and friction hinge, on a larger round dome built for music. A
**Dayton Audio ND65-4** (2½" aluminium cone, 4 Ω) fires down into a sound chamber, as the Cube's driver does, with the
sound leaving through the perforated band round the foot. Two **Dayton Audio ND65-PR** passive radiators sit inside the
dome's left and right walls, facing away from each other behind round grilles that follow the dome's curve, so nothing
sticks out. They give it about an octave more bass than a sealed box of the same size: the response is 3 dB down at
about 80 Hz against the Cube's 5 cm driver.

The base is the Cube's dome, scaled up: a D142 cylinder rising into a half sphere, 134 mm tall, on a perforated foot
band. The head tilts from upright (0°) to 30° back (15° in the middle), as on the Cube. Power comes in through a USB-C
socket in the back of the foot band, as on the Cube.

The whole thing is 142 mm wide and 134 mm tall (the dome; the head's top is at 127.3 mm). At 15° it is 187.0 mm deep
(176.7 mm upright, 194.7 mm at 30°), and it weighs about 855 g.

The firmware is the Cube's: build it with `BOARD=cube`. **Speaker profile: nd65.** Set it once over USB serial with
`SPK PROFILE nd65`, `SPK VB 0.70` and `SPK FB 70` (see [`docs/sound.md`](../../docs/sound.md)). The profile puts a
56 Hz high-pass (0.8 × fb, 4th order) and a bass excursion limiter ahead of the amplifier; without them, deep bass at
full volume drives the cone past its 3.5 mm limit (see Speaker below).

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
  not rock on the desk. Each ND65-PR is 48 mm deep with its rod, and the two rods meet in the middle. With the rods'
  tips 2 mm apart at full inward stroke (5 mm each), the frames' backs sit at x = ±49.
- **Outward stroke.** The cones also move 5 mm outward, through a 3 mm seat plate, and a grille needs a few
  millimetres in front of them. That puts the wall's inside at 68.6 mm from the axis, so the dome is D142.
- **A smaller base fails.** A D125 dome has 60 mm inside the wall. The radiators would have to sit on separate axes,
  so their forces would rock the device, or stick out of the wall.

The dome is still as low as the head allows. The driver sits 26 mm forward of the dome's axis and the radiators 5 mm
back, so the radiators' rods and weights pass 2 mm behind the driver's magnet. That lets the radiators sit low (axis
54 mm above the desk) and the half sphere start at 63 mm. A centred layout would need the radiators above the magnet:
a dome about 20 mm taller, with a neck under the head.

## Shared with the Cube

Everything above the base is the Cube's, unchanged, and is printed from the Cube's files:

| Part | Shared | Where |
|---|---|---|
| shell, cover (the head) | yes | [`../cube/stl/shell.stl`](../cube/stl/shell.stl), [`../cube/stl/cover.stl`](../cube/stl/cover.stl), and [`fit_test.stl`](../cube/stl/fit_test.stl) |
| boss and yoke (the hinge) | yes | [`../cube/stl/boss.stl`](../cube/stl/boss.stl), [`../cube/stl/yoke.stl`](../cube/stl/yoke.stl) |
| hinge hardware, camera, camera adapter, module, power socket board | yes | as in the [Cube's parts list](../cube/README.md#parts-besides-the-print) |
| dome (the sealed box), baffle, bottom | no: this folder | `stl/base_dome.stl`, `stl/base_baffle.stl`, `stl/base_bottom.stl` |
| driver | no | ND65-4 instead of the FRS 5 X, plus two ND65-PR |

The timeline is a fork of the Cube's:

- `tools/gen_music.py` runs the Cube's own generator ([`../cube/tools/gen_cube.py`](../cube/tools/gen_cube.py)) for
  the head, the checks' stand-ins, the placement and the hinge, and adds only its own base.
- In the exported `cube-music.solidcraft.json`, the first 122 steps (the head, the boss, the yoke, the hardware and
  their placement) match `../cube/cube.solidcraft.json` step for step.
- The Hinge step also matches, apart from its internal id and parameter names.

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

- `gen_music.py` writes the batch files the timeline was built from;
- `pr_box.py` is the speaker model;
- `stability.py` holds the tipping numbers.

The renders come from the Cube's Blender script, run as
`Blender -b -P case/cube/tools/render.py -- <meshes> case/cube-music/renders 80`. The meshes are exported from the
timeline as the Cube's README describes, plus `extra_<t>.stl` with the two radiators. The response plot comes from
`uv run --with numpy --with matplotlib python case/cube-music/tools/pr_box.py case/cube-music/renders/response.png`.

## Print settings

As the Cube: black PLA or PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 15% gyroid. Give the dome and the baffle 4
walls so they stay stiff and quiet, and the boss and the yoke 4 walls and 40% infill.

The dome is a hollow box inside a closed solid. Three regions are closed off and print as plain infill:

- everything above the box's roof;
- the two blocks that carry the radiators' seats;
- the back behind the box's back wall.

So the dome is 512.5 cm³ in CAD but about 190 cm³ of plastic: its 110,700 mm² of surface at about 1.2 mm of walls and
skins, plus 15% of the rest. The baffle is 32.7 cm³ and the bottom 57.3 cm³. With the Cube's head and hinge parts
(49.2 cm³ solid), the device takes about 310 cm³, or about 400 g of filament.

No supports anywhere:

- **Box roof:** two 45° slopes meeting in a ridge 119.5 mm above the desk, along the radiators' axis.
- **Radiator chambers:** the chambers between the seats and the grilles are round with a 45° point on top. The seat
  plates' D59 holes bridge only the plates' 3 mm.
- **Box foot:** the box's foot widens at 45°. Where the floor is notched for the driver's frame, the overhang is
  under 2 mm.
- **Pads:** the two front screw pads taper 45° at their tips.
- **Yoke seat:** the seat has two shallow reliefs, for the cheeks and for the boss's swing, which bridge at most 28 mm.
- **Grilles and band:** the grilles' 2 × 173 holes and the foot band's 435 holes are D2. The power socket's mouth
  bridges 9 mm, as on the Cube.

## Parts besides the print

Everything in the [Cube's list](../cube/README.md#parts-besides-the-print) except:

- the Visaton driver;
- the two M3 × 10 driver screws;
- the four M3 × 20 bottom screws;
- the glue;
- the silicone sheet cut to the Cube's plinth (the Music has no plinth).

Instead, add:

| Part | Note |
|---|---|
| Dayton Audio ND65-4 | 2½" aluminium-cone full-range driver, 4 Ω, Xmax 3.5 mm, 64 mm square frame, four D4.2 holes on a D66 circle, 52 mm cut-out, 48 mm deep, about 181 g ([Dayton](https://www.daytonaudio.com/product/63/nd65-4-2-1-2-aluminum-cone-full-range-driver-4-ohm), [Parts Express](https://www.parts-express.com/Dayton-Audio-ND65-4-2-1-2-Aluminum-Cone-Full-Range-Driver-290-204)). |
| 2 × Dayton Audio ND65-PR | 2½" passive radiator, Fs 73 Hz, Mms 3.2 g, Xmax 5 mm. The same frame as the ND65-4, 48 mm deep with its rod. Each comes with a 4.3 g disc weight and a wing nut for the rod on its back ([Dayton](https://www.daytonaudio.com/product/1552/nd65-pr-2-1-2-aluminum-cone-passive-radiator), [Parts Express](https://www.parts-express.com/Dayton-Audio-ND65-PR-2-1-2-Aluminum-Cone-Passive-Radiator-290-205)). Use the weights: the tuning below assumes them. |
| 4 × M4 × 10 screws with nuts | Hold the driver to the baffle, from below. |
| 8 × M4 × 10 button-head screws (ISO 7380) | Hold the radiators to their seats from inside the dome; they cut their own thread in the 8 mm deep D3.4 pilots. A 2.5 mm hex key reaches them. |
| 4 × M3 × 25 socket-head screws (ISO 4762) | Clamp the bottom, the baffle and the dome together, from below. They cut their own thread in the dome's 10 mm deep D2.5 pilots. |
| 1 mm craft foam (EVA) | Three gaskets. One D142 disc on the baffle seals the dome and is the driver's gasket too; cut a D52 hole at the driver's centre and holes at the baffle's nine small holes. One 64 mm square with a D59 hole and four D4.2 corner holes goes on each radiator seat. |
| Non-hardening putty (plumber's putty or Blu Tack) | Seals the two wire holes and the four driver nuts. |
| 8 small rubber feet (about 8 mm, self-adhesive) | Evenly round the foot ring. Rubber, not felt: felt lets it slide when you touch the screen. |

The module's own amplifier drives it, as on the Cube: an NS4150B, rated 2.8 W into 4 Ω at 5 V (10% distortion)
([LCSC, with the datasheet](https://www.lcsc.com/product-detail/C189961.html)), so the 4 Ω driver suits it.

## Assembly

The box is sealed with gaskets, screws and putty, not glue, so it can be opened again. As the
[Cube's assembly](../cube/README.md#assembly), with these changes:

1. **Fit test, power socket** (Cube steps 1 and 2): unchanged.
2. **Radiators:**
   1. Screw a disc weight onto each radiator's rod with its wing nut, finger tight.
   2. Turn the dome upside down. Lay a foam square on the inside of one side seat, round its D59 hole.
   3. Lower a radiator in through the open bottom, cone first towards that seat. Lift it to the seat's height and
      slide it out against the gasket, so its surround sits in the hole.
   4. Screw it down with four M4 × 10 button-head screws from inside, evenly, until the foam is about half compressed.
   5. Do the other side the same way. The first radiator's rod leaves room for a hex key along the second one's
      screw lines.
3. **Speaker** (Cube step 3):
   1. Lay the D142 foam disc on the baffle's top, holes over holes.
   2. Set the ND65-4 on it face down over the big hole, and screw it down with the four M4 × 10 screws from below,
      nuts on top.
   3. Press a pea of putty over each nut, so the screw holes stay airtight.
   4. Solder 40 cm of red and black wire to its tabs (red to +) and twist the pair.
4. **Close the box** (Cube steps 4 and 5):
   1. From below, pass the two power wires up through the small hole at the back of the baffle.
   2. Lead all four wires out of the dome through the hole 7 mm below the centre of the yoke's seat. Fill both wire
      holes with putty.
   3. Set the dome on the baffle, its floor's notch over the driver's frame, and the baffle on the bottom part, the
      holes lined up.
   4. Screw the stack together with the four M3 × 25 screws from below, crosswise and evenly, until the gap between
      the dome and the baffle is about 0.5 mm all round.
   5. Check for leaks: push a toothpick gently through a grille's centre hole onto the radiator's cone. It should come
      back slowly, not spring straight back.
   6. Stick the eight rubber feet evenly round the foot ring.
5. **Yoke, boss, hinge, head** (Cube steps 6 to 11): unchanged. Set the hinge's friction as in the
   [Cube's Hinge section](../cube/README.md#hinge): tighten until the disc springs are flat, then back off ¼ turn.

![Cutaway through the middle: the driver firing down into the sound chamber, the left radiator on its seat, the gable roof, the wires through the hinge](renders/cutaway.png)

![The hinge at 0°](renders/hinge_0.png)

![At 15°](renders/hinge_15.png)

![At 30°](renders/hinge_30.png)

## Speaker

A lumped Thiele-Small model of the driver, the two radiators (moving together) and the box's air spring with
leakage (QL 15), solved at each frequency (`tools/pr_box.py`).

- **Driver and radiator data** are Dayton's:
  - ND65-4: Re 3.5 Ω, Le 0.44 mH, Fs 89.5 Hz, Qms 5.56, Qes 0.68, Mms 2.5 g, Cms 1.26 mm/N, BL 2.68 T·m,
    Sd 15.6 cm², Xmax 3.5 mm.
  - ND65-PR: Fs 73 Hz, Qms 2.69, Mms 3.2 g, Cms 1.45 mm/N, Sd 15.6 cm², Xmax 5 mm.
- **Drive:** 2.8 W into 4 Ω (3.35 V rms).
- **Level:** at 1 m, with the device on a desk (half space).
- **Weights:** each is taken as 4.3 g for the disc plus about 1 g for the wing nut, whose mass is not published.
- **High-pass:** the firmware's nd65 profile, at 56 Hz, 4th-order Butterworth.

![Modelled response and excursion, 0.70 l net](renders/response.png)

**Net volume.** SolidCraft measures 649.6 cm³ of air in the box, counting the driver and the radiators' baskets as
solid. Their real baskets are open, which adds about 60 to 100 cm³. The model uses 0.70 l, as before the redesign.
Over the range 0.65 to 0.75 l, F3 changes by less than 2 Hz.

| Net volume | Radiators bare: F3 / tuning / bass peak | With the weights: F3 / tuning / bass peak | Peak excursion above 50 Hz, driver / each radiator |
|---|---|---|---|
| 0.50 l | 113.9 Hz / 127.1 Hz / +4.5 dB | 85.2 Hz / 78.0 Hz / +1.8 dB | 3.72 / 2.44 mm |
| 0.60 l | 108.5 Hz / 119.9 Hz / +4.0 dB | 81.0 Hz / 73.6 Hz / +1.4 dB | 3.70 / 2.55 mm |
| 0.65 l | 106.3 Hz / 117.0 Hz / +3.7 dB | 79.5 Hz / 71.8 Hz / +1.3 dB | 3.69 / 2.59 mm |
| **0.70 l** | **104.6 Hz / 114.5 Hz / +3.5 dB** | **78.4 Hz / 70.2 Hz / +1.2 dB** | **3.68 / 2.62 mm** |
| 0.80 l | 101.5 Hz / 110.2 Hz / +3.1 dB | 77.0 Hz / 67.6 Hz / +1.1 dB | 3.66 / 2.67 mm |

- **With the weights** (as built): tuned to 70 Hz, F3 78 Hz, a flat bass with a 1.2 dB rise. Without the radiators,
  a sealed box of 0.70 l would be 3 dB down at 107 Hz.
- **Without the weights**: tuned to 114 Hz, F3 105 Hz, with a 3.5 dB hump around 140 Hz.
- **Level**: about 84 dB at 1 m from 200 Hz to 1 kHz at full power.
- **Excursion**: at 2.8 W without a filter, the driver stays within its 3.5 mm Xmax above 54 Hz. Below that it
  reaches 3.78 mm peak at 42 Hz, where the radiators no longer load it. With the firmware's 56 Hz 4th-order
  high-pass, the peaks are 2.37 mm for the driver and 2.22 mm for each radiator, at every frequency. F3 becomes
  80.2 Hz. The firmware's excursion limiter adds margin on top.
- **Forces**: the two radiators face opposite directions on one axis and move together, so their reaction forces
  cancel and the base does not rock on the desk. The driver's force is vertical, into the desk.
- **Air speed**:
  - each grille has 173 holes, 543 mm² open, a third of the radiator's cone area; at the radiators' 2.2 mm peak it
    carries their air at about 2.5 m/s;
  - the foot band's 435 holes (1,367 mm²) carry the driver's air at under 2 m/s.

  Both are well below the speed at which holes start to chuff.
- **Not in the model**: the sound chamber and its holes form a small resonator, estimated near 2 kHz.

## Radiators and sealing

- **Seats:** each radiator is screwed from inside onto a flat seat, a 3 mm plate at x = ±52 with a D59 hole. Its 1 mm
  foam gasket compresses to about half. The plate is the face of a solid block that fills the dome's side from the
  floor to 45 mm above the radiator's axis, so the round wall needs no flat.
- **Chambers and grilles:** in front of each plate a round chamber, D59 with a 45° top, runs out to the wall. The wall
  in front of the cone is the grille: a centre hole and seven rings of D2 holes at 3.6 mm, inside a D54 circle,
  drilled straight through the curved wall. The grille is flush with the dome, and nothing sticks out.
- **Cone travel:** at full outward stroke the cone stays at least 4 mm behind the grille, and the surround 1.5 mm
  inside the plate's hole.
- **Screws:** each radiator's four screws go into blind pilots in the solid block, so they are no leak path.
- **Box joint:** the dome's floor rests on the baffle through a D142 foam disc pressed to 0.5 mm, and the four M3
  screws clamp the stack.
  - The disc's seal is 6.4 mm wide, and 2.7 mm at the corners of the notch the floor needs round the driver's frame.
  - The two front screws pass through pads inside the box. The pads press the same foam round their holes, and their
    pilots are blind.
  - The two back screws are under the solid back.
- **Remaining leak paths** are sealed with putty: the driver's four screw holes (under their nuts), the power wires'
  hole in the baffle and the head wires' hole in the yoke's seat.

## Hinge

The Cube's hinge, unchanged: see the [Cube's Hinge section](../cube/README.md#hinge) for the axis, the stops, the
friction clamp and its setting, and the wires.

The dome's front is a cylinder of R71 where the Cube's is a sphere of R38, so it curves away less beside the seat. The
seat for the yoke therefore has two extra reliefs, moved with the head:

- one round the yoke's cheeks: ±18.6 mm wide, 6.2 mm above and below the axis;
- one 28 mm wide over the boss's swing to 30°.

The seat stays 4.6 mm from the air in the box.

## Stability

The method is the Cube's (`tools/stability.py`, which imports the Cube's and swaps in this base).

- **Head and hinge hardware:** the Cube's.
- **Bottom and baffle:** SolidCraft's volumes at 85% density (PLA 1.24 g/cm³).
- **Dome:** 235 g as printed (see Print settings), taken at its solid's centre of mass. That point is higher than the
  printed part's, so the estimate errs on the safe side.
- **Bought parts:** the ND65-4 is 181 g
  ([Audiophonics](https://www.audiophonics.fr/en/midrange-midbass-full-range/dayton-audio-nd65-4-speaker-driver-full-range-aluminium-15w-4-ohm-83db-85hz-20khz-o63cm-p-12827.html)),
  each ND65-PR 45 g ([Amazon](https://www.amazon.de/-/en/Dayton-ND65-PR-Aluminum-Passive-Radiator/dp/B07BFKDF9T))
  plus its weight, the module 150 g, and the screws, nuts and gaskets about 25 g.
- **Desk contact:** the base stands on its 140.4 mm foot ring, and the rubber feet have μ 0.6.
- **Design tap:** 2 N, which with a 1.5× margin means every case must hold 3 N.

| Screen at | Mass | Centre of mass behind the front edge | Tips forward (pressing down on the picture's lower edge) | Tips backward (pushing square to the glass at the upper edge) | Slides |
|---|---|---|---|---|---|
| 0° | 855 g | 42.2 mm | 10.4 N | 8.0 N | 5.0 N |
| 15° | 855 g | 42.6 mm | 8.4 N | 13.1 N | 6.2 N |
| 30° | 855 g | 43.2 mm | 7.5 N | 39.5 N | 8.9 N |

- **No ballast:** every case holds at least 7.5 N, 2.5 times the 3 N target, and it slides only above 5.0 N, against
  the 2 N target.
- **Lighter dome:** printed lighter (150 g, not 235 g), it still tips only at 6.2 N or more.
- **Square tap:** a tap square to the glass never tips it forward.
- **Hinge torque:** the budget is the Cube's: 103 to 111 N·mm, a clamp of 49 to 53 N (74 to 80 N with the 1.5×
  margin).

## Design numbers

| | |
|---|---|
| Dome | D142 (R71), a cylinder to 63 mm with a half sphere on top, 134 mm tall; axis at y = 103.26 (its front, y = 32.26, meets the boss's axis 11.5 mm behind the head, as on the Cube); 2.4 mm walls |
| Box | inside the dome from 18.9 mm, below a 45° gable roof (ridge at 119.5 mm, along x) and in front of a back wall at y = axis + 52; solid seat blocks at x beyond ±52; 649.6 cm³ of air with solid stand-ins, 0.70 l net |
| Radiators | axis 54 mm up, 5 mm behind the dome's axis; frames' backs at x = ±49, seat faces at ±52 (3 mm plates, D59 holes); four M4 pilots on a D66 circle at 45°; chambers D59 with a 45° top; grilles of 173 D2 holes |
| Driver | 26 mm in front of the dome's axis, face down on the 2.4 mm baffle (16 to 18.4 mm) and the 1 mm foam disc, four M4 on a D66 circle at 45° |
| Joint | baffle D142 between the bottom (to 16 mm) and the dome (from 18.9 mm), 1 mm foam pressed to 0.5 mm; four M3 at (±46, axis − 42) and (±30, axis + 58) |
| Sound chamber | 13.6 mm, deflector cone D32 × 9 under the driver, 435 holes D2 in four rows (none behind the socket) |
| Power socket | the Cube's board and mouth, 5.6 mm inside the foot band at the back |
| Hinge | the Cube's: axis at y 27.43, z 66.22; the head's parameter `hinge` from -15° (upright) to +15° (30° back) |

## Checks

All in SolidCraft on `cube-music.solidcraft.json`, with stand-ins for:

- the module, the camera and the plug in the module's port;
- the driver: frame, basket D52 × 20, and magnet D38 to 43 mm behind the frame;
- the radiators at full inward stroke: frame, surround D56 and cone D44 at full outward stroke, basket D52, and rod
  with its weight taken as D20.

The checks:

- **Collisions** at 0, 7.5, 15, 22.5 and 30°, between all 25 real parts and stand-ins: none. Two overlaps remain, both
  as on the Cube: the camera lens ring in its pocket (0.81 mm³), and the two halves of the wire stand-in under the axis
  at 0° and 7.5°. The yoke touches the dome only in its seat.
- **Closest gaps** at 0 / 7.5 / 15 / 22.5 / 30°:
  - boss to dome: 3.50 / 3.50 / 3.50 / 3.50 / 3.20 mm;
  - head shell to dome: 11.3 / 16.9 / 17.7 / 11.5 / 5.1 mm;
  - cover to dome: 11.3 / 12.1 / 9.6 / 6.8 / 2.8 mm;
  - camera view cones (66° and 80°) to the dome: 44.2 / 40.2 / 35.7 / 30.7 / 25.4 mm.
- **Clearances at every angle:**
  - bolt head, washer and nut to the dome: 3.6 / 3.0 / 3.5 mm;
  - the yoke's seat to the air in the box: 4.6 mm;
  - the radiators' rods to each other at full inward stroke: 2.0 mm, and to the driver's magnet: 2.0 mm;
  - the driver's frame to the dome's floor notch: 1.4 mm.
- **Wall thickness** (SolidCraft's thickness analysis, 1.6 mm minimum):
  - the bottom part's thinnest wall is 1.61 mm and the baffle's 2.2 mm;
  - the dome's walls are 2.4 mm, its seat plates 3 mm, and its grille and band webs 1.6 mm;
  - the analysis also flags single sample points under 1.6 mm at hole edges and sharp edges, as it does on the Cube's
    unchanged yoke (0.001 mm).
- **Desk**: the head's lower edge is the Cube's, 24 mm above the desk at 15°.
- **Timeline**: `cube-music.solidcraft.json` rebuilds to 28 bodies. Its first 122 steps match the Cube's timeline
  step for step.

## To confirm on the real parts

- **The ND65-PR's front flange.**
  - The seat assumes the surround's edge clears a D59 hole and the flange is flat outside it, with 2.5 mm of gasket
    between the hole and the frame's edge.
  - If the flange is thicker than 3 mm, use M4 × 12 screws; the pilots are 8 mm deep.
- **The disc weight's diameter and the wing nut's mass.** The model assumes D20 and about 1 g; the weight clears the
  driver's magnet by 2 mm.
- **Fit when sliding the radiators onto their seats.** The path through the open bottom has room in CAD for the
  stand-ins, not for the real cables and tabs.
- **The seal:** the foam disc at the narrow corners of the floor's notch (2.7 mm), and the putty on the driver's nuts.
  Do the slow-return test in the assembly. A leak shifts the tuning and adds noise at the radiators.
- **The dome's printed mass**, which the stability numbers estimate at 235 g.
- **The response.** Measure it on the desk at 1 m, with the weights fitted and the nd65 profile on, and compare it
  with the plot.
