# Orb case

The smallest ball round the **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C**: D139 mm, 123.5 mm tall, standing on a flat
floor with the face tilted back 24° so the screen looks up at you. The glass sits flush behind a 1.2 mm lip; the
border of plastic round it is 3.9 mm at the bottom and 9.6 mm at the sides. The top of the face is a 15.9 mm band
with the 1080p camera centred in it, looking straight out along the screen's axis. The 5 cm speaker sits in its own sealed
box behind the board and fires **down**, HomePod-mini style, into a 9 mm chamber with a deflector cone; the sound
leaves through two rows of holes round the back of the base.

It prints as five parts: the **bezel** (the face, the glass seat and the camera band), the **dome** (the rest of the
ball with the floor and the sound chamber), the **speaker box** with its **lid**, and a small **clamp ring** that holds
the speaker's two nuts. The bezel is held to the dome by four M3 screws from the back; the box sits on three posts in
the floor and is screwed down from below. Nothing is glued: the box's lid is screwed onto a foam gasket and the
speaker's lead is sealed with putty, so the box is airtight and can still be opened to change the driver. Modelled in SolidCraft: the source is `orb.solidcraft.json` (the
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
| `stl/driver_clamp.stl` | flat, nut pockets up (already placed), no supports | 1 |

## Print settings

- PLA or PETG, matte black for the bezel and graphite for the rest, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 15% gyroid infill. The parts are 210 cm³ in all (bezel 28,
  dome 89, box 61, lid 29, clamp ring 2), so about 250 g of filament at most. Give the box and lid 4 walls so they stay stiff and
  quiet.
- The bezel stands on its flat face; the camera pocket and the screw holes print upright. No supports.
- The dome and the box close toward their tops like a bowl turned over, and the dome's floor, sound chamber and
  deflector hang over the open side. Use tree supports ("everywhere"); they stand inside the open front and come out
  through it. Keep them out of the screw holes. The box's six lid bosses rise straight from its rim on the bed and need
  no support.
- A smooth PEI or glass bed gives the face a glossy finish.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C** (SKU 31523) | Glass D115 × 6 mm with the PCB (85.5 × 65 mm) behind it, 15 mm deep in total. Not the 4C (D126). Its small speaker isn't used, but keep its lead with the PH2.0 plug. |
| **SC2336 camera module**, the [optional ESP32-P4 kit camera](../../docs/hardware.md#cameras) (Hongjia AS-AG638A32M2-50: 10 × 10 mm head, 8.67 mm deep, 50 mm flex with a 24-pin plug) | 1080p30, 66° diagonal view (60° across, 36° up and down), fixed focus ([datasheet with drawing](https://dl.espressif.com/dl/schematics/camera_datasheet.pdf)). Buy it together with its adapter board. |
| SC2336 adapter board (24-pin camera plug to the 15-pin 1.0 mm camera port, 32 × 24 mm, Espressif's "MIPI_Sub for SC2336") and a 15-pin 1.0 mm ribbon, same-side contacts, about 10 cm | Sold with the module or as "SC2336 camera adapter board ESP32-P4". The board's camera port is on its bottom edge, so the ribbon runs about 8 cm: down behind the board, under it and up into the port. |
| Visaton FRS 5 X, 8 Ω (art. 2235) | 5 cm full-range driver, fs 190 Hz, Vas 0.23 l, 86 dB at 1 W/1 m ([datasheet](https://www.visaton.de/en/products/drivers/fullrange-systems/frs-5-x-8-ohm)). About €12. |
| 90° USB-C cable, **left/right angled** | The plug goes into the board's "USB" port on its bottom edge, 12.4 mm right of the middle as you look at the face (the "UART" port beside it, 26.9 mm right, is for flashing); the cable must leave sideways along that edge, toward the left. |
| 2 × M3 × 10 screws with nuts | Hold the driver's lugs to the floor of the box, from below; the nuts sit in the clamp ring's pockets. |
| 3 × M3 × 16 screws | Hold the box to the three posts in the floor, from below. |
| 6 × M3 × 10 pan-head screws (ISO 7045 / DIN 7985, head at most D6) | Hold the lid on the box, from the front; they cut their own thread in six bosses inside the box's rim. |
| 4 × M3 × 12 screws (pan or cylinder head, at most D5.6) | Hold the bezel to the dome, from the back; they cut their own thread in the bezel. The heads sit 36–48 mm deep at the end of D7.2 tunnels: use a screwdriver with a shaft of 55 mm or more and at most 6 mm thick. |
| 1 mm craft foam (EVA) | A ring D53 / D46 under the driver, the lid's gasket, four 5 mm pads on the lid's posts and a 4 × 40 mm strip on the dome's bottom ledge. For the gasket, lay the box on the foam rim down and trace its outside; cut along that line and along a second one 5 mm inside it, leave a tab over each of the six screw bosses, and poke the six screw holes through. |
| Non-hardening putty (plumber's putty or Bostik Blu Tack) | Seals the speaker's lead in the lid's hole. It does not set, so the lid comes off again. |
| 1 mm double-sided foam tape | Holds the camera adapter board to the front of the box's lid. |

## Optional Thread radio

The optional headerless ESP32-H2-Zero sits on the raised land on the outside of the speaker lid.
The shallow wiring pockets are blind. Keep the seal and lid screws intact. Fit the lid first and attach the
radio through the open front with a 10 × 12 × 1 mm removable foam pad. Put the components toward the screen,
USB end down and antenna up. Remove the radio before undoing the screw under it.

Use flat, insulated J8 contacts. The model leaves only 0.15 mm between the UART contacts and camera ribbon.
The radio clears the dome by 0.65 mm and the display PCB by 0.68 mm.
Check the actual solder joints and ribbon before closing. Do not force the bezel down.

![Thread radio on the speaker lid, with the camera ribbon and J8 leads](renders/radio.png)

See [wiring and setup](../../docs/hub.md) before assembly. These are CAD clearances. The fit and antenna range still need a physical test.

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the ring from behind and sit flat on the lip,
   with the picture fully inside the opening.
2. **Speaker box:** press the two M3 nuts into the pockets of the clamp ring. Lay the foam ring round the hole in the
   box's floor, set the driver on it face down with its lugs over the two holes, slide the clamp ring (open side
   back, pockets up) round the driver's basket onto its lugs, and screw it down with the two M3 × 10 screws from
   below the box's floor into the nuts. Cut the PH2.0 lead off the board's small speaker, keeping at least 5 cm, pass
   it through the small hole in the lid and solder it to the driver's tabs (red to +). Lay the foam gasket on the
   box's rim, its tabs on the six bosses, set the lid on it and screw it down with the six M3 × 10 screws from the
   front, crosswise and evenly, until the foam is about half compressed (the lid then stands about 0.5 mm off the
   rim all round). Press a pea of putty into the lead hole round the lead, from the front: the box must be airtight.
   To open it again, take out the six screws; the gasket can be used again.
3. **Cable:** lay the USB-C cable in the dome first: in through the slot at the back of the floor, along the floor of
   the sound chamber (left of the deflector, seen from the front), through the notch in the chamber's front wall, and
   up to the front, with the plug end hanging out of the open front.
4. **Box into the dome:** slide it in through the open front, back first, until it sits on the three posts in the
   floor, and put the three M3 × 16 screws in from below. Stick a foam pad on each of the lid's four posts and the
   foam strip on the ledge at the bottom of the dome's opening.
5. **Adapter:** stick the camera adapter board with foam tape flat on the front of the lid, centred, its lower edge
   40 mm above the middle of the glass's place (3 mm above where the board's top edge will be). Plug the ribbon into
   its 15-pin socket now, while nothing is in front of it, and let the ribbon hang down.
6. **Camera and board:** lay the bezel face down on a soft cloth. Turn the camera head so its flex points **up**,
   toward the top of the ball, and push it into the pocket in the band above the glass seat from behind, lens first,
   until the lens ring stops behind the lens hole. Three small ribs hold it. Lay the flex up through the slot. Drop
   the board into the bezel from behind, glass first, with its **USB-C ports at the bottom (6 o'clock)**. The firmware
   turns the picture to match (`DISPLAY_ROTATION 180`).
7. **Camera flex:** hold the bezel above the dome's open front, swung up and over about its top edge (face up, its
   top edge at the top of the dome's opening, the camera next to the adapter), and plug the camera flex into the
   adapter's 24-pin socket.
8. **Board's plugs:** swing the bezel down and hold it upright about 2.5 cm in front of the dome. From below, push the
   ribbon into the board's camera port (on its bottom edge, left of the USB-C sockets) and close its latch; push the
   USB-C cable's plug up into the board's "USB" port; from the left, push the speaker lead's plug into the SPK header
   on the board's left edge.
9. **Close:** put the bezel on the dome, folding the ribbon behind the board, and screw it down with the four
   M3 × 12 screws from the back, through the four holes in the dome. The lid's posts and the ledge now press the glass
   onto the lip. Snug, not tight: they cut into plastic.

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
| Screws | 4 bosses D9.5 at 45°, 135°, 200° and 340° round the glass's centre, 61 mm out; D2.5 × 6 pilot holes in the bezel, D3.4 clearance and a D7.2 counterbore from the back in the dome, the heads' seat 7.5 mm in front of the ball's centre |
| Glass hold | four D5 posts on the box's lid press the glass's border at 0°, 60°, 120° and 180° (56.5 mm out), and a ledge at the bottom of the dome's opening presses it at 240°–300°; 0.6 mm gap, so 1 mm foam is squeezed by 0.4 mm |
| Speaker box | the ball's inside less 1 mm, behind the plane 1 mm behind the PCB and above the sound chamber, notched round the four screw bosses; 2.4 mm walls; inside about 0.45 l (0.42 l with the driver in it): a closed box tuned near 235 Hz (the old 0.16 l box: 300 Hz). Its front wall is the lid |
| Lid joint | the box's rim stops 0.5 mm behind the lid, for a 1 mm foam gasket squeezed to 0.5 mm; six M3 × 10 from the front through D3.4 holes in the lid into D7 bosses inside the rim, with blind D2.5 pilots 8.5 mm deep (7 mm of thread; 1 mm of plastic round and beyond each pilot): four 61 mm out from the ball's centre at 0°, 60°, 120° and 180° (0° to the right seen from the front), two at the floor 30 mm either side of the middle and 41 mm below the centre. The lid and its posts stay where they were, so the glass is held as before |
| Speaker | FRS 5 X face down on its foam ring (squeezed to 0.6 mm) on the box's floor, its axis 22 mm behind the centre (standing pose), with a D54 recess at the back for the D52.5 basket (0.75 mm radial clearance, at least 1.6 mm of wall); a clamp ring 4 mm thick round the front of its basket lies on its two lugs and holds their nuts in hexagonal pockets |
| Sound chamber | 9 mm tall between the dome's 2.4 mm floor and the box's floor, closed toward the front by a wall with a cable notch; a deflector cone D18 × 8.5 under the driver; 89 holes D3.4 in two rows (45 and 44) round the back 220° of the base, 808 mm² open (65% of the driver's cone) |
| Floor | flat at 54 mm below the centre, D87.5; three posts D10 with M3 holes, D7.2 counterbores from below; a cable slot 8 × 6.5 mm at the back |
| Board | Waveshare's 3D model, turned USB-C down: PCB 85.5 × 65 × 1.6 mm, its front 7.5 mm behind the glass's front, from 28 mm below the glass's centre to 37 mm above (not centred), R8 notches at its two top corners; a 2 mm clear back plate 15.1 mm behind the glass's front. Bottom edge: "USB" port 12.4 mm and "UART" port 26.9 mm right of the middle (seen from the front), the camera port from 14.7 mm left to 6.7 mm right. Left edge: the SPK header, 16.7 to 24.6 mm above the glass's centre, its plug going in from the left; the USB-A port 10 to 22 mm below. Right edge: BOOT and RESET |
| Microphones | 2 × 5 holes D1.2 in the top, above the board's two mics (25.7 mm left and 24.1 mm right of the middle, seen from the front, 35.5 mm above the glass's centre), in front of the box |
| Speaker lead | through a D3 hole in the lid 20 mm left of the middle, near the board's SPK header (about 3 cm away), sealed with putty |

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
- the driver on its foam ring clears the box by 0.60 mm at the seat and the lid by 0.83 mm. The basket
  has 0.75 mm radial clearance at the rear recess. The clamp ring and both nuts clear the box, and the
  driver and box clear the dome
- the box clears the dome 10, 25 and 45 mm further forward on its way in, with its lid and gasket
- the lid's six screw heads (D5.6 × 2.4 stand-ins; an ISO 7045 head is at most D6) clear the bezel, the dome, the glass,
  the PCB, the USB plug, the adapter, the ribbon and the speaker plug by 2.9 mm or more; the six bosses clear the
  driver, the clamp ring and the nuts, and stay inside the box's outside (2.0 mm from the dome); a sleeve 1 mm round
  and beyond each pilot lies wholly in plastic, so the pilots are blind
- the gasket stand-in (the rim's outline 0.5 mm thick, with the six tabs) touches only the box and the lid,
  with 0.013 mm³ of overlap between the compressed foam and the box. SolidCraft could not resolve the
  exact contact between the foam and the lid. Moving the lid forward by 0.05 and 0.10 mm gave
  clearances of 0.0499 and 0.0999 mm

Three controls do collide with the bezel, as they should: a glass 0.7 mm larger in radius, a camera holder 0.6 mm
wider, and a view cone 7° wider on each side.

## Tool access

`tools/tool_access.py` checks that every screw, nut and plug can be reached at its step of the assembly above, with
only the parts fitted by then in place: a screwdriver (a D6 shaft 60 mm long from the head, then a D25 handle 80 mm
long, swept over the screw's whole way in) must keep 0.5 mm from every part with its shaft and must not touch with its
handle; the screw itself (head and shank) is swept over its length plus 10 mm before it meets its thread; a finger is
a D16 probe with a round end, 60 mm long, and a socket's flip lock is reached with a D5 probe. Smallest clearance of
each, from the latest run (57 checks, none failed):

| Screw, nut or plug | Step | Tool | Smallest clearance |
|---|---|---|---|
| H2 UART and power contacts on J8 | 6 | finger | 0.90 and 1.25 mm to PCB |
| 2 lug nuts, into the clamp ring's pockets | 2 | finger, from above (ring in hand) | 0.49 mm to the ring |
| 2 × M3 × 10, driver's lugs | 2 | screwdriver from below the box's floor | 2.40 mm (shaft), handle clear; screw 0.20 mm in its hole |
| 6 × M3 × 10, lid to the box | 2 | screwdriver from the front, box on the bench | 2.00 mm (shaft to the lid's posts at the sides); handle clear; screw 0.20 mm in its hole |
| 3 × M3 × 16, box to the posts | 4 | screwdriver from below the dome's floor | 0.60 mm (shaft in the D7.2 counterbore); screw 0.20 mm |
| ribbon into the adapter's 15-pin socket, and its latch | 5 | finger and D5 probe, from the front | 4.10 mm to the lid |
| camera flex into the adapter's 24-pin socket, and its latch | 7 | finger and D5 probe, from the front, bezel swung up | 1.83 mm to the dome (finger), 4.10 mm (probe) |
| ribbon into the board's camera port, and its latch | 8 | finger and D5 probe, from below, bezel 25 mm in front | 0.20 mm (finger) and 1.20 mm (probe) to the bezel |
| speaker lead's plug into the SPK header | 8 | finger, from the left | 0.20 mm to the bezel |
| USB-C plug into the board | 8 | finger, from below | 0.20 mm to the bezel |
| 4 × M3 × 12, bezel to the dome | 9 | screwdriver from the back through the dome | 0.60 mm (shaft in the D7.2 tunnel); handle 1.12 mm (top two) and 5.30 mm (bottom two) from the dome; screw 0.20 mm |

What the check changed:

- **Driver's nuts:** they sat on the lugs inside the box, 0.6 mm from the driver's basket and under the box's closed
  top: no socket, pliers or spanner reaches them, so they had to be held by a fingertip. They now sit in a printed
  clamp ring (`driver_clamp.stl`) that slides round the basket onto the lugs, and the screws go in from below.
- **Bezel screws:** the D6.8 tunnels left a D6 shaft 0.4 mm all round, and the top two screws' handle cut into the
  dome's back (0.1 mm³). The tunnels are D7.2, the bosses D9.5, the heads' seat 1.7 mm further back, and the
  screws M3 × 12 instead of M3 × 10 (5.3 mm of thread in the bezel, was 5.0).
- **Box screws:** the D6.6 counterbores under the floor (0.3 mm round the shaft) are D7.2.
- **Assembly order:** the camera flex was plugged into the adapter on the lid with the bezel held in front: its 50 mm
  flex keeps the bezel within about 3 cm, where no finger reaches the adapter's socket. The ribbon now goes into the
  adapter before the bezel comes (step 5), the flex with the bezel swung up over the dome (step 7), the board's three
  plugs with the bezel upright 25 mm in front (step 8).
- The driver stand-in now sits on its squeezed foam ring and its lugs have their holes; it had overlapped the box's
  back wall by 0.24 mm³.

Board positions come from Waveshare's 3D model and drawing for the ESP32-P4-WIFI6-Touch-LCD-XC (3.4C), except the
two microphones, which the model leaves out: their ports were scaled off Waveshare's board photo (±0.3 mm).

Assumptions to confirm on the real parts: the two mic ports sit 1.5 mm below the board's top edge, 25.7 mm left and
24.1 mm right of the middle (measure them from the board's left edge: 17.1 and 66.9 mm, seen from the front); the
ribbon has room behind the board (1.4 mm between the board's back plate and the lid); the speaker lead reaches from
the lid's hole to the SPK header with the bezel 25 mm in front (about 4.5 cm; 3 cm when closed); the camera flex
(50 mm) reaches the adapter with the bezel swung up (about 2 cm) and 25 mm in front (about 4 cm); the ribbon
(10 cm) reaches the camera port with the bezel 25 mm in front (about 7.5 cm); the adapter's two sockets sit centred
on its front face, the 15-pin at its lower edge and the 24-pin at its upper edge; the lens's entrance pupil sits
about 2 mm behind its front.

Checks: `python3 case/orb/tools/checks.py checks.json [ESP32-P4-WIFI6-TOUCH-LCD-3_4C.stp]`, then
`solidcraft-cli run case/orb/orb.solidcraft.json --save orb.sc` and
`solidcraft-cli run checks.json --in orb.sc --results --json-out checks_out.json` (the first check, the box on its way
in and, given Waveshare's STEP from its Resources page, the real board against the case); tool access:
`python3 case/orb/tools/tool_access.py write tools.json`,
`solidcraft-cli run tools.json --in orb.sc --results --json-out tools_out.json` and
`python3 case/orb/tools/tool_access.py report tools_out.json`.

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb/tools/render.py -- <assembly.stl> case/orb/renders [<half.stl> <driver_half.stl>]`
(export Bezel and Dome together from SolidCraft as the assembly STL; Bezel, Dome, box and lid cut at x = 0, the
x ≥ 0 half, as the half; the driver stand-in cut the same way).

For the radio view, export these additional STLs in the same pose and directory. Use `seat` (BoxLid),
`ribbon` (Ribbon and Adapter), `pins` (RadioPins and RadioPower), `radio` (Radio), `chip` (RadioParts),
`socket` (RadioUSB) and `antenna` (RadioAntenna). The STEP file contains the case parts only.
