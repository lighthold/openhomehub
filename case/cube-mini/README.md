# Cube Mini case

The smallest OpenHomeHub device: a square screen leaning back 15° on a short round neck in front of a D52 mm speaker base, in
black, standing on a 6 mm plinth with round ends. The screen is a **Waveshare 1.54inch Touch LCD Module** (240 × 240,
40.2 mm glass) in a 44.2 × 60.1 mm head with R3 corners. The camera, Seeed's OV5640 for the XIAO, sits centred in the band above the glass. The brain is a
**Seeed XIAO ESP32-S3 Sense**, lying in the base, and its microphone listens through a small hole in the top. The base
holds a **Visaton BF 32**, firing down in its own closed box, and a **MAX98357A** amplifier. The sound leaves through
136 small holes round the foot. Power comes in through the XIAO's own USB-C port, which sits in a mouth in the base's
right side.

The whole thing is 58.0 mm wide (the plinth), 90.1 mm deep and 83.8 mm tall. The head's lowest edge is 22 mm above
the desk. Its front is 4.1 mm ahead of the plinth's front edge. Wiring, pins and parts are in
[`firmware/openhomehub/MINIS.md`](../../firmware/openhomehub/MINIS.md).

It prints as five parts:

- the head: the **shell** (the face, the glass seat and the camera band) and the **back** plate, which carries the
  neck;
- the base: the **pod** (the plinth, the foot, the grille band, the sound chamber and the speaker's box), the **deck**
  (the box's lid, with cradles for the boards and the neck) and the **cap** (the dome over the electronics, solid at
  the back).

It uses eleven M2 screws and no glue. The camera, the boards and the cap are held by crush ribs. The back plate snaps
into the shell and four screws hold it there. One screw holds the neck in its cradle. Nothing is loose: the cap's
dome is printed solid behind and above the boards, and the pod stands on a solid 58 × 86 mm plinth with round ends,
6 mm thick. That printed weight and footprint keep it standing when the screen is tapped.

Modelled in SolidCraft. The source is `cube-mini.solidcraft.json` (the full timeline), with `cube-mini.step` for other
CAD tools. `tools/gen_cube_mini.py` writes the SolidCraft command files that the timeline, the checks, the print STLs
and the render meshes were built from.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back, with the neck going into the cap](renders/back.png)

![From the right: the USB-C mouth, the mic hole on top and the sound holes](renders/base.png)

![Side, at the fixed 15°](renders/side.png)

| File | Print | Count |
|---|---|---|
| `stl/shell.stl` | Face down on the bed (the STL is already placed that way), no supports. | 1 |
| `stl/back.stl` | Inner face down, neck up (already placed), no supports. | 1 |
| `stl/pod.stl` | Upright on its plinth (already placed), no supports. | 1 |
| `stl/deck.stl` | Underside down (already placed), no supports. | 1 |
| `stl/cap.stl` | Upright on its rim (already placed), no supports. | 1 |

## Print settings

- **Material and settings:** black PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, **100% infill** (the printed weight
  is what keeps it standing; see Stability). Bambu Studio refuses 100% sparse infill; set 99%.
  - Solid, the five parts are 85.4 cm³: shell 7.3, back 9.4, pod 42.0, deck 10.0 and cap 16.6. That is 108 g of PETG
    at 1.27 g/cm³.
  - Bambu Studio (P2S, 0.20 mm Standard, Bambu PETG HF, 3 walls, 99% infill) slices all five on one plate to 103 g
    and 2 h 46 min.
  - Give the pod 4 walls so the box stays stiff and quiet.
- **No supports anywhere.** On a Bambu P2S each part fits the plate many times over; print all five on one plate.
  - **Shell:** stands on its face. The walls, the camera block and the snap ridges grow straight up from it.
  - **Back:** lies on its inner face. The neck tube stands straight up and the tongue is a fin at its end. The screw
    holes' countersinks open upward. The tongue's horizontal D2.2 hole needs no support at that size.
  - **Pod:** stands on its plinth. The plinth is a plain slab on the bed with a 0.6 mm round at the bed and 1.5 mm
    round its top edge; the foot ring above it steps in 0.6 mm. The 2 mm driver seat bridges up to 17.7 mm between the eight ribs under it. The
    deflector cone narrows upward. The D1.8 sound holes are horizontal and print as they are.
  - **Deck:** lies on its underside. Everything on it grows up from the plate.
  - **Cap:** stands on its rim.
    - Inside, the dome is a 45° cone up to a flat D25.9 roof, which is a short bridge.
    - The solid back's underside is a 45° slope; its flat bottom at the back overhangs the skirt by 2.2 mm.
      SolidCraft's overhang report for the cap: 518 mm² past 45° (938 in the previous version, with a closed
      pocket there).
    - The neck's arch is D17.5 (a horizontal hole of that size prints without support, with a little droop at the
      top).
    - The USB-C mouth bridges 9 mm between its rounded corners.
- **Finish:** a smooth PEI or glass bed gives the face a glossy finish, so the black frame reads as one piece with the
  screen's black glass.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare **1.54inch Touch LCD Module** (SKU 34370) | 40.20 mm square glass, 27.72 mm picture whose lower edge is 6.00 mm above the glass's. Glass front to the back of the PCB 6.00 mm, then four M2 standoffs 3.50 mm long on a 26.00 × 28.50 mm pattern ([dimension drawing](https://docs.waveshare.com/1.54inch_Touch_LCD_Module)). It ships with a 12-pin GH1.25 cable, which is used for the wiring. |
| **Seeed XIAO ESP32-S3 Sense** | 21 × 17.8 mm, 15 mm high with the Sense board ([Seeed wiki](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/); modelled from [Seeed's 3D model](https://files.seeedstudio.com/wiki/SeeedStudio-XIAO-ESP32S3/res/seeed-studio-xiao-esp32s3-sense-3d_model.zip)). Its USB-C port powers the device and flashes it. |
| **Seeed OV5640 camera for XIAO ESP32S3 Sense** (114993115) | **Required.** The stock camera's flex is too short to reach the head. The OV5640 module (MJY5OAF-F3M-V1) is 8.5 × 8.5 × 5.4 mm with a 69° view and a **70.5 mm** flex ([datasheet](https://files.seeedstudio.com/wiki/OV5640_for_ESP32S3_sense/OV5640_Datasheet.pdf)). The case's path uses 59.7 mm of it. |
| **Adafruit MAX98357A** I2S amplifier ([product 3006](https://www.adafruit.com/product/3006)) | 19.4 × 17.8 mm ([guide](https://learn.adafruit.com/adafruit-max98357-i2s-class-d-mono-amp)). Solder the speaker wires to its + and − pads instead of fitting the terminal block. |
| **Visaton BF 32, 8 Ω** (art. 2242) | 3.2 cm full-range driver. Square basket 32 × 32 mm with four D2 holes on a 24.5 mm square, 15 mm deep to the lugs, 28 g ([datasheet](https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf), [product page](https://www.visaton.de/en/products/drivers/fullrange-systems/bf-32-8-ohm)). |
| 4 × M2 × 6 countersunk screws | Hold the back plate to the module's standoffs, from behind. |
| 4 × M2 × 6 pan-head screws | Hold the driver's flange to its seat. They cut their own thread. |
| 2 × M2 × 10 countersunk screws | Hold the deck to the pod. They cut their own thread. |
| 1 × M2 × 8 pan-head screw | Holds the neck's tongue in its cradle on the deck. |
| 1 mm craft foam (EVA) | A 32 mm square gasket with a D29 opening under the driver's flange, and a ring D51.2 / D48.4 on the pod's rim under the deck. Both keep the box airtight without glue. |
| Thin stranded wire (0.14 mm²) and heat-shrink tube | About 2 × 8 cm from the amplifier to the driver. The display cable's free ends reach the XIAO. |
| 1 mm self-adhesive **soft silicone** sheet, 56 × 84 mm | Cut to the plinth's outline (a stadium with R28 ends), 1 mm inside its edge, and stuck under it; no screw comes through the plinth. Soft silicone (μ about 0.95 on dry wood) holds 2.1 N before it slides; harder rubber (μ 0.6) 1.2 N, the bare plinth 0.7 N (see Stability). |
| USB-C cable and a 5 V USB power supply | Plugs into the XIAO through the base's right side. |

## Assembly

1. **Speaker:** lay the foam gasket on the pod's seat, set the driver on it face down with its corners turned 45° to the
   pod's front (its four holes over the four pilots on the ribs) and screw it down with the four M2 × 6 pan heads.
   Solder about 8 cm of red and black wire to its lugs.
2. **Deck:** lay the foam ring on the pod's rim. Pass the two speaker wires up through the two small holes in the
   deck's left front, then screw the deck onto the pod with the two M2 × 10 countersunk screws. The box is now
   closed.
3. **Boards:**
   - Push the amplifier into its cradle on the left, chip up. Two ribs in its back fence press it
     forward.
   - Push the XIAO into its cradle on the right, USB-C to the right, Sense board on top. Two ribs in its back fence
     press it against the front fence. Its end sits against the stop next to the amplifier. Its USB-C sits next to
     the post at the right front.
   - Solder the speaker wires to the amplifier's + and −, and the amplifier and display wires to the XIAO
     ([wiring](../../firmware/openhomehub/MINIS.md#wiring)). Keep the wires flat and low behind the XIAO; the cap
     clears them.
4. **Head:**
   - Lay the shell face down on a soft cloth.
   - Push the camera into its pocket in the band from behind, lens first, flex pointing down. Two crush ribs hold it
     at the sides.
   - Lead the flex down the shallow groove behind the glass's top edge.
   - Plug the display cable into the module's GH1.25 socket. Drop the module into the shell from behind, glass first,
     with the socket at the bottom.
   - Run the flex over the module's top edge, and the display wires in a loop under the socket and up the plate's
     recess. Pass both through the neck tube from the inside.
   - Press the back plate in: it snaps behind the ridges in the ceiling and the floor, its inner face on the module's
     four standoffs.
   - Fit the four M2 × 6 countersunk screws into the standoffs. Snug, not tight: they hold the glass against the lip.
5. **Connect the head:** plug the camera flex into the Sense board's camera socket (it reaches with a 45° fold above
   the board), and finish the display wires if you left them for this step.
6. **Neck:** lower the head so the neck tube drops straight down into its cradle on the deck's front. The tongue at its
   end lands on the pad behind it. Screw the tongue down with the M2 × 8 pan head.
7. **Cap:** hold the cap above and a little behind the base. Bring it down straight over the last 2 cm so its slot
   goes round the neck, and press it onto the deck's step. Six crush ribs hold it. To open the device, pull the cap
   straight up.
8. Stick the silicone sheet under the plinth.

![Cutaway](renders/cutaway.png)

## Tilt

The head is fixed at 15° back. There is no hinge. A hinge would add parts and screws, and the camera flex and the
display wires would have to bend through it every time it moved.

15° is the top of the 10 to 15° range considered, and the Cube's middle position. On a desk the eyes sit well above a
screen this low, so the further it leans back, the closer it comes to square to the line of sight. The lens looks
straight out of the glass, so the lean also points the camera 15° up, toward a seated face rather than the desk. More
lean would make backward tipping easier, which is already the device's weak side (see Stability).

## Sound

The BF 32 fires down through a D30 opening in a 2 mm seat into the 8 mm sound chamber under it. A deflector cone
spreads the sound out to 136 holes of D1.8 in three staggered rows round the pod: 346 mm² open, 74% of the cone's
470 mm². The box behind the driver is closed, from the seat to the deck, and sealed by the two foam gaskets without
glue. The speaker wires pass through two D1.2 holes in the deck. Use wire whose insulation is about 1.2 mm across, so
it fills them; a small leak there would only lower the box's Q a little.

Its air was measured in SolidCraft: 24.6 ml with the driver as a solid stand-in, and about 28 ml with the real, open
basket. Closed-box numbers (`tools/sound.py`) use fc = fs·√(1 + Vas/Vb) and Qtc = Qts·√(1 + Vas/Vb):

| Driver data | Box | fc | Qtc | Peak | −3 dB |
|---|---|---|---|---|---|
| BF 32, 8 Ω: fs 280 Hz, Qts 1.2, Vas 26 ml ([hifisound.de](https://www.hifisound.de/Do-it-yourself-Products/Speaker-Drivers/Fullrange-Speakers/Visaton-BF-32-Mini-full-range.html)) | 24.6 ml | 402 Hz | 1.72 | +5.1 dB at 440 Hz | 275 Hz |
| | 28.0 ml | 389 Hz | 1.67 | +4.8 dB at 429 Hz | 267 Hz |
| BF 32 S, 4 Ω: fs 302 Hz, Qts 1.12, Vas 30 ml ([KLANG+TON 3/2019](https://www.hifisound.de/out/media/pdf.php?r=pcvHyAw6eNncWdwGsrADxN6IluI1LxFGzivzojadUaIcPH81EhEQgYYQVVjoxI4bsMllfsMvXkU2E3QIaAiTdA%3D%3D.pdf)) | 24.6 ml | 450 Hz | 1.67 | +4.9 dB at 497 Hz | 309 Hz |
| | 28.0 ml | 435 Hz | 1.61 | +4.6 dB at 484 Hz | 300 Hz |

Visaton publishes only fs (280 Hz) for the BF 32. The other values come from the two sources above.

The box is small for this driver (Vas is about as big as the box), so it peaks about 5 dB near 430 Hz and rolls off
below about 270 Hz. That suits speech and the device's voice, and a peaking EQ in the firmware can flatten it. A
bigger box is not possible in a D52 base without making the device taller. The chamber's air in the holes resonates
near 4.6 kHz, above the main speech band.

## Stability

`tools/stability.py`, with SolidCraft's volumes and centres of mass, every printed part solid (100% infill, PETG at
1.27 g/cm³), nothing loose, and the bought parts' masses (the module's 10 g is an estimate, because Waveshare lists no
weight): **160 g**. It stands on its plinth, 58 × 86 mm with round ends, and tips about the silicone sheet's edge, taken
1 mm in from the plinth's. The centre of mass sits 40.8 mm behind the plinth's front edge and 45.2 mm in front of its
back edge, 31.1 mm above the desk. The targets: 3 N pressed down on the head's lower front edge, 1.5 N anywhere on the
picture, 1.5 N before it slides on soft silicone:

| Push | Before (138 g, the previous version on its D52 foot) | Now (160 g, solid PETG on the plinth) |
|---|---|---|
| Square to the glass, on the picture's top edge: tips backward at | 1.10 N | **1.65 N** |
| on the picture's centre | 1.71 N | **2.45 N** |
| on its lower edge | 3.84 N | **4.76 N** |
| anywhere on the picture (a 9 × 7 grid over it) | 1.10 N (the top edge) | **1.65 N** (the top edge) |
| Pressed straight down on the head's lower front edge (anywhere along it, the round corners included): tips forward at | 0.92 N | **5.18 N** |
| Slides back, bare plastic (μ 0.4) | 0.63 N | 0.73 N |
| Slides back, harder rubber (μ 0.6) | 1.00 N | 1.16 N |
| Slides back, soft silicone (μ 0.95) | 1.78 N | **2.07 N** |

μ 0.95 is the table value for soft rubber on dry wood
([engineerlaboratory.com](https://www.engineerlaboratory.com/tables/friction-coefficients-of-common-materials)); check
yours by tilting a board with the device on it until it slides: μ = tan of that angle. Printed in PLA at 95% of solid
(`RHO=1.24 INFILL=0.95`) it is 152 g and 1.57 N at the top edge.

**What it reaches and what limits it:** every target is met. The plinth reaches 4 mm under the head's front, so a press
on its lower edge no longer levers the device over the foot's front edge: 5.18 N, where the D52 foot gave 0.92 N. The
weakest point is a push square to the glass at the picture's top edge, 1.65 N: the head is high and the plinth's back
edge is 45 mm behind the centre of mass. 3 N there would need the plinth to reach about 25 mm further back (111 mm deep
instead of 86), behind the cap by more than the cap's own radius. Touch-screen taps average about 0.5 N and rarely
pass 2 N ([Asakawa et al. 2017](https://www.sciencedirect.com/science/article/abs/pii/S1050641116301225)). A tap is
short, so it moves the device less than a steady push of the same force does; these static numbers are the cautious
case. It is a voice device; steady it with a finger for long touch sessions.

## Design numbers

Coordinates: the pod's foot (the plinth's top) is z = 0 and the desk z = −6, x is to the right and y to the back,
and the base's axis is the vertical through y = 45.03. "Head" numbers have y going back from the glass's front (y = 0)
and z up the screen from the glass's centre. The head is built there, tilted back 15° about x and lifted 44.98 mm, so
its back lower edge is 16 mm above the foot and 22 mm above the desk.

| What | Value |
|---|---|
| Head | 44.2 × 60.1 mm, 15.4 mm deep (1.6 mm front lip, 13.8 mm from the glass's front to the back). 1.8 mm walls. R3 corners seen from the front, R1 on the front edges, R0.6 round the back. Inside corners R1.2. |
| Glass seat | 40.4 mm square pocket (0.2 mm play round the 40.2 mm glass). The glass sits on the 1.6 mm lip. |
| Screen opening | 37.8 × 37.8 mm with R3 corners, so the lip covers 1.2 mm of the glass all round. The 27.72 mm picture sits inside it with about 5 mm of black glass round it. |
| Borders | 2.0 mm at the sides, 6.2 mm below the glass and 13.7 mm above it. |
| Camera | OV5640 lens on the head's centre line, 26.35 mm above the glass's centre, centred in the 14.9 mm band between the opening and the top. The lens's front is in the glass plane, behind a 1.6 mm skin with a conical hole: D3.0 at the lens, opening at 40° to D5.7 at the face. An 8.9 mm square pocket for the module, two 0.35 mm crush ribs at its sides. A 9.2 mm wide, 1 mm deep groove behind the glass's top edge takes the flex down. |
| Back plate | Solid, 4.3 mm thick, in the shell's open back with 0.2 mm play. Its inner face rests on the module's standoffs, 9.5 mm behind the glass's front. A 1.0 mm round ridge in the shell's ceiling (full width) and two in its floor snap 0.2 mm deep into grooves in the middle of the plate's edges. Four countersunk M2 × 6 screws, sunk 1 mm, go into the standoffs. A 19 mm wide, 1.5 mm deep recess in its inner face takes the display plug and wires up to the neck. |
| Room inside the head | 6.65 mm below the module's PCB for the GH1.25 plug and the wires' 180° bend. The camera flex runs back just above the PCB's top edge, below the camera block. |
| Neck | A D17 tube (1.6 mm wall, D13.8 bore) on the plate's back, 10 mm above the glass's centre and square to the plate, 15.7 mm long. A tongue 8 mm wide, 7 mm long and 3 mm thick at its end, under the axis, with a D2.2 hole for the M2 × 8. |
| Base | D52. Pod 29.5 mm tall with 2 mm walls, its lowest 1 mm a D50.8 foot ring. Deck 1.6 mm plate at z 30 to 31.6, with a D47.5 step up to z 34. Cap: a D52 cylinder with a half sphere on top (centre at z 38), 64 mm tall from the foot, 2 mm walls. |
| Plinth | Part of the pod, under the foot ring: a 6 mm solid slab, 58 mm wide with R29 round ends, from y = −4 (4.1 mm behind the head's front) to y = 82 (11 mm behind the cap); R1.5 round its top edge, R0.6 at the bed. A 1 mm soft silicone sheet under it |
| Neck cradle | A trough on the deck's front, 0.1 mm round the tube, that comes out flush with the cap where the cap's slot is, and a pad under the tongue with a D1.6 pilot 6 mm deep. The cap's slot is 17.5 mm wide from its rim up to an arch 0.25 mm round the tube. 6 mm of tube show between the head's back and the cap. |
| Speaker box | Seat (2 mm) at z 10 to 12 on eight ribs; the driver on a 1 mm gasket (0.5 mm squeezed), face down, its flange turned 45° so its corners clear the deck's bosses. Four D1.6 pilots 6 mm deep. Box air 24.6 to 28 ml (see Sound). |
| Sound chamber | 8 mm tall between the 2 mm floor and the seat. A deflector cone D18 × 6. 136 holes D1.8 in three staggered rows (z 3.6, 5.9 and 8.2), 17 to each eighth of the round, clear of the ribs. |
| Deck fixing | Two countersunk M2 × 10 at 45° and 225° on R21.5, into bosses D5 on the seat with D1.6 pilots 8 mm deep. A 1 mm foam ring on the pod's rim, squeezed to 0.5 mm. Two D1.2 holes for the speaker wires. |
| Cap fixing | Six crush ribs on the deck's step press 0.2 mm into the cap's skirt, with a 0.35 mm lead-in at the top. |
| Solid back | The cap's dome is printed solid above a 45° slope rising to the front through the point 45 mm above the foot over the XIAO's back edge (z + (y − 45.03) = 56.4), with a flat bottom at z 34.6, 0.6 mm above the deck's step, at the back. The mic hole runs through it. The cap is 16.6 cm³, its centre of mass 6.7 mm behind the axis and 48.9 mm up (SolidCraft). |
| XIAO cradle | Two rails 1.6 mm wide hold its PCB 3.1 mm above the deck. A fence 1.6 mm thick on each long side, with two 0.35 mm crush ribs in the back one; an end stop on the left and a post at the right front beside the USB-C. |
| Amplifier cradle | Two rails 1.6 mm wide, 1.5 mm high. A back fence with two crush ribs; a post at the front left and one at the left end with a rib. |
| USB-C | The XIAO's port faces right, its face 22.25 mm from the axis, its centre at z 38.46. A 14 × 8 mm mouth with R2.5 corners in the cap (as on the Cube) takes plugs up to the USB-C maximum of 12.35 × 6.5 mm. |
| Microphone | A D1.5 hole through the cap's top, 8 mm right of the axis and 2.5 mm behind it, above the Sense board. |
| Camera flex path | From the camera down behind the glass's top edge, back above the module's PCB, through the neck, out of the tube near its top, then down to a 45° fold above the Sense board and into its socket: 59.7 mm of the 70.5 mm flex. |

## Checks

Checked in SolidCraft, each as an empty intersection unless noted. The checks are the commands
`gen_cube_mini.py <dir>/ checks` writes.

- **Every part against every other** (30 bodies, 103 pairs tested, none unchecked):
  - The printed parts, the module (glass, PCB, parts, standoffs, GH1.25 socket and plug), the camera, the XIAO with
    its Sense board, a USB-C plug of the standard's largest overmold (12.35 × 6.5 mm) in its port, the amplifier, the
    driver, both gaskets, all eleven screws, the display wires and the camera flex.
  - All of them clear, with these intended overlaps:
    - the crush ribs gripping the camera (0.9 mm³), the XIAO (0.38 mm³), the amplifier (0.72 mm³) and the cap
      (1.41 mm³);
    - the stand-in flex and wire strips meeting at their bends (0.02 to 0.16 mm³).
  - The closest gaps:
    - the snap ridges in their grooves: 0.05 mm;
    - the USB-C plug and the cap's mouth: 0.08 mm (at the plug's square corner; real overmolds are rounded);
    - the plug and the deck's post: 0.23 mm;
    - the amplifier and the cap: 0.23 mm;
    - the neck and the cap's slot: 0.25 mm;
    - the flex and the Sense board: 0.06 mm.
- **USB-C:** the largest plug the standard allows fits the mouth and its socket; nothing else is within 0.08 mm of
  it.
- **Camera view:** the OV5640's 69° view, as a round cone round the diagonal from a D2.4 aperture at the lens and
  80 mm long, clears the shell, the other four printed parts and the module. The lens hole clears up to about 46°
  either side.
- **Assembly order,** each step as copies moved along their way in:
  - The camera into its pocket from behind: at 6 mm out it is clear; at 3 mm it meets only its crush ribs (0.39 mm³).
  - The module (with its plug) into the shell: clear at 3, 7 and 12 mm out.
  - The back plate onto them: clear at 6 mm out; at 1 mm its edges ride over the snap ridges (5.1 mm³, the shell's
    walls flex 0.2 mm).
  - The head lowered with its neck into the cradle: clear of the deck, the pod, the XIAO and the amplifier at 2, 6 and
    12 mm above.
  - The cap lowered straight down: clear of the back plate, the deck, the boards, the neck screw, the flex and the
    wires at 8, 16 and 22 mm above. At 2 mm it meets only the crush ribs' lead-in (0.11 mm³). From 30 mm straight
    above it would hit the back plate (1.9 mm³), so it comes in from above and behind and goes straight down over
    the last 2 cm.
- **Three controls do collide, as they should:**
  - a view cone of 94° hits the shell (0.28 mm³);
  - the back plate 1 mm out hits the snap ridges;
  - the cap 30 mm up hits the back plate.
- **Walls, 1.6 mm or more** (SolidCraft's thickness analysis, measured from points over every face along the inward
  normal):
  - Shell: 600 points, thinnest 1.80 mm.
  - Pod: 40 of 510 points read under 1.6 mm, all on the 0.6 mm step where the foot ring stands in from the pod's
    wall above the plinth. That step is a shadow line, not a wall. Split off on its own, the plinth has no point
    under 6.0 mm.
  - Back plate, deck and cap: the readings under 1.6 mm (257, 170 and 40 points) are not thin walls:
    - The neck tube's wall is designed at exactly 1.6 mm and reads 1.6. Split off on its own, the tube has no point
      under 1.55 mm, and the tongue's thinnest is 2.4 mm.
    - On the back plate, the rest sit in the four screw countersinks. From the cone, the measuring rays pass the
      counterbore's corner. The plate there is 4.3 mm thick.
    - On the deck, they are the eleven crush ribs, 0.6 mm wide by design, and the ribs' lead-ins. The rails and
      fences are 1.6 mm thick.
    - On the cap (37 of 4703 points under 1.55), they sit at the edges of the mic hole and the neck's arch, where a straight
      cut meets the curved dome at an angle. The dome is 2 mm thick.
  - An earlier pass of this check found two real slivers, both now fixed: 0.05 mm where the neck's cradle met the
    deck's step, and 0.14 mm beside the tube where the cradle filled the cap's slot.
- **Flex length:** the camera flex's path is 59.7 mm of its 70.5 mm.
- **Plinth and solid back:** all the collision and assembly checks above were rerun with them: the same overlaps and
  the same results at every step (the cap still goes on clear of the boards, the flex and the wires).
- **Tip force and sound:** see Stability and Sound, from SolidCraft's volumes and centres of mass. The speaker box is
  unchanged (24.6 ml).

## Assumptions to confirm on the real parts

- **Display module:** the glass and LCD are 4.4 mm thick in front of the PCB (the drawing gives 6.00 mm from the glass's
  front to the PCB's back). The glass's corners are square or nearly so. The GH1.25 plug stands at most 3.65 mm below
  the PCB, and its wires bend round in the 6.65 mm under it. The module weighs about 10 g.
- **Camera:** the OV5640's flex leaves the module's lower edge at the back and is about 6 mm wide. Its 70.5 mm reaches
  the Sense board's socket along the path above (11 mm spare). The picture's orientation is set in firmware.
- **Microphone:** the Sense board's PDM microphone is roughly under the hole (8 mm right of the axis, 2.5 mm behind it,
  with the XIAO lying USB-C right). If yours is elsewhere, drill a second D1.5 hole above it.
- **BF 32:** its round body is D26 or less, and its lugs stand inside the 32 mm square, 15 mm from the flange. The 4 Ω
  BF 32 S needs no change to the case.
- **Fits:** the crush ribs (camera, XIAO, amplifier, cap) and the snap ridges are sized for a well-tuned P2S. If a fit is
  too tight, scrape the rib; if it is loose, a strip of tape on the rib fixes it.
- **Weight:** 160 g in all with every part printed solid in PETG; weigh it, and tilt-test the silicone sheet on your desk
  (μ 0.95 assumed for soft silicone).
- **Prints:** the cap's 17.5 mm arch and its D25.9 roof bridge cleanly in PETG; check the arch's top for droop.

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube-mini/tools/render.py -- <mesh_dir>
case/cube-mini/renders`. `<mesh_dir>` holds the STLs that `gen_cube_mini.py <dir>/ renders <mesh_dir>/` exports from
the design. Sound and stability numbers: `python3 case/cube-mini/tools/sound.py` and
`python3 case/cube-mini/tools/stability.py`.

To rebuild from scratch:

```sh
SC=/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli
python3 case/cube-mini/tools/gen_cube_mini.py build/                     # build.json, the design
$SC run build/build.json --save build/cube-mini.sc
python3 case/cube-mini/tools/gen_cube_mini.py build/ checks              # checks.json
$SC run build/checks.json --in build/cube-mini.sc --results --json-out build/checks.out.json
python3 case/cube-mini/tools/gen_cube_mini.py build/ export case/cube-mini/   # print STLs and the STEP
$SC run build/export.json --in build/cube-mini.sc
$SC script build/cube-mini.sc --out case/cube-mini/cube-mini.solidcraft.json
```
