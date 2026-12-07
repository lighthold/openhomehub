# Orb Music case

The Orb made for music: the same face, screen and camera as the [Orb](../orb/README.md), in a bigger ball (D155 mm
instead of D139, 137.7 mm tall) that holds a real bass system: a **Dayton ND65-4** 2.5" driver firing down into the
base as on the Orb, in a sealed box with **two Dayton ND65-PR passive radiators** on its sides, facing left and right
so their forces cancel and the ball does not rock. They breathe through round grilles in the sides of the ball.
Tuned to 74 Hz with the radiators' add-on weights and wing nuts, it reaches **82 Hz at −3 dB** (the Orb's FRS 5 X box: about
235 Hz), in the range of a HomePod mini at desk volume.

It prints as four parts like the Orb: the **bezel**, the **dome**, and the **speaker box** with its **lid**. Modelled
in SolidCraft: the source is `orb-music.solidcraft.json` (the full timeline, forked from the Orb's), with
`orb-music.step` for other CAD tools. The firmware is the Orb's (`BOARD=orb`), with **speaker profile: nd65**
(see [Firmware](#firmware)).

![Front](renders/front.png)

![Three-quarter view](renders/three_quarter.png)

![Back](renders/back.png)

![Base with the sound holes](renders/base.png)

| File | Print | Count |
|---|---|---|
| `stl/fit_test.stl` | the front 4.7 mm of the bezel (the lip and the start of the glass seat), to check the glass. Print this first (about 1 h). | 1 |
| `stl/bezel.stl` | face down on the bed (the STL is already placed that way), no supports | 1 |
| `stl/dome.stl` | open front down (already placed), tree supports | 1 |
| `stl/speaker_box.stl` | flat back down, open front up (already placed), **no supports** | 1 |
| `stl/speaker_lid.stl` | flat face down, posts up (already placed), no supports | 1 |

## Shared with the Orb

- **The same electronics:** the Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C, the SC2336 camera with its adapter board and
  ribbon, the 90° USB-C cable. Nothing on the board changes.
- **The same face:** the glass seat, the lip, the camera pocket and the mic holes sit where they are on the Orb
  relative to the screen; the face is the same D131.8 circle. The Orb's `fit_test.stl` checks the glass just as well.
- **The same build:** bezel screwed to the dome from the back, the box screwed to posts in the floor from below, the
  lid's posts holding the glass, the cable route through the sound chamber.
- **Different:** every printed part (the ball is bigger), the speaker (ND65-4 instead of the FRS 5 X), the two passive
  radiators and their grilles, four floor posts instead of three, the lower bezel screws at 215° and 325° instead of
  200° and 340° (to clear the radiators), and no ledge at the bottom of the face (the lid's four posts hold the glass
  alone).

## Speaker

The box is a passive-radiator system: the driver's back pushes the air in the sealed box, which moves the two
radiator cones. Their moving mass and the box's air spring resonate at the tuning frequency fb, where the radiators
make the bass and the driver hardly moves. `tools/pr_box_model.py` is a lumped-element Thiele-Small model of it
(Small, "Passive-radiator loudspeaker systems", JAES 1974): driver, box compliance with leakage losses (Ql 15) and
both radiators, radiating into half space at 1 m, at the full 2.8 W the board's NS4150B amplifier gives into 4 Ω at
5 V (3.35 V rms). Standard library only:

```
python3 case/orb-music/tools/pr_box_model.py --vb 0.59              # this box
python3 case/orb-music/tools/pr_box_model.py --sweep                # tuning and F3 over box volume and added mass
python3 case/orb-music/tools/pr_box_model.py --vb 0.59 --hpf 55     # with the firmware's high-pass
python3 case/orb-music/tools/pr_box_model.py --vb 0.59 --svg case/orb-music/renders/response.svg
```

**Box volume.** The box's inside measures 0.637 l in SolidCraft (0.635 l less the four screw bosses). The driver's
motor and basket and the radiators' baskets and weights take about 45 cm³, so the net volume is about **0.59 l**. The
size of the ball was chosen from the model: radiators should displace at least twice what the driver does, so two
ND65-PR (one alone has the same Sd as the driver); the sweep shows the tuning wants 0.55 l or more to keep
F3 under 85 Hz; and two 64 mm radiators facing each other on flat side walls, plus the driver and the screen in front,
fit only from R 77.5 (at R 75 the radiators' flanges run into the ball). A larger ball would add little: 1.0 l gives
F3 79 Hz for a much bigger ball.

**Model results, 0.59 l net:**

| | Radiators as shipped (3.2 g) | With the supplied 4.3 g disc and its ~1 g wing nut on each (8.5 g) |
|---|---|---|
| Tuning fb | 121 Hz | **74 Hz** |
| F3 / F6 / F10 | 110 / 104 / 95 Hz | **82 / 70 / 64 Hz** |
| Peak above the reference | +4.1 dB at 153 Hz (a boomy hump) | +1.5 dB at 185 Hz |
| Sensitivity (2.83 V, 1 m, half space, 400–800 Hz) | 82.6 dB | 82.4 dB |
| Driver excursion at full power, from 40 Hz | 3.51 mm at 40 Hz | 3.77 mm at 43 Hz (Xmax 3.5 mm): over only below fb |
| Each radiator at full power | 1.47 mm | 2.53 mm at 63 Hz (Xmax 5 mm) |

So **fit the add-on weights**: as shipped the radiators tune to 121 Hz. With them, below the tuning the radiators
unload the driver and its cone can pass Xmax at full power below about 55 Hz, so the firmware filters that out. With a
2nd-order high-pass at 50 Hz in front of the amplifier F3 becomes 86 Hz and the driver peaks at 2.70 mm (radiators
2.15 mm); at 55 Hz, 87 Hz and 2.48 mm; at the nd65 profile's default 0.8 × fb = 59 Hz, 89 Hz and 2.29 mm (radiators
1.92 mm). The model counts the wing nut as 1.0 g: weigh it, and if the tuning moves, measure fb on the built box
([`docs/sound.md`](../../docs/sound.md), retuning). Every case
stays inside both Xmax figures at full power with room to spare.

![Predicted response](renders/response.svg)

The model takes the parameters from Dayton's datasheets: ND65-4 Re 3.5 Ω, Le 0.44 mH, Fs 89.5 Hz, Qms 5.56, Qes 0.68,
Mms 2.5 g, Cms 1.26 mm/N, Sd 15.6 cm², Bl 2.68 Tm, Xmax 3.5 mm, 83 dB at 2.83 V/1 m
([datasheet](https://www.parts-express.com/pedocs/specs/290-204-dayton-audio-nd65-4-specifications.pdf)); ND65-PR
Fs 73 Hz, Qms 2.69, Mms 3.2 g, Cms 1.45 mm/N, Sd 15.6 cm², Rms 0.56 kg/s, Xmax 5 mm, with a 4.3 g disc weight and a
wing nut supplied
([datasheet](https://www.parts-express.com/pedocs/specs/290-205--dayton-audio-nd65-pr%202-1-2-inch-aluminum-cone-passive-radiator-specifications.pdf),
[Dayton](https://www.daytonaudio.com/product/1552/nd65-pr-2-1-2-aluminum-cone-passive-radiator)). As a check, the
model gives the driver alone 82.2 dB on a baffle against Dayton's 83 dB.

## Firmware

The same build as the Orb (`BOARD=orb firmware/build.sh`). The speaker is a runtime setting
([`docs/sound.md`](../../docs/sound.md)); after flashing, over USB:

```
SPK PROFILE nd65
SPK VB 0.59
SPK FB 74
```

**Speaker profile: nd65**, net volume 0.59 l, tuning 74 Hz (both radiators with their 4.3 g disc and wing nut). The profile's
high-pass and EQ follow the tuning.

## Print settings

- PLA or PETG, 0.4 mm nozzle, 0.2 mm layers, 3 walls, 15% gyroid infill. The parts are 278 cm³ in all (bezel 32,
  dome 133, box 83, lid 29), so about 340 g of filament at most. Give the box and lid 4 walls so they stay stiff and
  quiet.
- The bezel stands on its flat face; the camera pocket and the screw holes print upright. No supports.
- The dome closes toward its top like a bowl turned over, and its floor, sound chamber and deflector hang over the open
  side. Use tree supports ("everywhere"); they stand inside the open front and come out through it. Keep them out of
  the screw holes and the grilles.
- The **box prints without supports**, standing on its flat back with the open front up: its outer wall is the ball
  cut at 45° where it meets the bed, its floor bosses have a 45° slope underneath, and the driver and radiator holes
  have 45° teardrop tops. What is left are the flat tops of those teardrops (16–17 mm bridges) and the small screw
  holes in the walls (SolidCraft's overhang check at 45°: 299 mm² in all, every face one of these).
- The lid is a flat plate printed face down with the four posts up. No overhang.
- A smooth PEI or glass bed gives the face a glossy finish.

## Parts besides the print

| Part | Note |
|---|---|
| Waveshare ESP32-P4-WIFI6-Touch-LCD-**3.4C**, SC2336 camera module with adapter board and ribbon, 90° USB-C cable | As for the Orb (see [its README](../orb/README.md#parts-besides-the-print)). Keep the lead with the PH2.0 plug from the board's small speaker. |
| **Dayton Audio ND65-4** (part 290-204) | 2.5" aluminium-cone full-range driver, 4 Ω, 64 × 64 mm flange, 4 holes D4.2 on a D66 circle, 48 mm deep. |
| 2 × **Dayton Audio ND65-PR** (part 290-205) | 2.5" passive radiator, same flange. Each comes with a 4.3 g disc weight and a wing nut: fit both. |
| 12 × M3 × 10 screws (pan head) with 12 nuts | 4 hold the driver to the box's floor, 8 hold the radiators to its sides. |
| 4 × M3 × 16 screws | Hold the box to the four posts in the floor, from below. |
| 4 × M3 × 10 screws (pan or cylinder head) | Hold the bezel to the dome, from the back; they cut their own thread in the bezel. The heads sit 71–81 mm deep: use a screwdriver with a shaft of **85 mm or more**. |
| Glue for PLA or PETG | Seals the box's lid and the lead hole. |
| 1 mm craft foam (EVA) | A gasket under each speaker's flange (the flange's outline with a D54 hole, screw holes poked through) and four 5 mm pads on the lid's posts. |
| 1 mm double-sided foam tape | Holds the camera adapter board to the front of the box's lid. |
| 4 small rubber feet (optional) | Under the floor, so a push does not slide the ball. |

## Assembly

1. **Check the fit** with `fit_test.stl`: the glass should drop into the ring from behind and sit flat on the lip,
   with the picture fully inside the opening.
2. **Radiators:** put the 4.3 g disc on each radiator's threaded rod at the back of the cone and tighten the wing nut.
   Lay a foam gasket on each flat side of the box, set the radiator on it from outside, cone outward, and screw it on
   with four M3 × 10 screws, nuts inside the box (reach in through the open front).
3. **Driver:** lay a foam gasket round the hole in the box's floor, set the driver on it face down from inside, and
   screw it down with four M3 × 10 screws from below, nuts on the flange inside.
4. **Lead and lid:** cut the PH2.0 lead off the board's small speaker, pass it through the small hole in the lid and
   solder it to the driver's tabs (red to +). Glue the lid on with a bead all round and seal the lead hole with a drop
   of glue: the box must be airtight (the radiators only work if the only way out for the air is through them).
5. **Cable:** lay the USB-C cable in the dome first: in through the slot at the back of the floor, along the floor of
   the sound chamber (left of the deflector, seen from the front, under the driver's front ring), through the notch in
   the chamber's front wall, and up to the front, with the plug end hanging out of the open front.
6. **Box into the dome:** slide it in through the open front, back first (the radiators pass the opening with
   about 4 mm to spare), until it sits on the four posts in the floor, and put the four M3 × 16 screws in from below. Stick
   a foam pad on each of the lid's four posts.
7. Stick the camera adapter board with foam tape flat on the front of the lid, centred, just above where the top edge
   of the board will be.
8. **Camera:** lay the bezel face down on a soft cloth. Turn the camera head so its flex points **up** and push it
   into the pocket in the band above the glass seat from behind, lens first, until the lens ring stops behind the
   lens hole. Lay the flex up through the slot.
9. **Board:** drop it into the bezel from behind, glass first, with its **USB-C ports at the bottom (6 o'clock)**.
10. **Connect and close:** hold the bezel in front of the dome, plug the camera flex into the adapter, the ribbon into
    the board's camera port, the speaker lead into the board's SPK header and the USB-C cable into the board. Put the
    bezel on the dome and screw it down with the four M3 × 10 screws from the back. The lid's posts now press the
    glass onto the lip. Snug, not tight: they cut into plastic.

![Cutaway](renders/cutaway.png)

The cutaway: the board (blue) behind the glass, the box with the driver (grey) firing down into the sound chamber,
and the right-hand radiator (gold) on the box's side wall facing its grille.

## Design numbers

Coordinates: the ball's centre is the origin. "Device" numbers have y going back from the screen and z up the screen,
with the Orb's origin (the face is the plane y = −22, the ball's centre 18.7 mm behind the device origin); the
standing pose is the device tilted back by 24° about the ball's centre, with the floor at z = −60.2.

| What | Value |
|---|---|
| Ball | D155, 2.4 mm wall; the face is the plane 40.7 mm in front of the centre (the Orb's D131.8 circle with a 0.8 mm round edge); 137.7 mm tall |
| Glass, camera, mics, seam | as on the Orb, in device coordinates: opening D112, seat D115.6 × 6.6 behind a 1.2 mm lip, camera 64 mm above the glass's centre, seam at device y = −14.2 |
| Screws | 4 bosses D10 round the glass's centre: 45° and 135° at 61 mm, 215° and 325° at 60.5 mm; D2.5 × 6 pilot holes in the bezel, D3.4 clearance and a D6.8 counterbore from the back in the dome |
| Glass hold | four D5 posts on the lid press the glass's border at 30°, 150°, 235° and 305°, 55 mm out (inside the seat); 0.6 mm gap, so 1 mm foam is squeezed by 0.4 mm |
| Speaker box | the ball's inside less 1.5 mm, clipped by a D133 cylinder round the device's y axis (so it passes the opening), flat sides 106 mm apart for the radiators, a flat back for printing, notched round the bezel's screw tubes; 2.4 mm walls; inside 0.637 l, about 0.59 l net. The lid is its 2.4 mm front wall, split on the plane of the box's inside face |
| Driver | ND65-4 face down on the box's floor, its axis through the ball's centre (standing pose), flange 42.8 mm below the centre; hole D54 with a 45° teardrop top, four D3.4 holes on a D66 circle |
| Radiators | ND65-PR on the box's sides, facing ±x, flanges 53 mm out, axis 10.7 mm behind and 4.8 mm below the centre (standing pose); holes D53 with a 45° teardrop top, four D3.4 holes on a D66 circle; the cone's travel to Xmax stays inside the dome (checked to 63 mm out) |
| Radiator grilles | 91 holes D3.6 on each side in rings of 1, 6, 12, 18, 24 and 30 round the radiator's axis (out to 27.5 mm): 926 mm², 59% of the cone |
| Sound chamber | 12 mm tall between the dome's 2.4 mm floor and the box's floor, closed toward the front by a wall with a cable notch; a deflector cone D28 × 5 under the driver; 91 holes D3.6 in two rows (46 and 45) round the back 220° of the base, 926 mm² (59% of the driver's cone) |
| Floor | flat at 60.2 mm below the centre, D97.6; four posts D10 with M3 holes counterbored from below, into four bosses on the box's floor; a cable slot 8 × 7.2 mm at the back |

### Checks

Checked in SolidCraft, each as an empty intersection:

- the glass, the PCB envelope, the USB plug, the camera adapter board, the camera head and its 66° view cone clear
  the bezel, the dome, the box and its lid, except the camera holder's three crush ribs (0.54 mm³, as meant and as on
  the Orb)
- the driver stand-in (front ring, flange, basket, magnet) clears the box, the lid and the dome
- each radiator stand-in (flange, front ring, basket, weight and nut to 33 mm behind the flange) clears the box, the
  dome and the driver; a D52 cylinder from the flange to 63 mm out (the front ring plus 5 mm of travel, Xmax)
  clears the dome
- the box clears the dome; the box with its lid, the driver and both radiators fitted clears the dome 5, 10, 25, 45 and 75 mm
  further forward, i.e. all the way in through the opening
- overhangs at 45° (`inspect.overhang.report` on the print-placed parts): box 299 mm², all bridges over the teardrop
  tops and small screw holes; lid 0 mm² (only its face on the bed)

**Airtight:** the box is one print with closed walls; the lid is glued on all round, the lead hole is glued, the
driver and radiators sit on foam gaskets that cover their screw holes, and the four floor bosses' pilot holes end
0.4 mm under the bosses' tops.

**Stability:** about 710 g in all (the printed parts 345 g at 1.24 g/cm³, the driver about 150 g, the radiators about
45 g each, the board with the glass about 100 g), the centre of mass 1.5 mm behind and 2.5 mm below the ball's centre,
57.7 mm above the desk, over a D97.6 floor. It tips only past 39° back or 41° forward, so it does not roll. Pushing
the screen straight in, it tips over at 11 N at the screen's centre and 4.5 N at the top edge of the picture; a tap on
a touchscreen is about 0.5 N
([Asakawa et al., J. Electromyography and Kinesiology 2017](https://www.sciencedirect.com/science/article/abs/pii/S1050641116301225)),
so a tap is 9 to 20 times too weak. Unless it has rubber feet, it slides at about 5 N (friction 0.5).

**Wiring:** the speaker lead runs from the board's SPK header through the lid's lead hole (D3, 20 mm right of the
screen's centre) to the driver's tabs inside the box; the radiators need none. The USB-C cable takes the Orb's route
under the box.

### To confirm on the real parts

- **Radiator depth.** The ND65-PR datasheet's drawing shows 25 mm overall (20 mm behind the flange), but Dayton's
  product page and the shops give 1.89" (48 mm), maybe with the threaded rod. The design leaves room for the rod,
  disc and wing nut to **34 mm behind the flange**; past that they would touch the driver's magnet. If yours reaches
  further, shorten the rod (the disc and nut need about 8 mm of it).
- The flange's bolt circle (D66 on the drawings), the front ring (D52, 5 mm proud) and the driver's magnet (about D38)
  as drawn.
- The net volume: measure fb (the impedance dip between the two peaks, or `SPK SWEEP` with a microphone) and set
  `SPK FB` and `SPK VB` to what you find.

Renders: `/Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-music/tools/render.py -- <assembly.stl> case/orb-music/renders [<half.stl> <driver_half.stl> <radiator.stl>]`
(export Bezel, Dome, box and lid together from SolidCraft as the assembly STL; the same four cut at x = 0, the x ≥ 0
half, as the half; the driver stand-in cut the same way; the +x radiator stand-in `PrR` whole).
