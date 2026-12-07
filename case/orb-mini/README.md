# Orb Mini case

A 72 mm black ball round the **Waveshare 1.28inch Touch LCD** and a **Seeed XIAO ESP32-S3 Sense**: the Orb scaled
down. It stands 66 mm tall on a D60 × 3 mm puck under its flat D47 foot, with the face tilted back 24°. The round
glass sits flush behind a 1.2 mm lip; above it a 15.5 mm band holds the camera dot, looking straight out along the screen's axis. A 32 mm
**Visaton BF 32** sits face down in its own sealed box and fires **down** into a 5 mm chamber with a deflector cone;
the sound leaves through 20 slots round the back of the base. A straight USB-C cable plugs into the XIAO through a
slot in the back.

It prints as four parts: the **bezel** (the face, the glass seat, the camera pocket and a screw tab), the **ring**
that clamps the display, the **dome** (the rest of the ball, with the floor, the sound chamber and the speaker box)
and the **lid** that closes the box and carries the XIAO and the amplifier. Five screws hold it together, nothing is
glued and nothing is loose: the dome is printed solid low in its front and stands on the puck, and that printed weight
keeps the ball standing when the screen is tapped. Modelled in SolidCraft: `orb-mini.solidcraft.json` is the full timeline
(`tools/gen_mini.py` writes it as a command script), `orb-mini.step` the printed parts for other CAD tools.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back](renders/back.png)

![Base with the sound slots](renders/base.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 4.5 mm of the bezel (the lip, the glass seat and the start of the PCB cavity), to check the glass. Print this first. | 1 |
| `stl/bezel.stl` | face down on the bed (already placed), no supports | 1 |
| `stl/ring.stl` | flat (already placed), no supports | 1 |
| `stl/dome.stl` | on its puck (already placed), tree supports under the top of the ball only | 1 |
| `stl/lid.stl` | plate down (already placed), no supports | 1 |

## Print settings

- PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, **100% infill** (the printed weight is what keeps it standing; see
  Stability). Bambu Studio refuses 100% sparse infill; set 99%. The parts are 67.0 cm³ in all (bezel 14.8, ring 1.2,
  dome 46.9, lid 4.1), 85 g of PETG at 1.27 g/cm³ if solid. Bambu Studio (P2S, 0.20 mm Standard, Bambu PETG HF,
  3 walls, 99% infill) slices all four on one plate to 80.5 g and 2 h 43 min. PLA works too and comes out about 4%
  lighter (see Stability).
- **Bezel:** on its flat face; the camera pocket, the lens hole and the ring's pilot holes print upright. The only
  overhangs are the hook's 1.1 mm lip at the top and a 20 mm bridge over the notch for the display's PCB tab
  (SolidCraft's overhang report: 145 mm² past 45°, 105 of them the round face edge on the bed).
- **Dome:** on its foot as it stands. The top of the ball closes like a bowl turned over: give it tree supports
  ("everywhere"), standing on the box's roof and the floor inside; they come out through the open front. Everything
  else prints without them: the box's roof falls at 45° from the hatch, the USB collar's underside follows the roof,
  the baffle bridges between five fins and the deflector (the largest flat overhang, 985 mm², all bridges under 26 mm),
  the slot tops are 2.4 mm arches. The solid block low in the front stands on the floor, and the channel for the
  bezel's tab through it is a 17 mm bridge (overhang report: 1417 mm² past 45°; 1584 mm² in the previous
  version). The puck is a plain disc on the bed. Keep supports out of the hatch, the mic holes and the screw holes.
- **Ring and lid:** flat; the lid's tray stubs and amplifier posts print upright.
- A smooth PEI or glass bed gives the face a glossy finish.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare **1.28inch Touch LCD** (SKU 24155) | Glass D38.51 × 1.85 mm, PCB 1 mm, 5.0 mm from the glass front to the PCB back; four M2 standoffs (D3.5 × 2.5) on 26.50 × 18.65 mm; GH1.25 13-pin cable with jumper ends. |
| Seeed **XIAO ESP32-S3 Sense** | 21 × 17.8 mm, 15 mm tall with the Sense board. Leave the microSD slot empty. |
| **Camera with a long flex**: Seeed OV5640 for the XIAO Sense (114993115, about 70 mm flex) or an OV3660 with a 75 mm flex | The stock short flex (about 21 mm) cannot reach the front. The pocket takes an 8.5 × 8.5 mm head, up to 5.4 mm deep. |
| Adafruit **MAX98357A** breakout (3006) | 17.8 × 19.4 × 3 mm; stands in two slotted posts with its header edge up. Solder the speaker wires, no terminal block. |
| Visaton **BF 32, 8 Ω** (art. 2242) | 32 × 32 mm basket, 15 mm deep to the lugs, 28 g ([data sheet](https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf)). |
| USB-C cable with a **straight** plug, overmould up to 12 × 6.5 mm | The slot is 13.2 × 7.6 mm. |
| 2 × M2 × 8 screws (pan head) | Lid to the box's columns; they cut their own thread. |
| 2 × M2 × 6 screws (pan head) | Ring to the bezel. |
| 1 × M2.5 × 6 screw (pan or cylinder head) | Bezel tab to the floor, from below. |
| 1 mm craft foam (EVA), 6 mm soft foam | A 32 × 32 mm square of 1 mm foam with a D30 hole under the speaker's flange, a 1 mm frame (38 × 38 mm outside, 2 mm wide) round the hatch under the lid, two 6 × 16 mm strips of 6 mm foam on the speaker's magnet either side of its lugs. |
| A D58 disc of 1 mm self-adhesive **soft silicone** sheet | Under the puck, with a D6 hole over the bezel screw. Soft silicone (μ about 0.95 on dry wood) holds it to 2.5 N of tap; harder rubber (μ 0.6) to 1.2 N, bare PETG to 0.6 N (see Stability). |
| Thin stranded wire, heat-shrink | Hand wiring as in `firmware/openhomehub/MINIS.md`. |

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the seat from behind and sit flat on the lip,
   with the picture fully inside the opening.
2. **Wire it first** (`firmware/openhomehub/MINIS.md`): display cable, amplifier and camera to the XIAO, the speaker
   leads (about 8 cm) to the amplifier. Flash and test it on the bench.
3. **Speaker:** lay the 1 mm foam square round the hole in the box's floor (the baffle), reach in through the front and
   the hatch, and set the BF 32 face down on it between the three stops, lugs at the top. Stick the two 6 mm foam
   strips on its magnet. Lead the speaker wires up through the notch at the top left of the box's front wall.
4. **Lid:** press the amplifier into its two posts (header edge up, parts facing the back) and the XIAO into its tray
   (USB-C toward the back, the board between the two ribbed stubs). Stick the foam frame round the hatch. Slide the
   lid in through the front, level, until the XIAO's USB-C lines up with the slot in the back, and drive the two
   M2 × 8 screws into the columns. The lid presses the foam on the magnet, which holds the speaker down.
5. **Camera:** push the head into its pocket above the glass seat from behind, lens first, flex pointing up. Four
   small ribs hold it. Lay the flex up through the slot behind it.
6. **Display:** drop it into the bezel from behind, glass first, with its PCB tab at the bottom (6 o'clock). Put the
   ring on its four standoffs and screw it down with the two M2 × 6 screws: it presses the glass onto the lip.
7. **Close:** with the bezel's bottom swung about 25° forward, hook the lip at its top behind the ridge inside the
   top of the dome's opening, swing the bottom closed (the tab slides onto the pad above the floor) and drive the
   M2.5 × 6 screw in from below, through the puck. Stick the silicone disc under the puck, its hole over the screw.

The camera head sits with its flex up; check its picture's orientation in the firmware (`camera_s3.cpp` flips the
OV3660 vertically) and turn it if needed. The display's PCB tab at 6 o'clock matches `DISPLAY_ROTATION 0`.

![Cutaway](renders/cutaway.png)

## Design numbers

Coordinates: the ball's centre is the origin. "Device" numbers have y going back from the screen (the face is the
plane y = −23.5) and z up the screen; the standing pose is the device tilted back by 24° about x, with the ball's flat foot
at z = −27 and the puck under it, so the desk is z = −30.

| What | Value |
|---|---|
| Ball | D72, 1.8 mm wall; 63 mm tall, 66 mm on its puck; the face is the plane 23.5 mm in front of the centre (a D54.5 circle with a 0.8 mm round edge) |
| Glass | centre 6 mm below the face's centre; opening D35.5 with a 0.4 mm chamfer (the lip covers 1.5 mm of the glass all round; the D32.4 picture sits inside), seat D39.0 × 2.0 behind a 1.2 mm lip (0.25 mm round the glass), PCB cavity D39.8 with a 20 mm notch for the PCB's tab; plastic round the opening: 3.5 mm at the bottom, 9.5 mm at the sides, a 15.5 mm band at the top |
| Camera | lens axis 26 mm above the glass's centre, its front at the glass's front, looking straight out; lens hole D3.4 widening to D4.9 at the face; pocket 8.8 × 8.8 with four 0.35 mm crush ribs; an 8.4 × 1.2 mm slot above it for the flex |
| Display clamp | ring D27.2 / D37.2 × 2 mm with two ears, 2 × M2 × 6 into D1.6 × 5 pilots in the bezel; it presses the four standoffs 0.2 mm |
| Seam | the plane 15.0 mm in front of the centre (0.2 mm in front of the standoffs' backs): the bezel in front, the dome behind. A spigot ring (D57.6 / D60.8, 1.5 mm) on the bezel locates it in the dome |
| Bezel hold | at the top a 12 mm tongue with a lip that catches behind a 14 mm ridge inside the dome (0.9 mm catch); the lip's front and the ridge's back are arcs round the seam's top edge, so the bezel swings off about that edge but cannot be pulled straight out. At the bottom a tab on a pad above the floor, one M2.5 × 6 from below (D2.1 pilot, D2.9 hole, D5.2 counterbore 5.7 mm deep through the puck and into the foot) |
| Speaker box | part of the dome: the floor of the box is the baffle (1.6 mm), 2.4 mm front wall, the ball's wall at the sides and back, a roof falling at 45° from a 34.4 × 34.2 mm hatch; the lid closes the hatch on 1 mm foam, 2 × M2 × 8 into two D5.4 columns. Air inside: 32.2 cm³, **24.7 cm³** with the speaker, the columns and the stops taken out (SolidCraft) |
| Speaker | BF 32 face down on the baffle over a D29.5 hole, axis 6.8 mm behind the centre, three locating stops; the lid holds it down through foam on the magnet |
| Sound chamber | 5.0 mm tall between the 1.8 mm floor and the baffle, closed at the front by the pad; a deflector cone D10 × 3.3; five fins under the baffle (they carry its bridges); 20 slots 2.4 × 4.4 mm round the back 216° of the base, 186 mm² open (40% of the cone's 470 mm²) |
| Floor | flat at 27 mm below the centre, D47.6 |
| Puck | part of the dome: a D60 × 3 mm disc under the foot, its centre 3 mm behind the ball's (so it reaches 27 mm forward and 33 mm back, inside the ball's outline seen from above); R1 round its top edge, R0.6 at the bed. A D58 silicone disc under it |
| Front block | printed solid, in the dome in front of the speaker box, beside and above the bezel's tab: from the floor up to 3 mm below the centre, its front face parallel to the seam 2.5 mm behind it, a 17 × 7.5 mm channel for the tab, the speaker box's 2.4 mm front wall behind it. Kept out of the sealed speaker box |
| USB-C | a collar from the back wall to the XIAO's back edge with a 13.2 × 7.6 mm slot (2 mm corners), its axis 32.7 mm above the floor |
| XIAO | on the lid, board 5.4 mm above it (room for the USB-C receptacle and the parts underneath), front corners on two ledges, held at the sides by two stubs with 0.26 mm crush ribs; its top is 0.1 mm under the shell at the back corner with Seeed's full 15 mm height |
| Microphone | five D1.2 holes in the top, above the middle of the Sense board |
| Amplifier | in two posts with 1.8 mm slots, 0.5 mm deep, in front of the XIAO |

## Checks (SolidCraft)

`tools/checks.py` runs them all on the model and writes the results; numbers from the last run:

| Check | Result |
|---|---|
| Collisions, printed parts with each other | none |
| Collisions, printed parts with the bought parts | only the intended contacts: the camera's crush ribs (3.1 mm³), the ring's 0.2 mm press on each standoff (1.9 mm³ each), the XIAO's crush ribs (0.5 mm³); the amplifier rests on its post feet (touching) |
| Display seat | the glass clears the seat by 0.245 mm all round and sits on the lip; the LCM step 1.67, the PCB 0.38, the parts behind it 1.56 from the ring, the GH header 0.46 from the ring, the plugged cable 0.60 from the lid |
| USB-C plug (12 × 6.5 mm overmould, 28 mm long) | no collision; 0.55 mm from the slot's walls; the XIAO's receptacle is 2.13 mm from the dome |
| Camera | the head (8.5 × 8.5 × 5.4 mm) clears the dome by 6.3 mm, the flex by 5.7 mm; a 75° (diagonal) view cone from the lens out to 12 mm in front of the face clears the bezel, the ring and the dome |
| Speaker | 0.25 mm from the stops and the box, 2.9 mm under the lid (the foam strips fill it) |
| Assembly, taken apart backwards in steps with a collision check at each | the bezel with the display, the ring and the camera swings open about the seam's top edge by 2, 4, 6, 8, 10, 15, 20 and 25° and comes out 5 to 60 mm along the face's normal: clear at every step; the lid with the XIAO and the amplifier slides out level 5 to 60 mm: clear; the speaker lifts 5 to 20 mm through the hatch and comes out 10 to 60 mm through the front: clear (32 steps, all clear) |
| Hook | pulled straight out 0.5 mm, the bezel's lip runs into the dome's ridge (0.7 mm³): it holds |
| Bezel screw | its path through the puck, the foot and the pad stays open (a probe the shank's size: 45.6 of 45.6 mm³; one the head's size in the counterbore: 108.0 of 108.0 mm³); the speaker box's air is unchanged (32.2 / 24.7 cm³) |
| Wall thickness (SolidCraft's sampler, min 1.6 mm) | every wall is drawn at 1.6 mm or more (shell 1.8, baffle and roof 1.6, front wall 2.4, lid 2.0, ring 2.0) except the 1.2 mm lip in front of the glass, as on the Orb (bezel: thinnest 1.13 mm where its chamfer meets the lip). The sampler's other minima sit on edges, not walls: hole rims (mic holes, 0.07 mm at the rim), the crush ribs (0.26 mm by design), the ridge's step and the lid's post feet (0.4 mm where a 1 mm step meets the post). Ring: 1.8 mm, nothing under 1.6. The dome has 42 of 583 sample points under 1.6 mm (45 of 585 in the previous version), all on edges; the solid front block and the puck add no thin wall |

## Stability

`tools/stability.py`, with SolidCraft's volumes and centres of mass, every printed part solid (100% infill, PETG at
1.27 g/cm³), nothing loose, and the bought parts' masses (BF 32 28 g and MAX98357A 1.2 g from their data sheets; the
display 12 g, the XIAO 6 g and the camera 2 g estimated; screws, wires, foam and the silicone disc 6.5 g): **141 g**,
centre of mass 0.3 mm in front of and 5.3 mm below the ball's centre, 24.7 mm above the desk. It tips about the
silicone disc's edge, taken 1 mm in from the puck's. The target is 1.5 N at every point of the screen and 1.5 N before
it slides on soft silicone:

| Load | Before (132 g, the previous version on its D47 foot) | Now (141 g: solid PETG, D60 puck) |
|---|---|---|
| Tap square to the glass at the glass's centre: tips backward at | 3.58 N | **5.32 N** |
| Tap square to the glass at the top of the opening: tips backward at | 1.22 N | **1.71 N** |
| Tap square to the glass anywhere in the opening (its rim and a 4 mm grid inside) | 1.22 N (the top) | **1.71 N** (the top) |
| Tap square to the glass at the bottom of the opening | never tips | never tips |
| Press straight down on the bezel's lower front edge (anywhere 60° either side of its lowest point): tips forward at | 3.08 N | **3.95 N** |
| Slides on soft silicone (μ 0.95) at | 2.34 N | **2.49 N** |
| Slides on harder rubber (μ 0.6) at | 1.16 N | 1.24 N |
| Slides on bare plastic (μ 0.35) at | 0.59 N | 0.63 N |

μ 0.95 is the table value for soft rubber on dry wood
([engineerlaboratory.com](https://www.engineerlaboratory.com/tables/friction-coefficients-of-common-materials));
check yours: the disc on a board tilted until it slides, μ = tan of that angle. Printed in PLA at 95% of solid
(`RHO=1.24 INFILL=0.95`) it is 135 g, 1.63 N at the top and 3.78 N on the lower edge.

**What it reaches and what limits it:** every point of the glass holds 1.5 N, the centre and the lower edge hold more
than 3 N, and it slides only above 2.4 N on soft silicone. The top of the opening is the weakest point at 1.71 N: it
sits 50 mm above the desk. 3 N there would need a puck about D74 reaching 47 mm behind the ball's centre, wider than
the ball itself; the D60 puck stays inside the ball's outline seen from above. Taps average 0.5 N and reach about
2.6 N (Asakawa et al. 2017), so a firm tap high on the glass can still rock it back. It does not fall: the centre of
mass is below the ball's centre, so once off its puck it rolls back onto it.

## Sound

`tools/sound.py`: a closed box with the BF 32's Thiele/Small values (fs 280 Hz, Qts 1.2, Vas 0.026 l, Sd 4.7 cm²;
fs from [Visaton's data sheet](https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf),
the rest from [hifisound.de](https://www.hifisound.de/Do-it-yourself-Products/Speaker-Drivers/Fullrange-Speakers/Visaton-BF-32-Mini-full-range.html))
and the box's 24.7 cm³ of air:

| | fs 280 Hz (data sheet) | fs 220 Hz (some shops) |
|---|---|---|
| Box resonance fc | 401 Hz | 315 Hz |
| Qtc | 1.72 | 1.72 |
| F3 | 275 Hz | 216 Hz |
| Peak | +5.1 dB near 450 Hz | +5.1 dB |

Relative to the passband: −16 dB at 150 Hz, −10 at 200, −5 at 250, +4.7 at 400, +2.5 at 700, +1.2 at 1 kHz. The
driver's own Qts of 1.2 makes any box this size peaky; the high Qtc is a hump of about 5 dB round 400–500 Hz that a
firmware EQ cut of about 5 dB round 450 Hz would flatten in this model. Loudness is set by the amplifier: 1.8 W into 8 Ω at 5 V
([Adafruit](https://www.adafruit.com/product/3006)) gives at most about 81 dB at 1 m. Not modelled: leaks, the 5 mm
chamber and the slots (they shape the top end more than the bass).

## Confirm on the real parts

- XIAO: the height with the Sense board (the model uses Seeed's 15 mm and has 0.1 mm to spare at the back corner),
  how far the USB-C receptacle sticks out past the board's edge (0.9 mm in the model), what hangs under the board
  (2 mm kept clear), and where the PDM mic sits on the Sense board (the mic holes are over its middle).
- Camera: the head's size (8.5 × 8.5 × 5.4 mm), where its pupil sits (0.8 mm behind its front in the model), its view
  (75° diagonal assumed), the flex's length and where it leaves the head; then the picture's orientation in firmware.
- Display: the GH1.25 plug's height on the PCB's back (6.5 mm assumed) and the PCB tab's outline (Waveshare's
  drawing: 14.2 mm wide, down to 20.7 mm below the centre).
- BF 32: where its solder lugs sit (on top of the magnet in the model) and its real fs (280 Hz on the data sheet,
  220 Hz in some shops).
- MAX98357A: no parts within 0.6 mm of its long edges, where the posts hold it.
- The 1.2 mm lip and the 0.25 mm seat clearance on your printer: that is what `fit_test.stl` is for.
- Stability: weigh the finished ball (141 g assumed in PETG at 100% infill), and tilt-test the silicone disc on your
  desk (μ 0.95 assumed for soft silicone). The bought parts'
  masses besides the BF 32 and the amplifier are estimates.

## Files and tools

- `tools/gen_mini.py` writes the SolidCraft command script (`python3 tools/gen_mini.py <work_dir>`); build it with
  `solidcraft-cli run <work_dir>/mini.json --save <work_dir>/mini.sc`.
- `tools/checks.py <work_dir>` builds the model if needed and runs every check above; `tools/stability.py` and
  `tools/sound.py` read its `checks.json` (`RHO=1.24` and `INFILL=0.95` try PLA and a lighter infill).
- `tools/export.py <work_dir> case/orb-mini` writes `orb-mini.step`, `stl/` (placed for printing) and the meshes for
  the renders.
- Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-mini/tools/render.py -- <work_dir>/render/assembly.stl case/orb-mini/renders <work_dir>/render/half.stl <work_dir>/render/parts_half.stl`
