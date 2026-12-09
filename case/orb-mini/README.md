# Orb Mini case

An 80 mm black ball round the **Waveshare 1.85inch Touch LCD Module** (360 × 360, round) and a **Waveshare
ESP32-S3-CAM** board: the Orb scaled down. It is cut flat at the bottom and stands on that flat, 60.6 mm across and
66.1 mm tall: no puck, no plate, nothing under it. The face leans back 20°. The round glass sits behind a 1.2 mm lip;
above it, in the narrowest band that holds it, is the camera, Seeed's OV5640 on a long flex, looking straight out
along the screen's axis. The board lies at 45° under the upper back with two straight holes through the shell to its
microphones. A 32 mm **Visaton BF 32** sits face down in its own sealed box and fires **down** into a 3.65 mm chamber
with a deflector cone; the sound leaves through 18 holes round the back and the sides of the base. A straight USB-C
cable plugs into the board's own socket through a tunnel in the back.

It prints as four parts: the **bezel** (the face, the glass seat, the camera pocket), the **ring** that clamps the
display (a disc with a rim), the **dome** (the rest of the ball, with the foot, the sound chamber and the speaker
box) and the **lid** that closes the box and carries the board. Eleven M2 screws hold it together, nothing is loose,
and nothing is glued: a pea of non-hardening putty seals the speaker's lead where it passes through the lid, so the
box can be opened again. What keeps it standing when the screen is tapped is printed plastic placed low and in front:
the base under the display's back, the ring, the bezel's back, a block on the lid and two on the box's roof are all
printed solid. Parts, connections and pins are in [`firmware/openhomehub/MINIS.md`](../../firmware/openhomehub/MINIS.md).

Modelled in SolidCraft: `orb-mini.solidcraft.json` is the full timeline (`tools/gen_mini.py` writes it as a command
script), `orb-mini.step` the printed parts for other CAD tools.

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Side: the face at 20°](renders/side.png)

![Back, with the USB-C tunnel and the microphone holes](renders/back.png)

![Low from behind: the sound holes](renders/base.png)

![Cut through the middle: display, camera, board, speaker box, the two cables in orange](renders/cutaway.png)

**Why 20° and not 15°.** The face is the smallest circle that holds the glass and, above it, the camera (68.5 mm).
On an 80 mm ball leaning back 15° that circle reaches 27.7 mm below the ball's centre, and the flat the ball stands
on is 26.1 mm below it: the face would run 1.6 mm into the foot, and the glass's lower edge would be at the desk. At
20° the face ends 1.0 mm above the foot's plane and the glass 2.5 mm above it. Keeping 15° would take a foot of
55 mm or less, on which the ball would tip at about 1.1 to 1.2 N (an estimate with the same printed weight).

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 4.5 mm of the bezel (the lip, the glass seat and the start of the cavity), to check the glass. Print this first. | 1 |
| `stl/bezel.stl` | face down on the bed (already placed), no supports | 1 |
| `stl/ring.stl` | on its back, the rim up (already placed), no supports | 1 |
| `stl/dome.stl` | on its foot (already placed), tree supports from the bed under the top of the ball only | 1 |
| `stl/lid.stl` | lying on the front of its panel (already placed), no supports | 1 |

## Print settings

- Black PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, **100% infill** (the printed weight is what keeps it standing;
  see Stability). Bambu Studio refuses 100% sparse infill; set 99%. Solid, the four parts are 94.9 cm³: bezel 18.7, ring 8.8, dome 51.8 and lid 15.5. That is 120 g of PETG at 1.27 g/cm³.
- On a Bambu P2S (256 × 256 mm bed) all four fit one plate; the tallest is the dome at 66 mm.
- **Bezel:** stands on its face. Everything on its back grows up from it: the thicker rim round the display, the
  spigot, the hook at the top, two struts for the board and two tabs for the screws under the foot (their inner
  sides start at 45°, because they reach in over the display's cavity). SolidCraft's overhang report: 155 mm² past 45°, 132 of them the rounding of the face's edge on the bed, 10 the hook's lip.
- **Ring:** the disc lies on the bed, the rim stands up. Overhang report: 0 mm².
- **Dome:** stands on its foot. The 0.6 mm groove for the silicone ring is a 4.6 mm bridge on the bed, the baffle
  bridges between five fins, the solid front and the deflector, the box's roof falls at 45° at the sides and the
  back, and the USB-C tunnel and the microphone bosses run down along the board's 45° slope. Only the top of the
  ball closes over the hollow and needs supports. Overhang report: 3478 mm² past 45° on flat faces: 1264 under the top (the part the supports are for), 1449 the baffle's bridges, 646 the groove on the bed; 42 curved faces, among them the ball's inside, are not in the report.
- **Lid:** lies on the front of its panel and of the block beside it, so the plate stands at 70°. The two wedges
  under the board start far forward and rise at 20°, which prints without supports in that position.
  Overhang report: 40 mm²: 20 the rims of the two screw holes and of the two pilots, 20 the D1.8 hole for the
  speaker's lead and the side of the pocket it leaves from.

## Parts

Prices and shops are in [MINIS.md](../../firmware/openhomehub/MINIS.md#parts-per-mini).

| Part | In the case |
|---|---|
| Waveshare **ESP32-S3-CAM** board | On the lid, at 45° under the upper back, microphone side to the shell, USB-C down and back. 37 × 37 mm, 10.4 mm thick with its parts. |
| Waveshare **1.85inch Touch LCD Module** (SKU 35079) | Glass D55 × 0.7 mm, picture D45.68, PCB D48.5, three M2 standoffs; the 18-pin connector on the right seen from the front. |
| Seeed **OV5640 camera** with the long flex (114993115) | Head 8.5 × 8.5 × 5.4 mm in a pocket above the glass, held by four crush ribs; lens axis 32.9 mm above the glass's centre. |
| Visaton **BF 32**, 8 Ω | Face down on the baffle, two M2 × 6 screws through its two front holes. Its lead is the one cut off the small speaker that comes with the board: 69 mm from the plug to the lugs in the model. |
| 7 × M2 × 6 pan head | Ring to the bezel (3), board to the lid (2), speaker (2). They cut their own thread in D1.6 pilots. |
| 2 × M2 × 6 countersunk | From under the foot into the bezel's two tabs. |
| 2 × M2 × 8 pan head | Lid to the box's two columns. |
| Non-hardening putty (plumber's putty or Blu Tack) | A pea round the speaker's lead in the lid's hole, so the box stays closed. It does not set, so the lead can be pulled out again. |
| 1 mm craft foam (EVA) | A 32 × 32 mm square with a D30 hole under the speaker's flange; a frame round the hatch under the lid and down the front wall under the lid's panel, 2 mm wide. |
| 2 mm soft foam | Two rings D8 with a D4.8 hole, round the microphones. |
| 3 mm soft foam | A 15 × 15 mm piece on the speaker's magnet; the lid presses it to half. |
| 1 mm self-adhesive **soft silicone** sheet | A ring D58.8 / D50.8 with 30 mm cut out of it, in the groove under the foot, the gap at the front. It stands 0.4 mm proud. Soft silicone (μ about 0.95 on dry wood) holds the ball to 2.8 N of tap before it slides; harder rubber (μ 0.6) to 1.5 N, bare PETG to 0.8 N. |

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the seat from behind and sit flat on the lip.
2. **Camera first:** before anything is powered, do the two multimeter measurements on the camera's flex that
   [MINIS.md, The camera](../../firmware/openhomehub/MINIS.md#the-camera) describes: contact 23 against contacts 2,
   4, 10, 11, 15 and 24, and contact 24 against contacts 4, 10 and 11. There must be no connection in either; if
   there is, MINIS.md says which 0 Ω resistor on the board to remove.
3. **Speaker:** push the speaker's lead, plug first, up through the D1.8 hole in the lid (left of the middle, seen from
   the front) and draw it through until about 50 mm hangs under the lid; press a pea of putty into the hole round
   it from above. Solder the two wires to the BF 32's lugs
   ([MINIS.md, Connections](../../firmware/openhomehub/MINIS.md#connections)). Lay the 1 mm foam square round the
   hole in the box's floor and lower the BF 32 straight down through the hatch, face down, lugs up, until it sits
   between its stops. Two M2 × 6 through its two front holes. Stick the 3 mm foam on the magnet. The lid now lies
   beside the ball on the lead.
4. **Bezel, on the bench:** lay the display into the seat from behind, connector on the right. Plug the flat cable
   into the display's connector (its other end stays free), lay it round the ring's open side, and put the ring over
   the display, its rim round the PCB; three M2 × 6 through its ears. The cable runs across the ring's back to the
   middle and up.
5. **Board, in the hand:** stick the two foam rings round the microphones. Plug the flat cable from the bezel into
   the display socket, the camera's flex into the camera socket (the camera's head still loose on it; fold the
   spare length once back and once forth over the card slot) and the speaker's lead from the lid into the speaker
   socket. Then lay the board on the lid's two wedges, microphone side up, USB-C at the lid's back, the lead's plug
   over the pocket in the lid, and fasten it with two M2 × 6 through the two holes beside the USB-C socket.
6. **Lid:** stick the foam frame round the hatch and on the front wall. Slide the lid in level from the front, the
   lead's slack folding into the box, until its panel lies on the front wall and the USB-C socket sits at the
   tunnel; the foam rings now press on the two bosses under the microphone holes. Two M2 × 8 into the columns. Fold
   the flat cable's spare length into a flat stack (four layers of 17 mm) on the lid's block, under the board.
7. **Close:** press the camera's head into its pocket in the bezel, lens forward, flex up. Hook the tongue at the
   bezel's top behind the ridge inside the dome and swing the bezel shut. Its two struts come up under the board's
   upper corners, its two tabs slide into their channels on the floor. Two countersunk M2 × 6 from under the foot.
8. Stick the silicone ring into its groove, the gap at the front. Plug the USB-C cable in through the back.

## Design numbers

| | |
|---|---|
| Ball | R40, shell 1.8 mm, cut flat 26.1 mm below its centre: a D60.6 foot, 66.1 mm tall, 71.1 mm from the face's lower edge to the back |
| Face | a flat circle D68.5 leaning back 20°, its lowest point 1.0 mm above the foot's plane; R0.8 round its edge |
| Glass seat | D55.5, a 1.2 mm lip in front with a D52 opening (it covers 1.5 mm of the glass's black border; the picture is D45.68); the glass's centre is 4.7 mm below the face's; 1.75 mm of plastic below the seat, 11.5 mm of face above the glass |
| Camera | pocket 8.8 mm square, 1 mm above the seat and 1.4 mm below the face's edge; a cone-shaped hole through the lip, D3.4 at the lens; the flex leaves the head's top edge and runs back through a 12 mm wide cut in the bezel's back |
| Seam | a plane parallel to the face, 8.9 mm behind the glass's front; a 1.6 mm spigot ring on the bezel centres it in the dome. Below 2.6 mm above the foot's plane the seam turns forward: the dome's floor reaches forward under the bezel, to 1 mm behind the glass's lower edge; in front of that the bezel's own rim comes down to the foot's plane (1.6 mm of plastic under the display's cavity at its thinnest) |
| Display clamp | the ring: a disc D55 × 2.6 mm on the three standoffs, pressing them 0.2 mm, with a rim D55 / D50.6 that reaches forward round the PCB to 0.6 mm behind the glass. Inside the rim the disc is 1 mm thicker toward the PCB, leaving 2.8 mm above the PCB's back, with pockets round the standoffs and the unused GH1.25 header. Cut off straight 18.3 mm below the centre and open on the right for the cable; three ears with M2 × 6 into D1.6 × 5 pilots |
| Bezel hold | at the top a 12 mm tongue with a lip that catches behind a 14 mm ridge inside the dome; the lip's front and the ridge's back are arcs round the seam's top edge, so the bezel swings off about that edge but cannot be pulled straight out. At the bottom two tabs, 8.2 mm wide and 4.1 mm thick, lie on the floor 17.5 mm either side of the middle; a countersunk M2 × 6 through the 2.4 mm floor into each |
| Board | at 45°, its microphone side 25.4 mm from the ball's centre: its lower corners are then 0.8 mm inside the shell, which is what fixes the ball at 80 mm. Two screws at its USB side into two wedges on the lid; its upper corners rest on two struts on the bezel's back |
| Microphones | two D2 holes through the shell, 33.4 mm apart, each through a D8 boss that ends 1.8 mm above the board (the foam ring fills that). From the microphone's top to the outside: 10.0 mm |
| USB-C | a tunnel 13.2 × 7.6 mm with R2 corners through the back wall, pointing 45° down, in a collar that reaches in to the board's edge. A plug with the largest overmould the standard allows (12.35 × 6.5 mm) fits; 30 mm of plug and strain relief end 3.0 mm above the desk, so the cable has to bend there |
| Speaker box | part of the dome: the baffle (1.6 mm) is its floor, the shell its sides and back, a 1.6 mm front wall leans with the screen, the roof falls at 45° at the sides and the back. The hatch (34.4 mm wide) runs on down the front wall to 2.5 mm above the speaker's flange, so the speaker goes straight down; the lid closes the roof and its panel the wall, both on 1 mm foam. Air inside: 30.1 cm³, **22.6 cm³** with the speaker, its lead, the columns, the stops and the screws out. The lid's two M2 × 8 go into columns 20.5 mm either side of the middle, 3 mm in front of the ball's centre |
| Sound path | the speaker fires down through a D29.5 hole into a 3.65 mm chamber with a deflector cone; 18 holes 3.0 × 3.05 mm round the back and the sides, 9° apart, 130 mm² in all. The chamber's front is solid |
| Printed weight | solid from the desk to the baffle's top between the plane 0.4 mm behind the flat cable on the display's back and the chamber; the wall beside the lid's panel solid out to that plane; a block on each side of the box's roof, beside the lid, up to 20 mm above the ball's centre; a block on the lid under the board, up to the flat cable and its stack; the ring; the bezel's back 3.3 mm thicker round the ring |
| Foot | a groove 4.6 mm wide and 0.6 mm deep for the silicone ring, open over 30 mm at the front, where the bezel's rim and the thin floor under the display's flex tail are |
| Speaker lead | from the board's speaker socket down into a 6 × 7.4 mm pocket in the lid, through a D1.8 hole 14.3 mm left of the middle (sealed round the lead with putty), then down the box to the lugs: 68.8 mm from the plug to the lugs, 26.9 mm the shortest way |
| Cables | the 200 mm flat cable's path is 198.6 mm with the stack; the camera flex's path is 59.0 mm of the 62 mm between its head and its end. Both, and the speaker's lead, are modelled as bodies and checked against everything else |

## Checks (SolidCraft)

`tools/checks.py` runs them all on the model and writes the results; numbers from the last run:

| Check | Result |
|---|---|
| Collisions, printed parts with each other | none |
| Collisions, printed parts with the bought parts | only the intended contacts: the camera's four crush ribs (3.1 mm³) and the ring's 0.2 mm press on each of the three standoffs (2.5 mm³ each) |
| Camera's view | a 69° (diagonal) cone from the lens out to 12 mm in front of the face touches neither the bezel nor the dome nor the ring; a 110° cone hits the bezel (6.9 mm³), which shows the test can fail |
| USB-C plug (12.35 × 6.5 mm overmould, 30 mm long) | no collision; 0.42 mm from the tunnel's walls, 3.0 mm above the lid; its lowest point is 3.0 mm above the desk |
| Cables | the flat cable, the camera's flex and the speaker's lead, as bodies along their whole paths, touch no printed part and not the speaker (the lead is 0.08 mm from the lid in its hole, 0.21 mm from the speaker, 0.65 mm from the dome). The flex is 0.59 mm from the bezel and 2.45 mm above the board; the flat cable 0.5 mm behind the ring, 0.4 mm in front of the solid base and of the lid's block, 0.5 mm above the block where it is stacked |
| Display | the glass clears the seat by 0.2 mm all round and lies on the lip; the display 0.55 mm and its PCB 3.45 mm from the bezel; the parts on the PCB's back 1.7 mm, the connector 0.8 mm and the GH1.25 header 0.45 mm from the ring. Over the dome's floor: the glass 0.86 mm, the display's flex tail 0.37 mm (in its pocket), the PCB 1.58 mm |
| Board and camera | the board is 0.82 mm from the dome (its screw heads 0.91 mm), lies on the lid's wedges and 0.1 mm above the bezel's struts; the camera's head is 8.7 mm from the board and 5.3 mm from the dome |
| Speaker | 0.25 mm from the stops and the box, 1.5 mm under the lid (the foam fills it); its plug on the board is 1.6 mm above the lid's block |
| Lid, ring and bezel | the lid is 0.3 mm from the dome (the foam's gap) and 0.4 mm from the bezel; the ring 1.1 mm from the dome and the lid; the lowest ring screw's head 0.5 mm from its pocket |
| Assembly, taken apart backwards in steps with a collision check at each | with the two screws under the foot out, the bezel (with the display, the ring and the camera) swings open about the seam's top edge by 2, 4, 6, 8, 10, 15, 20 and 25° and comes out 5 to 60 mm along the face's normal: clear at every step; the lid with the board slides out level 1 to 70 mm: clear; the speaker lifts 5 to 20 mm out of the box and comes out 10 to 60 mm through the front: clear (34 steps, all clear) |
| Hook | pulled straight out 0.5 mm, the bezel's lip runs into the dome's ridge (0.57 mm³): it holds |
| Tab screws | their paths through the foot stay open: a probe the shank's size keeps all of its 6.52 mm³ and one the countersunk head's size all of its 6.14 mm³, on both sides |
| Speaker box | 30.1 cm³ of air behind the wall, under the roof and in the hatch; 22.6 cm³ less the speaker, its lead, the columns, the stops and the screws |
| Tool access | every screw and connector at its step of the assembly, with the parts then in place: all pass (see Tool access) |
| Wall thickness (SolidCraft's sampler, min 1.6 mm) | every wall is drawn at 1.6 mm or more (shell 1.8, baffle, roof and front wall 1.6, lid 2.8, ring 2.6) except the 1.2 mm lip in front of the glass, as on the Orb. The sampler measures from points on every face, so edges, ribs and hole rims read thin; it names only each part's thinnest point. Bezel: 182 of 575 points under 1.6 mm, thinnest 1.13 mm where the opening's chamfer meets the lip. Ring: 158 of 1431, thinnest 0.17 mm, a step where a standoff's slot meets the rim. Dome: 962 of 8056, thinnest 0.02 mm at the edge of the hook's ridge, whose back is an arc that runs out to nothing. Lid: 98 of 1143, thinnest 0.17 mm at the edge where the speaker lead's vertical hole comes out on the pocket's 45° floor. A 1 mm cube round each of those points is filled 19 to 80% by its part (the lid's 23%), as an edge or a corner of solid plastic is; none is a free-standing sliver. Not every one of the dome's 962 points was located |
| Overhangs past 45° in the print orientation | bezel 155 mm², ring 0, dome 3476, lid 40 (see Print settings) |
| Lengths | flat cable 198.6 of 200 mm; camera flex 59.0 of 62 mm; speaker lead 68.8 mm, plug to lugs |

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
| 3 | Speaker, 2 × M2 × 6 through its front holes | screwdriver | 2.07 mm (dome); the screw on its way in 2.11 mm |
| 4 | Flat cable into the display | finger, latch probe | 2.2 mm (the display's PCB) |
| 4 | Ring, 3 × M2 × 6 | screwdriver | 1.34 mm (bezel); the screw on its way in 1.30 mm |
| 5 | Flat cable into the board | finger, latch probe | 3.8 mm (a microphone's foam ring); 69 mm of cable to spare to the bezel |
| 5 | Camera flex into the board | finger, latch probe | 7.3 mm (the flat cable); the camera's head is loose on its flex then, which has 24 mm over its shortest way |
| 5 | Speaker lead into the board | finger, travel | finger 0.17 mm (the board), the plug's travel 6.3 mm (a foam ring); 42 mm of lead to spare to the lid and the speaker |
| 5 | Board on the lid, 2 × M2 × 6 | screwdriver | 2.9 mm (lid); the screw on its way in 1.6 mm |
| 6 | Lid, 2 × M2 × 8 into the columns | screwdriver | 0.9 mm (dome); the screw on its way in 1.0 mm |
| 7 | Bezel, 2 × countersunk M2 × 6 from under the foot | screwdriver | 2.4 mm (bezel) |
| 8 | USB-C plug, finger and thumb on its sides | fingers | 1.98 mm (dome) |

Held while the first screw goes in: the speaker between its stops and the ring on its standoffs (each blocked all
four ways), the board on the lid by a finger on its card slot (7.15 mm clear), the lid by a finger on its panel
(4.37 mm), the bezel by a finger on the glass (0.9 mm).

The first run failed on four counts; the model was changed for each, not the check:

- **Speaker screws:** through the back flange holes, the screwdriver ran into the dome's roof (47 mm³). They now go
  through the two front holes, straight up through the open hatch; the bosses moved with them.
- **Lid screws:** the screwdriver touched the dome over the columns (0.7 mm³). The columns moved 2 mm forward, to
  3 mm in front of the ball's centre, and the screws are now modelled.
- **Speaker lead:** it was not modelled, and its plug, pushed into the board with the board already on the lid, ran
  into the lid (44 mm³). The lead is now a body along its path (68.8 mm), through a hole and a pocket in the lid
  instead of the notch at the hatch, and it is plugged with the board in the hand (42 mm to spare).
- **Flat cable into the board:** with the board on the lid there was no room for a finger (it ran into the lid).
  The bezel is now put together first and the cable plugged into the board in the hand.
- The camera's head now goes into its pocket at the last step, so the flex is plugged with the camera loose. The
  30 mm rule is read as not applying there (the head is not yet fixed to anything); if it does apply, the flex is
  6 mm short and a longer one is needed.

## Stability

`tools/stability.py`, with SolidCraft's volumes and centres of mass, every printed part solid (100% infill, PETG at
1.27 g/cm³), nothing loose, and the bought parts' masses (BF 32 28 g from its data sheet; the display 20 g, the board
9 g and the camera 2 g estimated; screws, cables, foam and silicone 7 g): **186 g**, centre of mass 1.8 mm behind
and 0.4 mm below the ball's centre, 26.1 mm above the desk. It stands on the silicone ring and tips about its outer
edge (D58.8, open over 30 mm at the front). The targets: 1.5 N for a push square to the glass anywhere on the
picture, 3 N for a finger pressing straight down on the bezel's lower front edge, and 1.5 N before it slides on soft
silicone.

| Load | Before (141 g: the 72 mm ball on its D60 puck, face at 24°) | Now (186 g: the 80 mm ball on its own D60.6 foot, face at 20°) |
|---|---|---|
| Push square to the glass at the glass's centre: tips backward at | 5.32 N | **4.99 N** |
| At the top of the picture | 1.71 N (the top of the opening) | **1.53 N** |
| Anywhere on the picture (its rim and a 4 mm grid inside) | 1.71 N (the top) | **1.53 N** (the top) |
| Anywhere in the opening, which shows 3.2 mm more glass above the picture | 1.71 N | 1.40 N (the top) |
| At the bottom of the picture | never tips | never tips |
| Press straight down on the bezel's lower front edge (anywhere 60° either side of its lowest point): tips forward at | 3.95 N | **5.84 N** |
| Slides on soft silicone (μ 0.95) at | 2.49 N | **2.83 N** |
| Slides on harder rubber (μ 0.6) at | 1.24 N | 1.49 N |
| Slides on bare plastic (μ 0.35) at | 0.63 N | 0.78 N |

μ 0.95 is the table value for soft rubber on dry wood
([engineerlaboratory.com](https://www.engineerlaboratory.com/tables/friction-coefficients-of-common-materials));
check yours: the ring on a board tilted until it slides, μ = tan of that angle. Printed in PLA at 95% of solid
(`RHO=1.24 INFILL=0.95`) it is 178 g and tips at 1.46 N at the top of the picture: print it solid, in PETG.

**What it reaches and what limits it:** all three targets hold. The top of the picture is the limit, at 1.53 N
against 1.5 N: it is 50 mm above the desk, and a push on a face at 20° is nearly level. The ball weighs 45 g more than
before for that, all of it printed: the ring and the bezel's back in front, the blocks on the lid and beside it
near the middle. The black border above the picture, inside the opening, tips at 1.40 N; nothing is shown or tapped
there. A finger tap on a touch screen averages 0.50 N, and a two-finger stretch 2.05 N (Asakawa et al. 2017,
[PubMed 28314216](https://pubmed.ncbi.nlm.nih.gov/28314216/)): taps are held three times over, a hard two-finger
gesture high on the picture can rock it back. It does not fall: the centre of mass is 0.4 mm below the ball's
centre, so once off its foot it rolls back onto it, if weakly.

## Sound

`tools/sound.py`: a closed box with the BF 32's Thiele/Small values (fs 280 Hz, Qts 1.2, Vas 0.026 l, Sd 4.7 cm²;
fs from [Visaton's data sheet](https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf),
the rest from [hifisound.de](https://www.hifisound.de/Do-it-yourself-Products/Speaker-Drivers/Fullrange-Speakers/Visaton-BF-32-Mini-full-range.html))
and the box's 22.6 cm³ of air (24.7 cm³ in the case before: the upright display takes the room in front of the
speaker):

| | fs 280 Hz (data sheet) | fs 220 Hz (some shops) |
|---|---|---|
| Box resonance fc | 411 Hz | 323 Hz |
| Qtc | 1.76 | 1.76 |
| F3 | 281 Hz | 220 Hz |
| Peak | +5.3 dB near 450 Hz | +5.3 dB |

Relative to the passband: -16.5 dB at 150 Hz, -10.7 at 200, -5.7 at 250, -1.4 at 300, +4.6 at 400, +4.9 at 500,
+2.7 at 700, +1.3 at 1 kHz. The driver's own Qts of 1.2 makes any box this size peaky: a hump of about 5 dB
round 400 to 500 Hz that a firmware EQ cut there would flatten in this model. Loudness is set by the board's
amplifier: 1.7 W into 8 Ω at 5 V and 10% distortion
([NS4150B data sheet](https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/products/atom/Atomic%20Echo%20Base/NS4150B.pdf))
gives at most about 80 dB at 1 m. Not modelled: leaks, the 3.65 mm chamber and the 18 holes (they shape the top end
more than the bass).

## Confirm on the real parts

Nothing has been printed or assembled yet.

- Camera: contacts 23 and 24 (step 2), the head's size (8.5 × 8.5 × 5.4 mm in the model), where its pupil sits
  (0.8 mm behind its front), its view (69° diagonal from the data sheet), where the flex leaves the head, and the
  picture's orientation in the firmware (`CAMERA_ROTATE_180`).
- Display: the height of the unused GH1.25 header (0.25 mm above the standoffs in the model), what else stands on
  the PCB's back under the ring's disc (the model has parts up to 1.1 mm high within 12.5 mm of the centre, the
  standoffs are 4 mm), the flex tail at the PCB's lower edge (the floor under it is pocketed for a tail that reaches
  26 mm below the centre), and whether the flat cable's contacts face the right way at both ends with the folds as
  modelled; one fold more or less turns it over.
- Board: Waveshare's STEP model was measured, not a board: the heights on both sides, how far the USB-C socket
  stands out (1.24 mm), and where the microphones sit under the two holes.
- USB-C: the cable leaves 45° downward and has to bend within 3.0 mm of the desk behind a 30 mm plug; a plug
  with a short or angled grip suits it best.
- BF 32: where its solder lugs sit (on top of the magnet in the model) and its real fs.
- The speaker's lead: the one cut off the board's small speaker must be at least 69 mm from the plug to the cut (the
  model's path); a shorter one needs a piece soldered in. With 50 mm of it under the lid there should be about 42 mm
  of slack to plug it into the board on the bench; that slack and the lid sliding in over it are not modelled.
- The 1.2 mm lip and the 0.25 mm seat clearance on your printer: that is what `fit_test.stl` is for.
- The lid's print lying on its panel, and the seal under that panel.
- Stability: weigh the finished ball (186 g assumed in PETG at 100% infill) and the display (20 g assumed), and
  tilt-test the silicone on your desk (μ 0.95 assumed).

## Files and tools

```sh
SC=/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli
python3 case/orb-mini/tools/gen_mini.py work/                # work/mini.json, the command script
$SC run work/mini.json --save work/mini.sc                   # the model
(cd case/orb-mini/tools && python3 checks.py ../../../work)  # every check above -> work/checks.json
(cd case/orb-mini/tools && python3 stability.py ../../../work/checks.json && python3 sound.py ../../../work/checks.json)
(cd case/orb-mini/tools && python3 export.py ../../../work ..)    # orb-mini.step, stl/, the meshes for the renders
$SC script work/mini.sc --out case/orb-mini/orb-mini.solidcraft.json
/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-mini/tools/render.py -- \
  work/render/assembly.stl case/orb-mini/renders work/render/half.stl work/render/parts_half.stl work/render/cables_half.stl
```

`RHO=1.24` and `INFILL=0.95` in front of `stability.py` try PLA and a lighter print.
