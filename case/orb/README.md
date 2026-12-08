# Orb case

The smallest ball round the **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C**: D139 mm, 123.5 mm tall, standing on a flat
floor with the face tilted back 24° so the screen looks up at you. The glass sits flush behind a 1.2 mm lip; the
border of plastic round it is 3.9 mm at the bottom and 9.6 mm at the sides. The top of the face is a 15.9 mm band
with the 1080p camera centred in it, looking straight out along the screen's axis. The 5 cm speaker sits in its own sealed
box behind the board and fires **down**, HomePod-mini style, into a 9 mm chamber with a deflector cone; the sound
leaves through two rows of holes round the back of the base.

It prints as four parts: the **bezel** (the face, the glass seat and the camera band), the **dome** (the rest of the
ball with the floor and the sound chamber), and the **speaker box** with its **lid**. The bezel is held to the dome by
four M3 screws from the back; the box sits on three posts in the floor and is screwed down from below. Nothing is
glued except the box's lid, which must be airtight. Modelled in SolidCraft: the source is `orb.solidcraft.json` (the
full timeline), with `orb.step` for other CAD tools.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back](renders/back.png)

![Base with the sound holes](renders/base.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 4.7 mm of the bezel (the lip and the start of the glass seat), to check the glass. Print this first (about 1 h). | 1 |
| `stl/bezel.stl` | face down on the bed (the STL is already placed that way), no supports | 1 |
| `stl/dome.stl` | open front down (already placed), tree supports | 1 |
| `stl/speaker_box.stl` | open front down (already placed), tree supports | 1 |
| `stl/speaker_lid.stl` | flat face down, posts up (already placed), no supports | 1 |

## Print settings

- PLA or PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 15% gyroid infill. The parts are 207 cm³ in all (bezel 28,
  dome 89, box 60, lid 29), so about 250 g of filament at most. Give the box and lid 4 walls so they stay stiff and
  quiet.
- The bezel stands on its flat face; the camera pocket and the screw holes print upright. No supports.
- The dome and the box close toward their tops like a bowl turned over, and the dome's floor, sound chamber and
  deflector hang over the open side. Use tree supports ("everywhere"); they stand inside the open front and come out
  through it. Keep them out of the screw holes.
- A smooth PEI or glass bed gives the face a glossy finish.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C** | Glass D115 × 6 mm with the PCB (85.5 × 65 mm) behind it, 15 mm deep in total. Not the 4C (D126). Its small speaker isn't used, but keep its lead with the PH2.0 plug. |
| **SC2336 camera module**, the one Espressif ships with its ESP32-P4 kit (Hongjia AS-AG638A32M2-50: 10 × 10 mm head, 8.67 mm deep, 50 mm flex with a 24-pin plug) | 1080p30, 66° diagonal view (60° across, 36° up and down), fixed focus ([datasheet with drawing](https://dl.espressif.com/dl/schematics/camera_datasheet.pdf)). Buy it together with its adapter board. |
| SC2336 adapter board (24-pin camera plug to the 15-pin 1.0 mm camera port, 32 × 24 mm, Espressif's "MIPI_Sub for SC2336") and a 15-pin 1.0 mm ribbon, same-side contacts, about 10 cm | Sold with the module or as "SC2336 camera adapter board ESP32-P4". The board's camera port is on its bottom edge, so the ribbon runs about 8 cm: down behind the board, under it and up into the port. |
| Visaton FRS 5 X, 8 Ω (art. 2235) | 5 cm full-range driver, fs 190 Hz, Vas 0.23 l, 86 dB at 1 W/1 m ([datasheet](https://www.visaton.de/en/products/drivers/fullrange-systems/frs-5-x-8-ohm)). About €12. |
| 90° USB-C cable, **left/right angled** | The plug goes into the board's "USB" port on its bottom edge, 12.4 mm right of the middle as you look at the face (the "UART" port beside it, 26.9 mm right, is for flashing); the cable must leave sideways along that edge, toward the left. |
| 2 × M3 × 10 screws with nuts | Hold the driver's lugs to the floor of the box. |
| 3 × M3 × 16 screws | Hold the box to the three posts in the floor, from below. |
| 4 × M3 × 10 screws (pan or cylinder head) | Hold the bezel to the dome, from the back; they cut their own thread in the bezel. The heads sit 35–50 mm deep: use a screwdriver with a shaft of 55 mm or more. |
| Glue for PLA or PETG | Seals the box's lid. |
| 1 mm craft foam (EVA) | A ring D53 / D46 under the driver, four 5 mm pads on the lid's posts and a 4 × 40 mm strip on the dome's bottom ledge. |
| 1 mm double-sided foam tape | Holds the camera adapter board to the front of the box's lid. |

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the ring from behind and sit flat on the lip,
   with the picture fully inside the opening.
2. **Speaker box:** lay the foam ring round the hole in the box's floor, set the driver on it face down with its lugs
   over the two holes, and screw it down with the two M3 × 10 screws from below, nuts inside. Cut the PH2.0 lead off
   the board's small speaker, pass it through the small hole in the lid and solder it to the driver's tabs (red to
   +). Glue the lid on with a bead all round and seal the lead hole with a drop of glue: the box must be airtight.
3. **Cable:** lay the USB-C cable in the dome first: in through the slot at the back of the floor, along the floor of
   the sound chamber (left of the deflector, seen from the front), through the notch in the chamber's front wall, and
   up to the front, with the plug end hanging out of the open front.
4. **Box into the dome:** slide it in through the open front, back first, until it sits on the three posts in the
   floor, and put the three M3 × 16 screws in from below. Stick a foam pad on each of the lid's four posts and the
   foam strip on the ledge at the bottom of the dome's opening.
5. Stick the camera adapter board with foam tape flat on the front of the lid, centred, its lower edge 40 mm above the
   middle of the glass's place (3 mm above where the board's top edge will be).
6. **Camera:** lay the bezel face down on a soft cloth. Turn the camera head so its flex points **up**, toward the
   top of the ball, and push it into the pocket in the band above the glass seat from behind, lens first, until the
   lens ring stops behind the lens hole. Three small ribs hold it. Lay the flex up through the slot.
7. **Board:** drop it into the bezel from behind, glass first, with its **USB-C ports at the bottom (6 o'clock)**.
   The firmware turns the picture to match (`DISPLAY_ROTATION 180`).
8. **Connect and close:** hold the bezel in front of the dome, plug the camera flex into the adapter, the ribbon from
   the adapter into the board's camera port (it runs down behind the board, under its bottom edge and up into the
   port beside the USB-C sockets), the speaker lead from the lid's hole into the SPK header on the board's left edge
   and the USB-C cable into the board's "USB" port. Put the bezel on the dome and screw it down with the four M3 × 10 screws from the back. The lid's
   posts and the ledge now press the glass onto the lip. Snug, not tight: they cut into plastic.

The camera head sits with its flex up, so the firmware turns its picture (`CAMERA_ROTATE_180 1` in `board_orb.h`).
It looks straight along the screen's axis, which the 24° tilt points up at your face.

![Cutaway](renders/cutaway.png)

## Design numbers

Coordinates: the ball's centre is the origin. "Device" numbers have y going back from the screen (the face is the
plane y = −22) and z up the screen; the standing pose is the device tilted back by 24° about x, with the floor at
z = −54.

| What | Value |
|---|---|
| Ball | D139, 2.4 mm wall; the face is the plane 22 mm in front of the centre (a D131.8 circle with a 0.8 mm round edge) |
| Glass | its centre 6 mm below the face's centre, so the band above it can hold the camera; opening D112 with a 0.4 mm chamfer (the lip covers 1.5 mm of the glass all round), seat D115.6 × 6.6 mm behind a 1.2 mm lip; the 87.6 mm picture sits inside the opening |
| Camera | lens front 1.5 mm behind the face, 64 mm above the glass's centre (centred in the band: about 4 mm of plastic above and below its hole), looking straight out; a conical hole D5.7 at the lens to D7.5 at the face; pockets stepped like the head (D8.9 lens ring, D9.8 thread, 10.4 × 10.4 holder with three 0.35 mm crush ribs, 1 mm of wall above the glass seat); a 9.2 mm slot above the holder for the flex |
| Seam | the plane of the glass seat's back, 14.2 mm in front of the centre: the bezel in front, the dome behind |
| Screws | 4 bosses D9 at 45°, 135°, 200° and 340° round the glass's centre, 61 mm out; D2.5 × 6 pilot holes in the bezel, D3.4 × 5 clearance and a D6.8 counterbore from the back in the dome |
| Glass hold | four D5 posts on the box's lid press the glass's border at 0°, 60°, 120° and 180° (56.5 mm out), and a ledge at the bottom of the dome's opening presses it at 240°–300°; 0.6 mm gap, so 1 mm foam is squeezed by 0.4 mm |
| Speaker box | the ball's inside less 1 mm, behind the plane 1 mm behind the PCB and above the sound chamber, notched round the four screw bosses; 2.4 mm walls; inside about 0.45 l (0.42 l with the driver in it): a closed box tuned near 235 Hz (the old 0.16 l box: 300 Hz). Its front wall is the lid |
| Speaker | FRS 5 X face down on the box's floor, its axis 22 mm behind the centre (standing pose) |
| Sound chamber | 9 mm tall between the dome's 2.4 mm floor and the box's floor, closed toward the front by a wall with a cable notch; a deflector cone D18 × 8.5 under the driver; 89 holes D3.4 in two rows (45 and 44) round the back 220° of the base, 808 mm² open (65% of the driver's cone) |
| Floor | flat at 54 mm below the centre, D87.5; three posts D10 with M3 holes counterbored from below; a cable slot 8 × 6.5 mm at the back |
| Board | Waveshare's 3D model, turned USB-C down: PCB 85.5 × 65 × 1.6 mm, its front 7.5 mm behind the glass's front, from 28 mm below the glass's centre to 37 mm above (not centred), R8 notches at its two top corners; a 2 mm clear back plate 15.1 mm behind the glass's front. Bottom edge: "USB" port 12.4 mm and "UART" port 26.9 mm right of the middle (seen from the front), the camera port from 14.7 mm left to 6.7 mm right. Left edge: the SPK header, 16.7 to 24.6 mm above the glass's centre, its plug going in from the left; the USB-A port 10 to 22 mm below. Right edge: BOOT and RESET |
| Microphones | 2 × 5 holes D1.2 in the top, above the board's two mics (25.7 mm left and 24.1 mm right of the middle, seen from the front, 35.5 mm above the glass's centre), in front of the box |
| Speaker lead | through a D3 hole in the lid 20 mm left of the middle, near the board's SPK header (about 3 cm away) |

Checked in SolidCraft, each as an empty intersection:

- the glass, the PCB envelope (85.5 × 65 × 9.5 mm with the board's corner notches, its USB-A port, buttons and UART
  mouth) and the USB plug clear the bezel, the dome, the box and its lid
- Waveshare's own 3D model of the board (all 1,166 bodies: glass, PCB, parts, back plate), placed where the bezel
  holds it, clears the bezel, the dome, the box, the lid, the camera head, the adapter, the ribbon and the speaker
  plug; the glass lies on the lip (no overlap), and only the USB plug stand-in touches its socket's mouth
- the camera head (lens ring, neck, thread and holder from Espressif's drawing) clears the bezel and the dome except
  for the three crush ribs, which grip the holder by 0.15 mm a side (0.54 mm³ in all, as meant)
- the camera's 66° view cone clears the bezel
- the camera adapter board on the lid clears the bezel, the dome and the PCB; the ribbon's path (behind the board,
  under its bottom edge, into the camera port) and the speaker lead's plug clear everything
- the driver (basket, magnet and lugs) clears the box, the lid and the dome; the box clears the dome
- the box clears the dome 10, 25 and 45 mm further forward on its way in

Three controls do collide with the bezel, as they should: a glass 0.7 mm larger in radius, a camera holder 0.6 mm
wider, and a view cone 7° wider on each side.

Board positions come from Waveshare's 3D model and drawing for the ESP32-P4-WIFI6-Touch-LCD-XC (3.4C), except the
two microphones, which the model leaves out: their ports were scaled off Waveshare's board photo (±0.3 mm).

Assumptions to confirm on the real parts: the two mic ports sit 1.5 mm below the board's top edge, 25.7 mm left and
24.1 mm right of the middle (measure them from the board's left edge: 17.1 and 66.9 mm, seen from the front); the
ribbon has room behind the board (1.4 mm between the board's back plate and the lid); the speaker lead reaches from
the lid's hole to the SPK header (about 3 cm); the lens's entrance pupil sits about 2 mm behind its front.

Checks: `python3 case/orb/tools/checks.py checks.json [ESP32-P4-WIFI6-TOUCH-LCD-3_4C.stp]`, then
`solidcraft-cli run case/orb/orb.solidcraft.json --save orb.sc` and
`solidcraft-cli run checks.json --in orb.sc --results --json-out checks_out.json` (the first check, the box on its way
in and, given Waveshare's STEP from its Resources page, the real board against the case).

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb/tools/render.py -- <assembly.stl> case/orb/renders [<half.stl> <driver_half.stl>]`
(export Bezel and Dome together from SolidCraft as the assembly STL; Bezel, Dome, box and lid cut at x = 0, the
x ≥ 0 half, as the half; the driver stand-in cut the same way).
