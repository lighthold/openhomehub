# Cube case

A square screen floating in front of a domed speaker, in the way of Apple's HomeView. The screen is a **Waveshare
ESP32-P4-WIFI6-Touch-LCD-4B** (4", 720 × 720) in a thin head with rounded corners. A round boss in the middle of the
head's back holds it on a **hinge** at the upper front of a D76 mm dome, so the head hangs in front of the dome and
tilts from upright (0°) to 30° back (15° in the middle); a friction clamp holds any angle in between, firmly enough
that tapping the touch screen does not move it. At 15° the head's lower edge is 29 mm above the desk. The dome is the
speaker's sealed box: a 5 cm driver fires **down** into a 13.6 mm chamber with a deflector cone, and the sound leaves
through 250 small holes in four rows round the base, above a slim foot ring on a solid 5 mm plinth. Power comes in
at the back of the base, as on HomeView: a USB-C socket sits in the grille band and its two wires run up inside the
dome and through the hinge to the screen. The whole thing is 90.9 mm wide; at 15° it
is 122.7 mm deep and 132.3 mm tall (112.4 × 126.9 mm upright, 130.4 × 133.6 mm at 30°). (The name stayed "Cube" so that `BOARD=cube` and the folders keep working.)

The upper corners have a 9 mm radius. The lower corners stay at 5 mm to leave room for the nearly square
module. The 5 mm corners of the window cover only the black border, leaving the full square picture visible.
The border round the glass is 3.7 mm on three sides. The top band is 13.9 mm and has the camera's lens centred in it,
looking straight out along the screen's axis. The module's own USB-C port (for flashing), its buttons, microphones and
power LED are reachable through the head's right side.

It prints as seven parts:

- the head: the **shell** (the face, the glass seat and the camera band) and the **cover** (its back plate);
- the hinge: the **boss** on the head's back, which ends in a round tongue, and the **yoke** on the dome, a fork whose
  two cheeks take the tongue between them;
- the base: the **dome** (the sealed box, printed solid at its back), the **baffle** that closes the box from below
  and carries the driver, and the **bottom** (the floor with the sound chamber, the holes, the power socket and the
  foot ring, on a solid plinth).

The yoke is screwed into a flat seat on the dome, the boss to the cover, and an M4 bolt through the yoke's cheeks and
the boss's tongue is the hinge's axis. The head hooks onto the cover at the bottom and takes two screws at the top. Nothing is
loose: the dome's back is printed solid and the bottom part stands on a solid plinth, 82 × 86 mm and 5 mm thick, so
the printed weight and the footprint keep it standing when the screen is tapped. Nothing is glued: the baffle is
clamped between the bottom part and the dome on a foam gasket by the bottom's four screws, and non-hardening putty
seals the wire holes and the driver's screw holes, so the box is airtight and can be opened again.
Modelled in SolidCraft: the source is `cube.solidcraft.json` (the full timeline), with `cube.step` for other CAD tools;
`tools/gen_cube.py` writes the SolidCraft batch files the timeline was built from. The earlier 16:9 Cube (for the LCD-5)
and the first square Cube are in the git history.

The [Cube Music](../cube-music/README.md) shares this head and hinge: the shell, cover, boss and yoke, the hinge
hardware, the camera and the power socket are the same parts, printed from this folder's STLs. Its timeline is built by
running this folder's `gen_cube.py` for them, and adds a bigger base with a Dayton ND65-4 and two passive radiators.
Only the dome, the baffle, the bottom and the driver differ.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back, with the power socket in the grille band](renders/back.png)

![Base with the sound holes](renders/base.png)

![Upright, at 0°](renders/side_0.png)

![At 15°, the middle](renders/side_15.png)

![Tilted back 30°](renders/side_30.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 16 mm of the shell: the lip, the glass seat and every hole in the right side, to check the module and its ports. Print this first (about 1.5 h). | 1 |
| `stl/shell.stl` | face down on the bed (the STL is already placed that way), no supports | 1 |
| `stl/cover.stl` | outside face down (already placed), no supports | 1 |
| `stl/boss.stl` | on its front face (the face that meets the cover), tongue up (already placed), no supports | 1 |
| `stl/yoke.stl` | on its back face (the face that sits in the dome's seat), cheeks up (already placed), no supports | 1 |
| `stl/base_dome.stl` | upright, open side down (already placed), no supports | 1 |
| `stl/base_baffle.stl` | flat (already placed), no supports | 1 |
| `stl/base_bottom.stl` | plinth down (already placed), no supports | 1 |

## Print settings

- PETG, matte black for the shell and graphite for the other six parts as shown, or one colour throughout,
  0.4 mm nozzle, 0.2 mm layers, 3 walls, **100% infill for every part**: the printed weight is what keeps the Cube
  standing (see Stability). Bambu Studio refuses 100% sparse infill; set 99%. Give the baffle 4 walls so it stays
  stiff and quiet, and the boss and the yoke 4 walls: the hinge's clamp presses on them.
- Solid, the seven parts are 232.2 cm³ (shell 19.7, cover 21.3, boss 3.9, yoke 4.1, dome 126.8, baffle 6.7, bottom
  49.6), 295 g of PETG at 1.27 g/cm³.
- No supports anywhere:
  - The shell stands on its face. The camera pocket and the screw bosses grow straight up, and the USB-C hole is a
    14 mm bridge.
  - The boss lies on its front face: the tongue is a horizontal cylinder whose lower half grows out of the disc, and
    the sleeve round the bolt bridges 6 mm across the wire window. The yoke lies on its back face: its cheeks are
    horizontal cylinders standing on their arms, the bolt holes are D4.4 (horizontal, no support needed at that size),
    the nut pocket's hexagon has a flat at the top, and the 1 mm recess for the washer under the bolt's head is too
    shallow to need one.
  - The dome stands upright. Inside, its roof is a 45° cone rather than a half sphere, the block behind the boss
    seat slopes 45° down to the wall, and the four screw pads stand on the bed. The solid back stands on the bed
    too; the space it leaves round the driver has a 45° roof.
  - The baffle is a flat 2.4 mm disc with eight round holes.
  - The bottom stands on its plinth, a plain slab on the bed with a 0.6 mm round at the bed.
  - The bottom's sound holes are 2 mm wide, small enough to print without supports; the power socket's mouth has
    rounded ends and bridges 9 mm.
- A smooth PEI or glass bed gives the face a glossy finish, so the black frame reads as one piece with the screen's
  black glass.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**4B** (SKU 31416 with camera connector) | A closed 86.5 × 86.5 × 14.5 mm module with a black glass front and a 72.5 mm square picture ([Waveshare](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-4b.htm), drawing in [their repository](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-4B/tree/main/hardware/mechanical)). It has a small speaker built in, on an MX1.25 socket ("AUDIO") inside the module; the case replaces it with the driver below. Not the ETH-2RO version. |
| **SC2336 camera module** ([optional ESP32-P4 kit camera](../../docs/hardware.md#cameras), Hongjia AS-AG638A32M2-50: 10 × 10 mm head, 8.67 mm deep, 50 mm flex with a 24-pin plug) | 1080p30, 66° diagonal view, fixed focus ([datasheet with drawing](https://dl.espressif.com/dl/schematics/camera_datasheet.pdf)). The same camera as the Orb. |
| SC2336 adapter board (24-pin camera plug to the 15-pin 1.0 mm camera port, 32 × 24 mm, Espressif's "MIPI_Sub for SC2336") and a 15-pin 1.0 mm ribbon, same-side contacts, **5 cm** | Sold with the module or as "SC2336 camera adapter board ESP32-P4". A 10 cm ribbon is too long for the 5 mm gap behind the module. |
| Visaton FRS 5 X, 8 Ω (art. 2235) | 5 cm full-range driver, basket D52.5, lugs with D4.2 holes 60 mm apart, 35 mm deep ([datasheet](https://www.visaton.de/en/products/drivers/fullrange-systems/frs-5-x-8-ohm)). About €12. |
| Adafruit USB Type C Breakout Board, horizontal ([product 4090](https://www.adafruit.com/product/4090)) | The power socket: 20.3 × 14 mm, two D2.5 mounting holes 15.24 mm apart, 5.1 kΩ on both CC pins, so USB-C chargers and C-to-C cables give it 5 V. Dimensions from [Adafruit's CAD model](https://github.com/adafruit/Adafruit_CAD_Parts/tree/main/4090%20USB%20C%20Breakout). |
| 2 × M2 × 5 screws | Hold the socket board on its two standoffs; they cut their own thread. |
| Thin stranded wire (0.25 mm², red and black), about 2 × 40 cm for power and 2 × 40 cm for the speaker, and heat-shrink tube | Power from the socket to the module's pin header; speaker from the driver to the module's speaker lead. |
| USB-C cable and a 5 V USB power supply, 2 A or more | Plugs into the back of the base. For flashing, any USB-C cable fits the module's own port through the right side of the head. |
| 2 × M3 × 10 pan-head screws | Hold the head to the cover at the top, from behind; they cut their own thread in the two bosses in the band. |
| 4 × M3 × 8 countersunk screws | Hold the cover to the boss, from the front (inside the head); they cut their own thread in the boss. |
| 2 × M3 × 12 countersunk screws | Hold the yoke to the dome, from the yoke's trough; they cut their own thread in the dome's seat block. |
| M4 × 40 button-head screw (ISO 7380), black | The hinge's axis, through the yoke's cheeks and the boss's tongue. A 2.5 mm hex screwdriver turns it. |
| M4 nylock nut (DIN 985) | Sits in the hexagonal pocket in the yoke's left cheek, so only the bolt is turned; its nylon ring keeps the friction setting. |
| 3 × M4 washers, 4.3 × 9 × 0.8 mm (DIN 125) | One on each side of the tongue (the two faces that slip when you tilt the head) and one under the disc springs. |
| 2 × disc springs 8 × 4.2 × 0.3 mm (DIN 2093 series B) | Under the bolt's head, stacked with their outer edges together. Each gives 119 N at 0.19 mm of its 0.25 mm travel ([Schnorr's handbook](https://www.schnorr.com/_files/ugd/c85325_bc9df82fc7144a1086b8d691a7d8401c.pdf?index=true), [table](http://www.discspringsource.com/DIN-2093-disc-spring.html)), so the clamp stays near its setting as the plastic settles. A DIN 6796 conical washer is far too stiff here (about 3.7 kN flat). |
| 4 × M3 × 25 pan-head screws (ISO 7045 / DIN 7985, A2), e.g. [schraubenkasten.de](https://www.schraubenkasten.de/schrauben/sontige/din-7985-linsenschraube-h/m-3-din-7985-a2-edelstahl-linsenschrauben-mit-kreuzschlitz-h_200643_15806) | Clamp the bottom, the baffle and the dome together, from below, through the plinth; they cut their own thread in the dome's four 10 mm deep D2.5 pilots (9.4 mm of thread). Their heads sit in D7.2 counterbores 8.4 mm deep, wide enough for a 6 mm screwdriver. |
| 2 × M3 × 10 screws with nuts | Hold the driver's lugs to the baffle; flat pliers hold each nut from the side. |
| Non-hardening putty (plumber's putty or Bostik Blu Tack), e.g. [Kaufland](https://www.kaufland.de/product/458922020/) | Seals the two wire holes (the baffle's and the dome's) and the driver's two screw holes. It stays soft, so the box can be opened again. |
| 1 mm craft foam (EVA) | A D76 disc on the baffle, the box's gasket and the driver's: cut a D46 hole at its centre, D3.4 holes over the baffle's six small holes (four at the edge for the bottom screws, two beside the big hole for the driver's lugs) and a D3.5 hole over the power wires' hole at the front left. Four 6 mm pads on the cover's four pads. |
| 1 mm double-sided foam tape | Holds the camera adapter board to the back of the module. |
| 1 mm self-adhesive **soft silicone** sheet, 80 × 84 mm | Cut to the plinth's outline 1 mm inside its edge (R40 round the back, straight at the front with R29 corners), with four D8 holes over the bottom screws' counterbores, and stuck under the plinth. Soft silicone (μ about 0.95 on dry wood), not felt: felt lets it slide when you touch the screen. |

## Optional Thread radio

Use the shared [Cube shell](../cube/stl/shell.stl). Fix a headerless ESP32-H2-Zero to the flat inside
the top of the camera band with a 12 × 12 × 1 mm removable foam pad. Face the components down, USB toward the
side with the buttons and antenna toward the camera. Route the four short leads under the USB end to P2.
The wires stay in the moving head. No wire goes through the hinge.

The radio envelope clears the shell by 0.5 mm and the cover by 0.75 mm. The lead envelope ends 0.1 mm from
the module at P2. Dry-fit the actual plug and check the cover through the full tilt range.

![Radio and internal lead path in the camera band, viewed from the back](renders/thread.png)

See [wiring and setup](../../docs/hub.md) before assembly. These are CAD clearances. The fit and antenna range still need a physical test.

## Assembly

1. **Check the fit** with `fit_test.stl`: the module's glass should drop into the frame from behind and sit flat on
   the lip, with the picture fully inside the opening, its buttons sliding down the two grooves and its right-hand
   USB-C port, microphones and LED behind their holes.
2. **Power socket:** solder 40 cm of red wire to the socket board's VBUS pad and 40 cm of black wire to GND. Set the
   board on the bottom part's two standoffs at the back, socket out through the mouth in the grille band, and screw it
   down with the two M2 × 5 screws.
3. **Speaker:** lay the foam disc on the baffle's top, holes over holes, set the driver on it face down with its lugs
   over the two small holes beside the big one, and screw it down with the two M3 × 10 screws from below, holding
   each nut on top of its lug with flat pliers from the side. Press a pea of putty over each nut, so the screw holes
   stay airtight. Solder 40 cm of red and black wire to the driver's tabs (red to +) and twist the pair.
4. **Close the box:** from below, pass the two power wires up through the small hole at the front left of the baffle
   and the foam. Lay the dome upside down and lead all four wires (power and speaker) from inside it out through the
   hole in the round flat on its front (7 mm below the flat's centre). Set the baffle on the dome's rim, foam side
   down and the driver inside, the four holes at its edge over the dome's four screw pads. Fill both wire holes with
   putty from outside, round the wires. The box must be airtight.
5. **Bottom:** still upside down, tape the power wires' slack flat to the bottom part's floor away from the deflector,
   lay the bottom part on the baffle, its spacers over the four holes, and screw the three parts together with the
   four M3 × 25 screws through the plinth. Tighten them in turn until the dome's rim presses the foam evenly all
   round (to about half its thickness). Stick the silicone sheet on the plinth, its holes over the screw heads.
6. **Yoke:** pass the four wires through the slot in the yoke's floor (below the bolt hole), set the yoke into the
   dome's round seat with its cheeks level (the nut pocket on the left, seen from the front) and screw it down with the
   two M3 × 12 countersunk screws through the countersinks in its trough (the recesses over them take a 6 mm
   screwdriver).
   **Boss and cover:** pass the wires through the cover's lower middle hole and through the boss's window, and screw
   the cover onto the boss with the four M3 × 8 countersunk screws from the cover's front, its hook at the bottom and
   the boss's tongue at the back, crosswise.
   **Hinge:** push the M4 nylock into the pocket in the yoke's left cheek. Hold the boss's tongue in the yoke's trough
   with an M4 washer on each side of it, tongue face to cheek face, and push the bolt in from the right through, in
   order, a washer and the two disc springs (outer edges together) under its head, the right cheek, a washer, the
   tongue, a washer and the left cheek, into the nut. The wires now run straight from the cover through the boss's
   window and the yoke's slot into the dome, 7 mm below the bolt: check that they move freely when you tilt the cover
   from one stop to the other, with about 2 cm of slack left inside the head. Set the friction now (see "Hinge" below)
   or after the head is on: the bolt's head stays reachable from the right between the head and the dome.
7. **Module speaker lead:** remove the four screws in the corners of the module's back and lift the back off. Unplug
   the built-in speaker from the board's AUDIO socket and cut its lead off at the speaker, keeping the lead and its
   plug. Plug it back into AUDIO and lead it out through the camera slot (beside where the ribbon will go). Put the
   back on again. If the lead is too short to reach 3 cm out of the slot, use a 2-pin MX1.25 lead instead.
8. **Camera:** lay the shell face down on a soft cloth. Turn the camera head so its flex points **up**, toward the top
   of the head, and push it into the pocket in the band from behind, lens first, until the lens ring stops behind the
   lens hole. Two small ribs hold it at the sides. Lay the flex up through the slot and back along the groove under
   the top.
9. **Module:** lay it glass down on the cloth and plug one end of the 5 cm ribbon into its camera port, in the camera
    slot, and close the latch (in the shell, the adapter and the camera flex would lie over the port). Drop the module
    into the shell from behind, glass first, with its USB-C ports and buttons on the **right** (seen from the front):
    the buttons slide down the two grooves. Hold the adapter board about 3 cm behind the module, plug the camera flex
    into its 24-pin socket and the ribbon's free end into its 15-pin socket, and close both latches. Then stick the
    adapter with foam tape flat on the back of the module just below the camera slot, its left edge 15 mm from the
    module's left edge (seen from the front; seen from behind, the right edge). Stick a foam pad on each of the
    cover's four round pads.
10. **Wire up:** splice the speaker pair to the module's speaker lead (solder and heat-shrink, red to the lead's +).
    Connect the power pair to the **5V** and **GND** pins at the end of the module's pin header nearest its USB ports
    (check the labels on the module's back): solder them on, or, if the header is a socket, solder them to two cut-off
    header pins and push those in. Keep everything within 4 mm of the module's back.
11. **Close:** hold the module in the shell with one hand (it falls out of the open back otherwise), hold the head in
    front of the cover, tilted forward a little, and hook the cover's lip into the groove along the inside of the
    head's floor. Swing the head back onto the cover and put the two M3 × 10 pan-head screws in from behind at the top.
    The pads now press the module onto the lip. Snug, not tight: they cut into plastic.

The camera head sits with its flex up, so the firmware turns its picture (`CAMERA_ROTATE_180 1` in `board_cube.h`; set
it to 0 if the picture comes out upside down). `DISPLAY_ROTATION` stays 0. The two small holes in the right side let
you press the module's BOOT and RESET buttons with a pin. Power through the base reaches the board's 5 V rail; the
module's own USB-C port, through the right side, still works for flashing at the same time.

![Cutaway](renders/cutaway.png)

## Hinge

![The hinge cut through the middle at 0°, 15° and 30°: the wires (red) pass under the bolt](renders/hinge_0.png)

![At 15°](renders/hinge_15.png)

![At 30°](renders/hinge_30.png)

The axis is horizontal, along x: 28.4 mm behind the glass's front on the head's centre line, at the joint between the
boss and the dome (in the standing pose at 15°, 27.4 mm behind the screen's centre line on the desk and 66.2 mm above z = 0).

- **Range and stops:** the boss's back is a flat face through the axis; the yoke has two faces cut 15° either side of
  it, like a V lying on its side. Turning the head 15° forward (upright, 0°) or 15° back (30°) brings that flat face
  onto one of them, face to face. The stops are part of the printed parts, so nothing can be over-tightened past them.
- **Friction:** the boss's 24 mm wide tongue (R5 round the axis) sits between the yoke's two cheeks, with a steel washer
  on each side. The M4 bolt clamps the stack; the head turns the tongue between the two washers, and the two faces
  that slip give a torque of 2 · μ · F · r = 2.09 N·mm per newton of clamp F (μ = 0.3 for PLA on steel, which
  pin-on-disc tests put at 0.26 to 0.67: [J. Phys. Conf. Ser. 2542](https://iopscience.iop.org/article/10.1088/1742-6596/2542/1/012003/pdf),
  [Tribology in Industry 2023](https://www.tribology.rs/journals/2023/2023-1/13-1410.pdf); r = 3.48 mm, the friction
  radius of the 4.4 to 9 mm washer face). The bolt's head and the nut both sit on the yoke, so the bolt does not turn
  when the head does and tilting cannot loosen it. Two disc springs under the bolt's head keep the clamp near its
  setting as the plastic settles (a plain stack of PLA would lose most of a 0.02 mm squeeze). This is the classic
  friction hinge, a pivot pin clamped through friction washers with a spring washer to keep the preload
  ([Kapy CAD's friction-hinge guide](https://kapycad.com/en/academy/machines/friction-hinge)); a printed TPU core
  ([MakerWorld](https://makerworld.com/en/models/1621388-friction-hinge-tpu-core)) was not used because TPU creeps
  under a constant clamp and is hard to set to a number.
- **What it must hold:** the head (about 214 g with a 150 g module, printed solid) leans forward of the axis, a torque
  of 39, 37 and 31 N·mm at 0°, 15° and 30°. A 2 N tap on the picture's edge, 36.3 mm from the axis, adds 73 N·mm. So
  the hinge needs 112 N·mm, or 168 N·mm with a margin of 1.5, which is a clamp of 80 N. (The designed tap is 2 N: touch-screen taps
  average 0.5 N, and the hardest gesture measured, a two-finger stretch, 2.05 N; [Asakawa et al. 2017](https://www.sciencedirect.com/science/article/abs/pii/S1050641116301225).)
  At 0° the lower stop takes the head's weight as well.
- **Setting the friction:** turn the bolt with a 2.5 mm hex screwdriver from the right, between the head and the dome, until
  the disc springs are flat (the screwdriver suddenly gets much stiffer), then back it off a quarter turn (0.18 mm). That
  leaves the springs about 0.32 mm compressed, about 100 N of clamp and about 200 N·mm of friction: the head holds at
  any angle, and tilting it takes about 4 N at its top edge. Tilt it with a hand on the dome too (the top edge alone
  pushed that hard would tip the device back). Test at 30° by tapping the top of the picture firmly: if the head
  creeps, tighten a twelfth of a turn (30°); if it is too stiff, loosen as much. Never tighten past flat: the clamp
  then rises fast and the plastic creeps.
- **Wires:** the four wires cross the hinge 7 mm below the axis, straight through openings: the cover's D5 hole, the
  boss's 6 × 22 mm window, the yoke's 6 × 8 mm slot and the dome's D5 hole. No edge slides across them; over the
  whole range the boss stays 1.0 mm or more from the bundle (modelled D3) and the yoke 1.5 mm (1.5, 2.3 and 3.6 mm at
  0°, 15° and 30°), and the bundle only bends about 10° over its 15 mm between the cover and the dome. Use flexible
  (silicone-insulated) stranded wire and leave about 2 cm of slack inside the head.

## Stability

The head hangs in front of the base, so the device's centre of mass sits close to the front of its footprint. These are
estimates from SolidCraft's volumes and centres of mass (`tools/stability.py`): every printed part solid (100% infill,
PETG at 1.27 g/cm³), nothing loose, a 150 g module, the 140 g driver, 7.5 g of hinge hardware, 3 g of gasket and
putty and the 7 g silicone sheet. The device tips about the sheet's edge, taken 1 mm in from the plinth's. The loads: straight down anywhere on
the picture's lower edge (the worst case for tipping forward), and square to the glass anywhere on the picture (a
13 × 13 grid; the upper edge is the worst case for tipping backward). The design target is a 2 N tap anywhere on the
screen with a margin of 1.5, so every case must hold 3 N:

| Screen angle | 0° | 15° | 30° |
|---|---|---|---|
| Head's lower edge above the desk | 25.8 mm | 29.2 mm | 35.5 mm |
| Before (654 g, the previous version on its D74 foot ring): tips forward | 4.43 N | 3.59 N | 3.25 N |
| tips backward | 3.24 N | 4.13 N | 5.98 N |
| slides on rubber feet (μ 0.6) | 3.9 N | 4.8 N | 6.8 N |
| **Now (611 g, solid PETG on the plinth): tips forward** | **5.10 N** | **4.05 N** | **3.62 N** |
| **tips backward** | **3.40 N** | **4.28 N** | **5.95 N** |
| slides on soft silicone (μ 0.95) | 5.7 N | 7.9 N | 14.6 N |
| slides on harder rubber (μ 0.6) | 3.6 N | 4.4 N | 6.4 N |

The lowest tipping forces exceed 3 N in both directions, 3.40 N backward at 0° and 3.62 N forward at 30°. The plinth reaches 7 mm
ahead of the dome's front, toward the head, which moves the forward tipping edge out and holds the forward cases; the
dome's solid back and the plinth's weight hold the backward ones. A push square to the glass never tips it forward at
any angle (it presses the head down and back). Printed in PLA at 95% of solid
(`RHO=1.24 INFILL=0.95 python3 tools/stability.py`) it is 590 g and still holds 3 N everywhere, 3.43 N forward at 30°
and 3.30 N backward at 0°. A silicone sheet, not felt, stops the sliding.

SolidCraft measures the air inside the dome above the baffle, less the dome's own plastic and the foam gasket, as
150.9 cm³ (188.3 cm³ with the whole back hollow). The glued version had 152.9 cm³; the 2.0 cm³ less is the gasket's
1 mm of foam lying on the baffle inside the box (0.5 cm³ of it is under the driver's rim, where the old foam ring lay
but was not modelled). With the driver, its pads and the block that leaves about 0.123 l (0.125 l before), so the
closed box stays tuned near 320 Hz with the FRS 5 X's Vas of about 0.22 l: from Visaton's data, fc 316 Hz and Qtc
1.19 before, 318 Hz and 1.20 now, a shift no one hears; the firmware's `frs5x` profile stays as it is.

## Design numbers

Coordinates: the foot ring's underside (the plinth's top) is z = 0 and the desk z = −5, x is to the right and y to
the back. "Head" numbers have y going back from the glass's front (y = 0) and z up the screen from the module's
centre; the head is tilted back 15° about x and lifted so its lowest edge is 24 mm above z = 0, 29 mm above the desk
(the hinge's middle position; the model's parameter `hinge` turns it −15° to +15° from there about the hinge's
axis).

| What | Value |
|---|---|
| Head | 90.9 × 101.1 mm, 23.4 mm deep, 2 mm walls; R9 upper corners and R5 lower corners seen from the front, R2 on the front edges, R1 round the back |
| Module | 86.5 × 86.5 × 14.5 mm (Waveshare's drawing), 0.2 mm play to the walls; its glass sits on the front lip |
| Screen opening | 83.5 × 83.5 mm with R5 corners, so the lip covers 1.5 mm of glass along the straight edges and more in the corners; the 72.5 mm picture sits inside it with 5.5 mm of black glass round it |
| Camera | SC2336 lens front in the glass plane, 48.65 mm above the module's centre: centred in the 13.9 mm band between the opening and the top. A 1.5 mm skin with a conical hole (D5.5 at the lens, D8.1 at the face); pockets D8.9 for the lens ring, D9.8 for the thread and 10.4 × 10.5 for the holder, which rests on the module's top edge, with two 0.35 mm crush ribs at its sides, in a 16.2 mm wide block open to the back; a 9.2 mm wide, 1.1 mm deep groove from above the holder back under the top for the flex |
| Right side (Waveshare's drawing) | the USB-C hole 9.5 × 14 mm, 15 mm below the centre and 8.3 mm behind the glass front, for the module's USB-C port that flashes and powers it; D1.5 holes for the two microphones (29.75 mm above and 30.75 mm below the centre) and the power LED (8 mm above), 7.2 mm behind the glass; D2.2 holes for BOOT and RESET (23 and 13.5 mm above the centre), with 6 mm grooves, 1.2 mm deep, from the buttons to the back so the module slides in. The second USB-C port (OTG, at the centre) stays covered. |
| Cover | 2.4 mm plate, 0.2 mm play in the back opening, 5 mm behind the module (room for the camera adapter and the wires); an 80 mm lip along its lower edge sits in a 1.1 mm groove in the head's floor that is closed behind it, so the head's lower edge cannot move away from the cover; the cover's lower back edge is raised 1.2 mm (0.9 mm above the groove's back wall) so the head swings shut; two M3 screws into D6.5 bosses in the band, 38 mm either side of the middle; four D6 pads at (±29, ±31) press the module's back through 1 mm foam (0.4 mm squeeze), clear of the module's own screws, its camera slot and its pin header |
| Camera adapter | 32 × 24 × 4 mm on the module's back from x = −28 to 4 and z = 3.5 to 27.5 mm: below the camera slot (x −13.5 to 14.5, z 27.5 to 32.5) and left of the pin header; the camera flex uses about 40 of its 50 mm to reach its top edge |
| Boss | D30 cut to 24 mm wide, on the head's axis: 6.5 mm from the cover's back to the hinge's axis, then a R5 tongue round the axis; four countersunk M3 screws from the cover into it at (±8, ±10); a 6 × 22 mm window through its middle for the wires, bridged by a R4.5 sleeve round the D4.4 bolt hole |
| Yoke | D30, sunk 3.5 mm in the dome's seat, 8.5 mm from its floor to the axis; stop faces 15° either side of the boss's back; a R5.5 trough for the tongue and two 5 mm cheeks (R5.5) with D4.4 bolt holes, 0.9 mm from the tongue each side for a 0.8 mm washer; a 7.1 mm hexagonal pocket 3 mm deep for the nut in the left cheek and a D10 recess 1 mm deep for the washer and disc springs in the right; two countersunk M3 screws through its floor into the dome's pilots at (±7, 0), with D7.2 recesses 4 mm deep over the countersinks through the trough's curved floor, so a D6 screwdriver reaches the heads with 0.6 mm all round; a 6 × 8 mm wire slot 3 to 11 mm below the axis |
| Hinge | M4 bolt along x; 11.5 mm between the head's back and the dome's seat; range 0° to 30° about the 15° middle, stops face to face |
| Dome | D76, a cylinder with a half sphere on top, its top 93.1 mm above z = 0; 2.4 mm walls; the boss's axis meets the sphere square, 15° above its middle; a solid block inside behind the seat gives the yoke's two pilots 10 mm of plastic; a D5 wire hole through the seat, 7 mm below its centre, sealed with putty; its rim at z = 18.9 |
| Solid back | everything inside the dome behind a plane 4.4 mm behind its axis (1.4 mm behind the driver's lugs), from the dome's rim at z = 18.9 up, is printed solid, except a D56 space round the driver (1.75 mm round its basket, so its back can breathe) up to just over the magnet with a 45° roof above it. It presses the gasket onto the baffle like the rim. The dome is 126.8 cm³, its centre of mass 5.0 mm behind its axis and 58.3 mm up (SolidCraft) |
| Speaker box | inside about 0.15 l (150.9 cm³ of air, SolidCraft), about 0.123 l with the driver, the pads and the block in it: a closed box tuned near 320 Hz |
| Box joint | the D76 baffle, 2.4 mm, between the bottom (to z = 16) and the dome (from z = 18.9), on a 1 mm EVA disc of the same outline pressed to 0.5 mm by the dome's rim, its solid back and its four pads; the foam also seals the driver and the six small holes (under the pads and the lugs). Putty seals the two wire holes and the driver's two nuts. Nothing is glued |
| Speaker | FRS 5 X face down on the gasket on the baffle, on the dome's axis |
| Sound chamber | 13.6 mm tall between the 2.4 mm floor and the baffle; a deflector cone D22 × 12 under the driver; 250 holes D2 in four staggered rows round the base, 785 mm² open (about 63% of the driver's cone); the lower three rows leave out 14 holes round the power socket |
| Power | the socket board's underside 4.4 mm above z = 0 on two D4.6 standoffs, its socket face 32.4 mm behind the base's centre; a 14 × 8 mm mouth with R2.5 corners in the back of the grille band takes plugs up to the USB-C maximum of 12.35 × 6.5 mm; the wires go up through a D3.5 hole at the front left of the baffle, clear of the solid back, sealed with putty |
| Foot | the bottom 2 mm is 0.8 mm smaller in radius, as a slim foot ring on the plinth |
| Plinth | part of the bottom: 5 mm thick under the foot ring, round at the back (R41 about the dome's axis), straight at the front 45 mm ahead of the axis (7 mm ahead of the dome), 82 mm wide with R30 corners, R3 round its top edge, R0.6 at the bed. The four screw holes and their D7.2 counterbores, 8.4 mm deep, go through it |
| Fasteners into the base | the bottom's four M3 × 25 go through its spacers, the baffle and the gasket into 10 mm deep D2.5 pilots in pads that stand on the dome's walls, two at the front (45° either side) and two at the sides, 31 mm out and 8 mm ahead of the axis, in front of the driver's lugs and clear of the solid back; heads at z = 3.3, tips at 28.3, 0.6 mm short of the pilots' blind ends, 9.4 mm of thread in the pads |

The module's features are where Waveshare's 2D drawing puts them (`ESP32-P4-WIFI6-Touch-LCD-4B-2D.zip`, DXF and PDF,
from the [module's repository](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-4B/tree/main/hardware/mechanical);
Waveshare publishes no 3D model of the 4B). Dimensions printed on the drawing, positions read from its exact DXF
geometry:

| Feature | Drawing | Model |
|---|---|---|
| Module | 86.5 × 86.5 × 14.5 mm, picture 72.53 mm square and centred (6.985 mm border) | the same |
| USB-C (UART), right side | centre 15.04 mm below the middle, 8.27 mm behind the glass's front, 9.5 × 3.72 mm | hole 9.5 × 14 mm at 15 below, 8.3 behind |
| Second USB-C (OTG), right side | at the middle | covered |
| BOOT and RESET, right side | 23.0 and 13.5 mm above the middle, caps 5.3 × 3.3 mm, 5.55 to 8.85 mm behind the front | D2.2 holes at 23 and 13.5; stand-ins 5.0 mm long in 6 mm grooves (0.3 mm shorter than the caps, which still clear the grooves by 0.35 mm a side) |
| Microphones and LED, right side | D1.0 holes 29.75 above, 30.75 below and 8.0 above the middle, 7.2 behind the front | D1.5 holes at the same places |
| Speaker grille, left side | 11 D1.0 holes, 10 mm either side of the middle | inside the head (the case replaces the speaker) |
| Back | four screws at (±35, ±37); camera slot x −13.5 to 14.5, z 27.5 to 32.5; pin header x 6.2 to 35.7, z 18 to 22.8 | the cover's pads clear all three; the adapter stays below the slot and left of the header |

Every stand-in and opening is within 0.05 mm of the drawing except the buttons (0.3 mm), so the head needed no change.

Checked in SolidCraft, each as an empty intersection:

- the module (86.5 × 86.5 × 14.5 mm with R1 corners and its two buttons standing 0.9 mm proud), a 90° USB-C plug
  (6.5 × 12 mm) in its real USB-C port, and the camera adapter on its back clear the shell, the cover and each other
- the camera head (lens ring, neck, thread and holder from Espressif's drawing) clears the shell except for the two
  crush ribs, which grip the holder by 0.15 mm a side (0.8 mm³ in all, as meant); the camera's 66° view cone clears the
  shell; the flex, up through the slot, back under the top and down behind the module to the adapter, clears the
  shell, the cover, the module and the adapter
- the driver (basket, magnet and lugs) clears the dome, the baffle and the bottom, sits on the gasket, and stays
  1.0 mm from the dome
- the baffle, the gasket (modelled as 1 mm of foam, pressed to 0.5 mm where the dome stands on it) and the dome stack
  without overlap: the baffle touches the bottom part and the gasket, the gasket the dome, and the dome stays 2.9 mm
  above the bottom part
- the plinth keeps its 82 × 86 mm footprint and 5 mm thickness. The R3 top edge leaves a flat area of radius
  38 mm around the dome axis, so the 37.2 mm foot ring still meets it all round. The thickness and overhang
  reports for the perforated base sample only part of its surface. The overhang check skipped seven faces
  on the dome and five on the bottom
- the yoke, with its two screw recesses, has no new thin places (SolidCraft's thickness analysis at 1.55 mm: 136 of
  2017 readings under, before the recesses 183 of 1885, the thinnest at the same edge of the trough)
- the bottom's four screw paths through the plinth are open: a probe the screw's size and one the head's size in each
  counterbore stay whole (168.1 and 263.8 mm³ each), and so does a D3.2 probe through the baffle and the gasket
  (22.5 mm³ each); in each pad a D3 probe over the screw's last 9.4 mm keeps only the D2.5 pilot (45.9 mm³ of 66.1),
  so the plastic round the thread is whole
- the power socket board and a 12.35 × 6.5 mm plug in its socket clear the bottom
- the base's three parts and the head's parts clear each other
- the yoke's pilots in the dome stay 0.75 mm or more inside solid plastic over their full 10 mm (a 0.75 mm sleeve round
  each is 75.8 of 76.6 mm³ inside the dome; the rest is the 0.1 mm that starts in the seat)
- with the hinge at 0°, 15° and 30° (and at 7.5° and 22.5°), every part clears every other, the wire bundle included
  (only the two wire stand-ins overlap each other, 12.6 mm³ at 0°: they model one flexible bundle, so that is the
  wires lying side by side, not a part collision);
  the closest are the boss's tongue and the yoke (0.5 mm at 15°, touching only at the stops), the cover and the yoke
  (1.0 mm), the boss's sleeve and the wires (1.0 mm), the cover and the nut (2.6 mm), the cover and the bolt (2.7 mm),
  the boss and the dome (3.5 mm), the head and the dome (10.0 mm at 0°, 21.1 mm at 15°, 26.2 mm at 30°), the head and
  the base's bottom part (11.5, 23.1 and 34.7 mm) and the camera's view cone and the dome (52.5, 47.1 and 40.3 mm)
- the camera's 66° view cone clears the shell and the base at all three angles
- the head, with the module, the camera and the adapter in it, swung 4° and 8° open about the hook clears the cover,
  the boss and the dome, so it hooks on and swings shut (at 12° its floor would touch the cover's edge by 0.04 mm³)

Three controls do collide, as they should: a view cone 7° wider on each side hits the shell, the module pushed 0.3 mm
forward hits the lip, and the hinge turned 16° either way from the middle drives the boss into the yoke's stops
(26.0 and 25.5 mm³).

Assumptions to confirm on the real parts:

- **Module:** its corners are rounded about R1 and everything on its back stays within 14.5 mm of the glass's front, as
  in Waveshare's drawing; the side features are where the drawing puts them within about 0.5 mm; its back comes off
  with the four corner screws; the 5V and GND pins of its header are free and stand out no more than 4 mm.
- **Speaker lead:** the built-in speaker's lead reaches out of the camera slot beside the ribbon.
- **Camera:** its picture is upside down with its flex pointing up (as on the Orb).
- **Weight:** the stability numbers assume a 150 g module and every part printed at 100% infill in PETG (611 g in
  all): weigh it, and tilt-test the silicone sheet on your desk (μ 0.95 assumed).
- **Hinge:** the friction setting (a quarter turn back from flat) gives a clamp near 100 N only if the springs are
  DIN 2093 series B 8 × 4.2 × 0.3 and μ is near 0.3; with other springs, set it by the tap test alone. Check that the
  wires do not rub on the boss's sleeve after a few dozen tilts.

## Tool access

`tools/tool_access.py` checks that every screw, nut and plug can be reached at its step of the assembly above, with
only the parts fitted by then in place (and, for the last step, at the hinge's three positions): a screwdriver (a
shaft 60 mm long from the head, D4 for M2 and D6 for M3, never thinner than the head, then a D25 handle 80 mm long,
swept over the screw's whole way in) must keep 0.5 mm from the walls of any hole its shaft goes down and must not
touch anything with its handle; the screw itself (head and shank) is swept over its length plus 10 mm before it meets
its thread; flat pliers are a 10.5 × 6 mm nose 35 mm long on a 25 × 15 mm grip; a finger is a D16 probe with a round
end, 60 mm long, and a socket's flip lock is reached with a D5 probe. A countersunk head flush with an open face has
no hole round the driver, so there the shaft need only not cut into the part; where a countersunk head sits at the
bottom of a recess, the shaft's first 0.5 mm stands in the countersink and is held to that rule, and the rest to the
0.5 mm. Every screw is turned with a straight screwdriver; none needs an L-shaped hex key. Smallest clearance of each,
from the latest run (88 checks, none failed):

| Screw, nut or plug | Step | Tool | Smallest clearance |
|---|---|---|---|
| H2 leads on P2 | 10 | D2 probe | 2.95 mm to adapter |
| 2 × M2 × 5, socket board to its standoffs | 2 | D4 screwdriver from above | 1.15 mm (shaft to the board); handle and screw clear |
| 2 × M3 × 10, driver's lugs to the baffle | 3 | screwdriver from below the baffle | 2.40 mm (shaft); handle clear; screw 0.20 mm in its hole |
| 2 × M3 nuts on the driver's lugs | 3 | flat pliers from the side | 0.10 mm to the driver |
| 4 × M3 × 25, bottom to the dome | 5 | screwdriver from below through the plinth | 0.60 mm (shaft in the D7.2 counterbore); handle clear; screw 0.20 mm |
| 2 × M3 × 12 countersunk, yoke to the dome | 6 | screwdriver from the front, into the trough | 0.60 mm (shaft in the D7.2 recess); its tip 0.42 mm from the countersink's rim; handle clear; screw 0.20 mm |
| 4 × M3 × 8 countersunk, cover to the boss | 6 | screwdriver on the cover's front (cover and boss in your hands) | heads flush with the face: the shaft meets the face round the head without cutting in; handle clear; screw 0.20 mm |
| M4 nylock into the yoke's pocket | 6 | finger from the left | 4.20 mm to the dome |
| M4 × 40 hinge bolt | 6 | 2.5 mm hex screwdriver from the right (shaft D7.6, the head's size) | 2.20 mm (shaft to the disc springs); handle 37.4 mm from the cover; bolt 0.10 mm on its way in |
| speaker lead's plug into the module's AUDIO socket | 7 | finger, the module's back off, on the bench | not checked: the module's inside is not modelled |
| ribbon into the module's camera port, and its latch | 9 | finger and D5 probe from behind, module on the bench | nothing within 40 mm |
| camera flex into the adapter's 24-pin socket, and its latch | 9 | finger and D5 probe from behind, adapter held 30 mm behind the module | 34.5 mm to the module |
| ribbon into the adapter's 15-pin socket, and its latch | 9 | as above | 34.5 mm to the module |
| power pair onto the header's 5V and GND pins | 10 | finger from behind | 2.97 mm to the shell |
| 2 × M3 × 10, head to the cover at the top | 11 | screwdriver from behind, at 0°, 15° and 30° | 2.40 mm (shaft); handle 22.1, 12.9 and 5.35 mm from the dome; screw 0.20 mm |
| M4 hinge bolt, friction set with the head on | 11 | 2.5 mm hex screwdriver from the right, at 0°, 15° and 30° | 2.20 mm (shaft); handle 35.2 mm from the shell; bolt 0.10 mm |

What the check changed:

- **Bottom screws:** the D6.6 counterbores in the plinth left a D6 shaft 0.3 mm all round; they are D7.2.
- **Yoke screws:** the trough's curved floor stood over the countersinks' edges, and a D6 shaft cut into the yoke
  (0.55 mm³). Each countersink now has a D7.2 recess, 4 mm deep, through the trough's floor above it (6 mm³ less
  plastic).
- **Assembly order (step 9):** the ribbon went into the module's camera port after the adapter was on the module's
  back in the shell, where a finger met the adapter (85.7 mm³) and the latch probe the camera flex (8.05 mm³). The
  ribbon now goes into the port on the bench, before the module goes into the shell, and the flex and the ribbon into
  the adapter while it is held behind the module.
- **Driver's nuts:** they sit on the lugs outside the box; step 3 now says to hold them with flat pliers from the
  side (0.10 mm from the driver).

The adapter's two sockets are assumed centred on its back face (the 24-pin at the top edge, the 15-pin at the bottom
edge), and the module's camera port under the middle of its camera slot.

Checks: `solidcraft-cli run case/cube/cube.solidcraft.json --save cube.sc`, then
`python3 case/cube/tools/gen_cube.py verify <dir>/` and `solidcraft-cli run <dir>/verify.json --in cube.sc --results`
(the interference at the hinge's three positions, the base's clearances, the screw paths, the air, the thickness and
the overhangs); tool access: `python3 case/cube/tools/tool_access.py write tools.json`,
`solidcraft-cli run tools.json --in cube.sc --results --json-out tools_out.json` and
`python3 case/cube/tools/tool_access.py report tools_out.json`. Exports: `python3 case/cube/tools/gen_cube.py export <dir>/`,
then `solidcraft-cli run <dir>/export.json --in cube.sc` from `case/cube` (the STEP, the three base parts, the shell, its fit sample and
the cover).

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube/tools/render.py -- <mesh_dir> case/cube/renders 45 -5`,
where `<mesh_dir>` holds STLs exported from SolidCraft with `hinge` at −15, 0 and 15 deg (tagged 0, 15 and 30;
`gen_cube.py meshes_0 <dir>/`, `meshes_15` and `meshes_30` write the batches, run on `cube.sc` from `<mesh_dir>`): the
shell (`shell_<t>.stl`), other printed parts and gasket (`case_<t>.stl`), the hinge hardware (`hw_<t>.stl`), the wires (`wires_<t>.stl`), and the same cut at
x = 0, the x ≥ 0 half (`half_shell_<t>.stl`, `half_case_<t>.stl`, `half_hw_<t>.stl`, `half_driver_<t>.stl`); `-5` puts the desk under
the plinth.
Stability and friction numbers: `python3 case/cube/tools/stability.py`.
