# Cube Mini case

The smallest OpenHomeHub device: one black wedge, 44.2 mm wide, 69.2 mm deep and 55.8 mm tall. Its front face is the
screen, a **Waveshare 1.54inch Touch LCD Module** (240 × 240, 40.2 mm glass), leaning back 15°. The camera, Seeed's
OV5640 on a long flex, sits centred above the glass. The roof falls 13° to a round back; a **Waveshare ESP32-S3-CAM**
board hangs under it, microphone side up, with two short holes through the roof to its microphones and its own
USB-C socket behind an opening in the back. A **Visaton BF 32** fires down behind the screen from a closed box; the
sound leaves through six holes low in each side and four in the back.

It stands on its own floor. There is no plate, no neck and no plinth, nothing is loose, and nothing is glued: a pea of
non-hardening putty seals the speaker's lead where it passes through the lid, so the box can be opened again. The back
wall is 6 mm of solid plastic and the floor 3.4 mm, and that printed weight keeps it where it is when the screen is
tapped. Parts, connections and pins are in [`firmware/openhomehub/MINIS.md`](../../firmware/openhomehub/MINIS.md).

It prints as five parts:

- the **bezel**: the face with the window, the glass pocket and the camera pocket, and the front 13.5 mm of the
  side walls;
- the **plate** that holds the display in the bezel;
- the **body**: the floor, the walls, the sound chamber and the speaker's box;
- the **cap**: the roof, which carries the board;
- the **lid** of the speaker's box.

Cap and bezel are screwed together on the bench into one hood with the display, the camera, the board and both cables
in it. The hood is pressed onto the body from above and held by crush ribs, so the body can print upright with an open
top. Fifteen M2 screws in all.

Modelled in SolidCraft. The source is `cube-mini.solidcraft.json` (the full timeline), with `cube-mini.step` for other
CAD tools. `tools/gen_cube_mini.py` writes the command script the timeline was built from.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Side: the face at 15°, the roof falling 13° to the round back](renders/side.png)

![Back, with the USB-C opening and the microphone holes](renders/back.png)

![Low from behind: the sound holes](renders/base.png)

![Cut through the middle: display, camera, board, speaker box, the two cables in orange](renders/cutaway.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | The front 5 mm of the bezel, to check the glass in its pocket. Print this first. | 1 |
| `stl/bezel.stl` | Face down on the bed (already placed), no supports. | 1 |
| `stl/plate.stl` | Flat (already placed), no supports. | 1 |
| `stl/body.stl` | Upright on its floor (already placed), no supports. | 1 |
| `stl/cap.stl` | Standing on its front end (already placed), with a 5 mm brim and supports from the bed under its back end. | 1 |
| `stl/lid.stl` | Flat (already placed), no supports. | 1 |

## Print settings

- Black PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, **100% infill** (the printed weight is what keeps it standing;
  see Stability). Bambu Studio refuses 100% sparse infill; set 99%. Solid, the five parts are 50.9 cm³: bezel 8.2,
  plate 3.5, body 30.9, cap 5.2 and lid 3.1. That is 65 g of PETG at 1.27 g/cm³.
- On a Bambu P2S (256 × 256 mm bed) all parts fit one plate; the tallest is the body at 48 mm.
- **Bezel:** stands on its face; the walls, the camera block and the two blocks with their shelves for the hood
  screws grow up from it. SolidCraft's overhang report: 164 mm² past 45°: 145 the 1.2 mm rounding of the face's edge
  on the bed, 10 the 1.3 mm ledges where the shelves reach inward past their blocks, 9 the two lying D1.6 pilots.
- **Body:** stands on its floor. The four 0.6 mm grooves for the silicone strips are 4.6 mm bridges on the bed, the
  baffle bridges between eight fins and the deflector (three fields of about 200 mm²), and the
  box's roof falls at 45° from the hatch on three sides. Overhang report: 1559 mm², of which 653 are the grooves and
  610 the baffle.
- **Cap:** stands on the end that meets the bezel, so the roof prints as a wall and keeps a clean surface; it touches
  the bed on 95 mm² only, hence the brim. Its round back end is the top of the print and closes over a 3 mm deep,
  40 mm wide strip: that strip needs supports from the bed (tree supports, build plate only). Overhang report:
  189 mm² on 24 faces (the back end and the undersides of the tabs and the four lips). The stems and feet of the two
  tabs stand on the bed with the cap's front end.
- **Plate and lid:** flat plates; the lid's three holes and the plate's four countersinks open upward.

## Parts

Prices and shops are in [MINIS.md](../../firmware/openhomehub/MINIS.md#parts-per-mini).

| Part | In the case |
|---|---|
| Waveshare **ESP32-S3-CAM** board | Under the roof, microphone side up, USB-C toward the back. 37 × 37 mm, 10.4 mm thick with its parts. |
| Waveshare **1.54inch Touch LCD Module** (SKU 34370) | In the bezel, **upside down**: its 18-pin connector at the top, so the flat cable leaves upward. The firmware turns the picture (`DISPLAY_ROTATION 180` in `board_cube_mini.h`). Glass 40.2 × 40.2 × 0.7 mm, four M2 standoffs on 26 × 28.5 mm. |
| Seeed **OV5640 camera** with the long flex (114993115) | Head 8.5 × 8.5 × 5.4 mm in a pocket above the glass, held by four crush ribs; lens axis 5.9 mm above the glass's top edge. |
| Visaton **BF 32**, 8 Ω | Face down on the baffle, four M2 × 6 screws. Its lead is the one cut off the small speaker that comes with the board: 66 mm from the plug to the lugs in the model. |
| 4 × M2 × 5 countersunk | Plate to the display's standoffs. |
| 8 × M2 × 6 pan head | Speaker (4), board to the cap (2), cap to the bezel (2). They cut their own thread in D1.6 pilots. |
| 2 × M2 × 8 pan head, 1 × M2 × 8 countersunk | Lid; the countersunk one at the back, under the USB-C plug. |
| Non-hardening putty (plumber's putty or Blu Tack) | A pea round the speaker's lead in the lid's hole, so the box stays closed. It does not set, so the lead can be pulled out again. |
| 1 mm craft foam (EVA) | A 32 × 32 mm square with a D30 hole under the speaker's flange; a frame round the hatch under the lid, 2 mm wide. |
| 2 mm soft foam | Two rings D6.6 with a D4.8 hole, round the microphones. |
| 6 mm soft foam | A 15 × 15 mm piece on the speaker's magnet; the lid presses it to 4.5 mm. |
| 1 mm self-adhesive **soft silicone** sheet | Four strips 4 mm wide in the grooves under the floor: two of 46 mm along the sides, one of 30 mm at the front and one of 18 mm at the back. They stand 0.4 mm proud. Soft silicone (μ about 0.95 on dry wood) holds the wedge to 1.56 N of tap; harder rubber (μ 0.6) to 0.88 N, bare PETG to 0.47 N. |

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the pocket from behind and lie flat on the
   1.6 mm skin.
2. **Camera first:** before anything is powered, do the two multimeter measurements on the camera's flex that
   [MINIS.md, The camera](../../firmware/openhomehub/MINIS.md#the-camera) describes: contact 23 against contacts 2,
   4, 10, 11, 15 and 24, and contact 24 against contacts 4, 10 and 11. There must be no connection in either; if
   there is, MINIS.md says which 0 Ω resistor on the board to remove.
3. **Bezel:** lay the display into the pocket from behind, connector at the camera's end, and plug the flat cable
   into its connector (the cable's other end stays free). Put the plate on the four standoffs and fasten it with the
   four countersunk M2 × 5; two crush ribs on each side hold it in the bezel.
4. **Board, in the hand:** stick the two foam rings round the microphones. Plug the camera's flex into the camera
   socket (the camera's head still loose on it) and fold the spare length once back and once forth over the card
   slot; plug the flat cable from the bezel into the display socket. Hold the board under the roof, microphone side
   to the roof, USB-C at the open back, and fasten it to the two square bosses with two M2 × 6 from below.
5. **Hood:** press the camera's head into its pocket in the bezel, lens forward, flex up. Slide the cap forward along
   the roof's slope into the bezel until its two tabs lie against the bezel's back, their feet under the shelves on
   the bezel's two blocks; the board's front corners then rest on those blocks. Two M2 × 6 from below, up through
   the feet into the shelves: the screwdriver reaches them through the hood's open underside, behind the plate.
6. **Body:** push the speaker's lead, plug first, up through the D1.8 hole in the lid (left of the middle) and solder
   its two wires to the BF 32's lugs ([MINIS.md, Connections](../../firmware/openhomehub/MINIS.md#connections)). Lay
   the foam square round the hole in the baffle and screw the speaker down on it, lugs up, with four M2 × 6. Stick
   the 6 mm foam on the magnet and the foam frame round the hatch, and close the lid with its three M2 × 8. Draw the
   lead up through the hole until about 12 mm is left under the lid, running short to the lugs, and press a pea of
   putty into the hole round it from above.
7. **Close:** lay the flat cable's spare length as a flat stack on the lid (five layers of 27 mm). Hold the hood
   about 30 mm above the body, plug the speaker's lead into the board from the left, and press the hood straight
   down onto the body until the seams close; the lead lies in a loop on the lid. The floor's tongue and the cap's
   lips have crush ribs that hold it.
8. Stick the four silicone strips into their grooves. Plug the USB-C cable in through the back.

To open it again, pull the hood straight up.

## Design numbers

| | |
|---|---|
| Outside | 44.2 × 69.2 × 55.8 mm. Face leaning back 15°, 58.0 mm long on its slope; roof falling 13°; R12 at the back corners, R4 along the roof's edges and round the back, R1.2 round the face. Side walls 1.8 mm, roof 2.0 mm, back wall 6.0 mm, floor 3.4 mm. |
| Window | 37.2 × 37.2 mm with R2 corners in a 1.6 mm skin; it covers 1.5 mm of the glass all round. The picture is 27.72 mm square. |
| Glass pocket | 40.6 mm wide (the bezel's inside), 0.2 mm free at the bottom and 0.25 mm at the top. The glass's lower edge is 3.5 mm up the face. |
| Camera | Pocket 8.8 mm square, 1.25 mm above the glass pocket; a cone-shaped hole through the skin, D3.4 at the lens. The flex leaves the head's top edge and turns back in a 2 mm slot above it. |
| Plate | 2.4 mm, on the standoffs 9.5 mm behind the glass's front; its back is the bezel's back, the seam to the body. Over the two front lid screws' heads its back has a relief 0.5 mm deep, D4.8. |
| Seams | Bezel to body: a plane parallel to the face, 13.5 mm behind it. Cap to body: a plane parallel to the roof, 5 mm below its outside, 1 mm below the round edge. Cap to bezel: the first plane. |
| Hood | The cap's two tabs lie flat against the seam inside the side walls. Each runs down past the board's edge as a 1.55 mm stem to a 2.4 mm foot under the board's level; an M2 × 6 goes up through the foot (D2.2, 16 mm either side of the middle) into a shelf that carries the bezel's block on back over the foot (a D1.6 pilot). The cap's four lips reach 2.5 mm down inside the body's walls, one crush rib on each. The body's floor reaches about 10 mm forward under the bezel as a tongue, a crush rib on each side. |
| Board | Hangs 4.8 mm under the roof's inside on two bosses at its USB side (3.9 mm square, turned 45° so they print) and rests with its front corners on the bezel's blocks. Its USB-C socket's mouth is 3 mm inside the back wall. |
| USB-C opening | 13.2 × 7.6 mm with R2 corners through the back wall, along the board's slope: room for a plug with the largest overmould the standard allows (12.35 × 6.5 mm). The plug's lowest point is 25.7 mm above the desk. |
| Microphones | Two D2 holes through the roof, 33.4 mm apart, each through a D6.8 boss that ends 1.8 mm above the board (the foam ring fills that). From the microphone's top to the outside: 5.8 mm. |
| Speaker box | Front wall 2.0 mm, leaning with the screen; baffle 1.6 mm; a roof that falls at 45° from a 34.4 × 33 mm hatch on three sides; the lid closes the hatch on 1 mm foam. Air inside: 31.4 cm³, **23.9 cm³** with the speaker, its lead, the columns and the screws out. The lid's two front M2 × 8 go into columns at the hatch's front corners, 17.7 mm either side of the middle. |
| Sound path | The speaker fires down through a D29.5 hole into a 4.0 mm chamber with a deflector cone; six holes 3.0 × 3.4 mm low in each side and four in the back, 132 mm² in all. The chamber's front is solid. |
| Foot | Four grooves 4.6 mm wide and 0.6 mm deep for the silicone strips, 38 × 63 mm over all. |
| Speaker lead | From the board's speaker socket down onto the lid, a loop on the lid, through a D1.8 hole 12.5 mm left of the middle (sealed round the lead with putty) and down to the lugs: 66.4 mm from the plug to the lugs, 23.5 mm the shortest way. |
| Cables | The 200 mm flat cable's path is 199.9 mm with the stack; the camera flex's path is 58.8 mm of the 62 mm between its head and its end. Both, and the speaker's lead, are modelled as bodies and checked against everything else. |

## Checks (SolidCraft)

`tools/checks.py` runs them all on the model and writes the results; numbers from the last run:

| Check | Result |
|---|---|
| Collisions, printed parts with each other | Only the crush ribs: the cap's four lips in the body (0.23 mm³), the tongue's two ribs in the bezel (0.56 mm³), the plate's four ribs in the bezel (0.67 mm³). |
| Collisions, printed parts with the bought parts | Only the camera's four crush ribs (3.1 mm³). |
| Camera's view | A 69° (diagonal) cone from the lens out to 12 mm in front of the face touches nothing; a 110° cone hits the bezel (8.8 mm³), which shows the test can fail. |
| USB-C plug (12.35 × 6.5 mm overmould, 30 mm long) | No collision; 0.43 mm from the opening's walls, 1.77 mm from the cap, 0.36 mm above the lid's back screw. |
| Cables | The flat cable, the camera's flex and the speaker's lead, as bodies along their whole paths, touch no printed part and not the speaker (the lead is 0.1 mm from the lid in its hole, 0.25 mm from the speaker, 2.4 mm from the board). |
| Clearances | Display: the glass lies on the skin, the display 0.89 mm and its PCB 2.5 mm from the bezel, the connector 1.5 mm and the unused GH1.25 header 0.25 mm from the plate. Front lid screws' heads: 0.43 mm from the plate. Board: 0.39 mm from the body, 2.64 mm above the lid, on the cap's bosses and 0.1 mm above the bezel's blocks. Camera: 3.6 mm from the board, 7.0 mm from the cap. Speaker: 0.2 mm from the box, 4.5 mm under the lid (the foam fills it). Lid: 0.3 mm from the body all round. |
| Tool access | Every screw and connector at its step of the assembly, with the parts then in place: all pass (see Tool access). |
| Assembly, taken apart backwards in steps with a collision check at each | Hood up 0.5, 1 and 2 mm: only the crush ribs still touch (0.73, 0.58, 0.28 mm³); up 5 to 60 mm: clear. Lid up 5 to 30 mm: clear. Speaker up 5 to 40 mm: clear. Cap with the board 1 to 6 mm back along the roof out of the bezel, then 10 to 30 mm up: clear. Plate with the display back out of the bezel: its ribs at 1 mm, clear from 3 to 15 mm. Camera back out of its pocket: its ribs at 3 mm, clear at 6 and 10 mm. 34 steps. |
| Speaker box | 31.4 cm³ of air behind the wall, under the roof and in the hatch; 23.9 cm³ less the speaker, its lead, the columns and the screws. |
| Wall thickness (SolidCraft's sampler, min 1.6 mm) | The walls are drawn at 1.6 mm or more (see Design numbers). The sampler measures from points on every face, so edges, ribs and hole rims read thin; it names only each part's thinnest point. Two places are drawn thinner, in the hood joint, where the board leaves no more room: the cap's two stems are 1.55 mm (the board's edge 0.1 mm on one side, the body's wall 0.15 mm on the other), and each foot has 1.0 mm of plastic behind its screw hole (the board's parts start right behind it; 1.6 mm in front and beside it). Bezel: thinnest 1.60 mm, the skin in front of the glass (36 of 457 points read a hair under 1.6, none under 1.5). Cap: 22 of 530, thinnest at the rim of a microphone hole (1 of 561 before the hood joint changed, so the other 21 are taken to be on the stems and feet; the sampler does not list them). Plate: 212 of 1095, thinnest 0.31 mm at the edge of the relief over a front lid screw's head. Lid: 140 of 902, thinnest 0.44 mm in the back screw's countersink. Body: 906 of 7361, thinnest at the hatch's edge where the roof's 45° underside meets it. A 1 mm cube round each of those thinnest points is filled 28 to 52% by its part, as an edge or a corner of solid plastic is; none is a free-standing sliver. Not every one of the body's 906 points was located. |
| Overhangs past 45° in the print orientation | Bezel 164 mm², plate 1 mm², body 1554 mm², cap 189 mm², lid 0 (see Print settings). |
| Lengths | Flat cable 199.9 of 200 mm; camera flex 58.8 of 62 mm; speaker lead 66.4 mm, plug to lugs. |

## Tool access

`tools/access.py` (`checks.py` runs it) checks every screw and every connector at the step of the assembly where it
is fitted, in SolidCraft, with only the parts fitted by then in place:

- **Screws:** a screwdriver, a D4 × 60 mm shaft on a D25 × 80 mm handle, held along the screw's axis, touches
  nothing; the same shaft 0.5 mm larger all round (D5) touches nothing either, so there is 0.5 mm to spare round the
  shaft; and the screw, carried in on the tip over its length plus 10 mm, touches nothing but the part it fastens.
- **Connectors:** a finger (D16, a round end, 60 mm long) reaches the connector from an open side, a 5 mm probe
  reaches its latch, and a plug that is pushed home has room to travel. A connector plugged while its cable already
  ties two parts together needs 30 mm of spare cable in the model, so that the part in the hand can be held 30 mm off.
- **Holding:** a part that must be held while its first screw goes in either sits in a locating feature (moved 1 mm
  any way in its plane it runs into one) or can be held by a finger from outside with the screwdriver in place.

Every row passes. The smallest clearance is the screwdriver's D4 shaft (the 0.5 mm rule holds where it is over
0.5 mm), or the finger's, to the nearest part then in place.

| Step | Screw or connector | Tool | Smallest clearance |
|---|---|---|---|
| 3 | Flat cable into the display | finger, latch probe | 1.71 mm (the display's PCB) |
| 3 | Plate, 4 × countersunk M2 × 5 | screwdriver | 2.4 mm (the standoffs) |
| 4 | Camera flex into the board | finger, latch probe | 9.99 mm (a microphone's foam ring); the camera's head is loose on its flex then, which has 29.6 mm over its shortest way |
| 4 | Flat cable into the board | finger, latch probe | 3.8 mm (a foam ring); 135 mm of cable to spare to the bezel |
| 4 | Board under the roof, 2 × M2 × 6 | screwdriver | 2.9 mm (cap); the screw on its way in 1.6 mm |
| 5 | Hood, 2 × M2 × 6 up through the cap's feet | screwdriver | 0.8 mm (plate); the screw on its way in 0.85 mm |
| 6 | Speaker, 4 × M2 × 6 | screwdriver | 2.25 mm (body) |
| 6 | Lid, 2 × M2 × 8 at the front, 1 × countersunk M2 × 8 at the back | screwdriver | 0.6 mm (body) at the front, 0.7 mm at the back |
| 7 | Speaker lead into the board, the hood held 30 mm up | finger, travel | finger 0.17 mm (the board), the plug's travel 0.72 mm (the cap's foot); 43 mm of lead to spare to the lid and the speaker |
| 8 | USB-C plug, finger and thumb on its sides | fingers | 2.63 mm (body) |

Held while the first screw goes in: the plate by a finger at its far end (5.09 mm clear), the board by a finger under
it (0.87 mm from the flat cable), the cap by a hand on the roof (2.6 mm from the flex), the speaker in its box
(blocked all four ways), the lid by a finger on its top (2.0 mm from the screwdriver).

The first run failed on seven counts; the model or the order was changed for each, not the check:

- **Hood screws:** driven along the board into the bezel's blocks, the screwdriver ran into the board and its screws
  (30 and 115 mm³). They now go up from below through a foot on each of the cap's tabs into a shelf on the bezel's
  block; the screwdriver reaches them through the hood's open underside, behind the plate.
- **Lid screws at the front:** the screwdriver touched the body's side walls (0.4 mm³; the D5 shaft 16 mm³). The two
  columns moved 0.65 mm in and 1.9 mm forward, to the hatch's front corners.
- **Camera flex:** with the board already under the roof the finger ran into the cap (278 mm³), and with the camera
  already in the bezel the flex had 29.6 mm to spare, 0.4 mm short of 30. It is now plugged with the board in the
  hand and the camera loose; the head goes into its pocket at the hood step. The 30 mm rule is read as not applying
  to a loose head; if it does apply, the flex is 0.4 mm short and a longer one is needed.
- **Flat cable into the display:** with the plate on, the finger ran into the plate (234 mm³). It is now plugged
  before the plate goes on.
- **Speaker lead:** it was not modelled, so no spare could be shown. It is now a body along its path (66.4 mm),
  through a hole in the lid instead of the notch at the hatch's back, and plugged with the hood held 30 mm up.
- **Holding the plate:** a finger beside the first screw touched the screwdriver; it now holds the plate's far end.
- **Holding the lid:** nothing stopped it sliding 1 mm one way in its plane; it is now held by a finger on its top while the first
  screw goes in.

## Stability

`tools/stability.py`, with SolidCraft's volumes and centres of mass, every printed part solid (100% infill, PETG at
1.27 g/cm³), nothing loose, and the bought parts' masses (BF 32 28 g from its data sheet; the display 10 g, the board
9 g and the camera 2 g estimated; screws, cables, foam and silicone 7 g): **121 g**, centre of mass 36.5 mm behind
the face's lower edge and 22.5 mm above the desk. It stands on the four silicone strips and tips about the edges of
their outline (38 × 63 mm). The targets: 1.5 N for a push square to the glass anywhere on the picture, 3 N for a
finger pressing straight down on the lowest front edge, and 1.5 N before it slides on soft silicone.

| Load | Before (160 g: the head on a neck over a D52 base and a 58 × 86 mm plinth) | Now (121 g, one wedge) |
|---|---|---|
| Push square to the glass at the top of the picture: tips backward at | 1.65 N | **1.79 N** |
| At the picture's centre | 2.45 N | **5.47 N** |
| At the picture's lower edge | 4.76 N | never tips |
| Anywhere on the picture (a grid over it) | 1.65 N (the top) | **1.79 N** (the top) |
| Anywhere in the window, which shows 4.5 mm more glass above the picture | not computed | 1.47 N (the top edge) |
| Press straight down on the face's lower front edge | tips at 5.18 N | rocks onto that edge at **7.26 N** and cannot tip further: the edge is on the desk after 5° |
| Slides on soft silicone (μ 0.95) at | 2.07 N | **1.56 N** |
| Slides on harder rubber (μ 0.6) at | not computed | 0.88 N |
| Slides on bare plastic (μ 0.35) at | not computed | 0.47 N |

μ 0.95 is the table value for soft rubber on dry wood
([engineerlaboratory.com](https://www.engineerlaboratory.com/tables/friction-coefficients-of-common-materials));
check yours: the strip on a board tilted until it slides, μ = tan of that angle.

**What it reaches and what limits it:** all three targets hold, the sliding one by 0.06 N. Sliding is the limit of a
39 g lighter device with an upright face: a push at 15° presses it down far less than it pushes it back, so it holds
1.3 times its weight. That is why the back wall and the floor are solid. The black border above the picture, inside
the window, tips at 1.47 N; nothing is shown or tapped there. A finger tap on a touch screen averages 0.50 N, and a
two-finger stretch 2.05 N (Asakawa et al. 2017, [PubMed 28314216](https://pubmed.ncbi.nlm.nih.gov/28314216/)): taps
are held three times over, a hard two-finger gesture high on the picture can push it back.

## Sound

`tools/sound.py`: a closed box with the BF 32's Thiele/Small values (fs 280 Hz, Qts 1.2, Vas 0.026 l, Sd 4.7 cm²;
fs from [Visaton's data sheet](https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf),
the rest from [hifisound.de](https://www.hifisound.de/Do-it-yourself-Products/Speaker-Drivers/Fullrange-Speakers/Visaton-BF-32-Mini-full-range.html))
and the box's 23.9 cm³ of air (25 cm³ in the case before):

| | fs 280 Hz (data sheet) | fs 220 Hz (some shops) |
|---|---|---|
| Box resonance fc | 405 Hz | 318 Hz |
| Qtc | 1.73 | 1.73 |
| F3 | 277 Hz | 218 Hz |
| Peak | +5.2 dB near 450 Hz | +5.2 dB |

Relative to the passband: −16 dB at 150 Hz, −10 at 200, −5 at 250, −1 at 300, +4.7 at 400 and 500, +2.6 at 700,
+1.2 at 1 kHz. The driver's own Qts of 1.2 makes any box this size peaky: a hump of about 5 dB round 400 to 500 Hz
that a firmware EQ cut there would flatten in this model. Loudness is set by the board's amplifier: 1.7 W into 8 Ω
at 5 V and 10% distortion ([NS4150B data sheet](https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/products/atom/Atomic%20Echo%20Base/NS4150B.pdf))
gives at most about 80 dB at 1 m. Not modelled: leaks, the 4 mm chamber and the 16 holes (they shape the top end more
than the bass).

## Confirm on the real parts

Nothing has been printed or assembled yet.

- Camera: contacts 23 and 24 (step 2), the head's size (8.5 × 8.5 × 5.4 mm in the model), where its pupil sits
  (0.8 mm behind its front), its view (69° diagonal from the data sheet), where the flex leaves the head, and the
  picture's orientation in the firmware (`CAMERA_ROTATE_180`).
- Display: which way up the picture is with the module upside down (`DISPLAY_ROTATION`), the height of the unused
  GH1.25 header (0.25 mm from the plate in the model), and whether the flat cable's contacts face the right way at
  both ends with the folds as modelled; one fold more or less turns it over.
- Board: Waveshare's STEP model was measured, not a board: the heights on both sides, how far the USB-C socket
  stands out (1.24 mm), and where the microphones sit under the two holes.
- USB-C: a plug whose overmould is longer than 9 mm reaches the socket through the 6 mm wall; a very short one
  may not.
- BF 32: where its solder lugs sit (on top of the magnet in the model) and its real fs.
- The speaker's lead: the one cut off the board's small speaker must be at least 66 mm from the plug to the cut (the
  model's path); a shorter one needs a piece soldered in. Plugging it with the hood held 30 mm up leaves 43 mm of
  slack in the model; how that slack lies on the lid as the hood goes down is not modelled.
- The crush ribs on your printer: the hood should press on by hand and not fall off when lifted by
  the cap.
- Stability: weigh the finished wedge (121 g assumed) and tilt-test the silicone on your desk (μ 0.95 assumed). The
  sliding target holds by 4%: a harder silicone, or a print lighter than solid, falls under it.
- The cap's print on its front end, and the bridge at its back.

## Files and tools

```sh
SC=/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli
python3 case/cube-mini/tools/gen_cube_mini.py work/          # work/cube.json, the command script
$SC run work/cube.json --save work/cube.sc                   # the model
(cd case/cube-mini/tools && python3 checks.py ../../../work) # every check above -> work/checks.json
(cd case/cube-mini/tools && python3 stability.py ../../../work/checks.json && python3 sound.py ../../../work/checks.json)
(cd case/cube-mini/tools && python3 export.py ../../../work ..)   # cube-mini.step, stl/, the meshes for the renders
$SC script work/cube.sc --out case/cube-mini/cube-mini.solidcraft.json
/Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube-mini/tools/render.py -- \
  work/render/assembly.stl case/cube-mini/renders work/render/half.stl work/render/parts_half.stl work/render/cables_half.stl
```

`RHO=1.24` and `INFILL=0.95` in front of `stability.py` try PLA and a lighter print.
