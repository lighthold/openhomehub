# OpenHomeHub face: Crescent

![Crescent overview](crescent_overview.png)

![Crescent animated: idle, blink, listening, thinking, speaking](crescent.gif)

The whole face is one primitive: a thick, round-capped arc in warm amber (`#FFC56B`) on warm black (`#100E0C`). At
rest the eyes are two smiling arcs (◠ ◠). Every other state changes only that arc's radius, sweep and rotation, so
every transition is a continuous morph rather than a swap.

The firmware draws it in `firmware/openhomehub/ui.cpp` (`Face::render()` draws a frame, `Face::step()` eases the targets every 30 ms); the palette is `UI_BG_RGB`,
`FACE_RGB_DEFAULT` and `ACCENT_RGB_DEFAULT` in `config.h`. The pictures here come from
[`tools/render_face_designs.py`](../../../tools/render_face_designs.py)
(`uv run --with pillow python3 tools/render_face_designs.py`), which draws the same model in the 360 px design space
of `ui.cpp` (centre 180,180, scaled by `UI_SCALE`) with the boards' real UI fonts (OpenMono SemiCondensed Medium,
40/46 px on the P4 boards, 18/21 px on the Orb Mini and 14/16 px on the Cube Mini, as `tools/make_ui_fonts.sh` builds them). The face follows the
same continuous parameters the firmware eases every 30 ms: eye openness, gaze, the listen/think/speak blend, speech
level, mic level and time. The animated preview comes from that model, eased at the firmware's rate.

Screens: Orb 800×800 round, Cube 720×720 square, Orb Mini 360×360 round (ST77916), Cube Mini 240×240 square (ST7789).
Every state is in `crescent/` as `<state>_<screen>.png`, for example `crescent/listening_orb-mini.png`. The overview
sheet shows all 9 states on the 4 screens. The Cube Mini is at its real 240 px size there; the others are scaled down.

## States

| State | Where in the firmware | Orb 800 round | Cube Mini 240 square |
|---|---|---|---|
| idle | `UI_IDLE` | <img src="crescent/idle_orb.png" width="200"> | <img src="crescent/idle_cube-mini.png" width="120"> |
| blink | the 0.12 openness frame of an idle blink | <img src="crescent/blink_orb.png" width="200"> | <img src="crescent/blink_cube-mini.png" width="120"> |
| listening | `UI_LISTENING`, label LISTENING | <img src="crescent/listening_orb.png" width="200"> | <img src="crescent/listening_cube-mini.png" width="120"> |
| thinking | `UI_THINKING`, the agent's status line under the face | <img src="crescent/thinking_orb.png" width="200"> | <img src="crescent/thinking_cube-mini.png" width="120"> |
| speaking | `UI_SPEAKING`, the assistant's name under the face | <img src="crescent/speaking_orb.png" width="200"> | <img src="crescent/speaking_cube-mini.png" width="120"> |
| setup | `UI_PORTAL`: the face plus the hotspot name and password | <img src="crescent/setup_orb.png" width="200"> | <img src="crescent/setup_cube-mini.png" width="120"> |
| approval | `ui_approval` (`ui_agent.cpp`): a small asking face, the request, Allow/Deny on the P4 boards, "say yes or no" on the minis | <img src="crescent/approval_orb.png" width="200"> | <img src="crescent/approval_cube-mini.png" width="120"> |
| notification | `ui_notify`: a badge with the unseen count, and the face glances up at it | <img src="crescent/notification_orb.png" width="200"> | <img src="crescent/notification_cube-mini.png" width="120"> |
| recording | `ui_meeting`: the red REC mark with the elapsed time on the top layer, over the idle face | <img src="crescent/recording_orb.png" width="200"> | <img src="crescent/recording_cube-mini.png" width="120"> |

These overlays do not touch the face: the alarm screen (the last swipe screen, which covers the
face while an alarm or timer rings), the camera mark (white edge ring and camera glyph), the clock/weather card and the Matter pairing card.
Nothing lights up round the screen edge while listening; listening shows in the eyes.

## How each state animates

- **idle:** the arcs sweep 100°. Radius and stroke in design units are 44 and 16 on the large displays. On the
  minis the idle arcs are 15% larger (radius 50.6, stroke 18.4), with the same eye centres. The stroke rounds to
  18 px on Orb Mini and 12 px on Cube Mini. The extra size eases away as listening, thinking or speaking starts.
  A blink keeps
  the chord and grows the radius until the arc is a flat line, then eases back: 90 ms closing, 40 ms shut, 130 ms
  opening, every 2.5–6 s, one in five a double blink. The gaze wanders up to ±20 px across and ±12 px up and down.
- **listening:** the sweep opens to 360° and the radius closes to 31, so the eyes become rings with a pupil: wide
  awake. The stroke thickens by up to 4 px with the mic level (−50 to −10 dBFS). The eyes do not blink while
  listening.
- **thinking:** the arcs shorten to 150° and both turn clockwise together (330°/s), two small spinners. That is the
  busy signal; no dots are needed.
- **speaking:** the eyes go back to the smile, and a cup-shaped mouth arc (r 27, 15 px stroke) appears whose sweep
  (70–160°) follows the output level.
- **approval:** the card shows the listening face at half size (rings with pupils, looking up a little) above the
  request. Allow is filled in the face colour, Deny is a grey outline.
- **Personal colours** (`ui_set_look`, "make your eyes blue"): the eye colour becomes the face colour (arcs, pupils,
  mouth, the Allow button), the accent colour colours the labels and the badge.

## How it is drawn (LVGL 9.3, 5 objects)

- **Eyes:** 2 fixed-size square `lv_obj` boxes (110 design units across, 123 on the minis), each drawing its arc in an `LV_EVENT_DRAW_MAIN` handler
  with `lv_draw_arc` (any centre, radius, start/end angle, `rounded = 1`), clipped to the box. A resized `lv_arc`
  object would not do: the blink's flat-line phase needs radii up to about 235 design px, and the object, together
  with what it invalidates, would grow with them.
- **Pupils:** 2 circle `lv_obj`, shown only while the rings are open.
- **Mouth:** 1 box (72×72 design px) that draws its arc the same way.
- A frame redraws only when a parameter changed, and only the boxes. The two squares are each 244 px across on
  Orb, 220 on Cube, 123 on Orb Mini and 82 on Cube Mini. The spinner redraws them every 30 ms. Its arc moves
  onto the eye centre by the first quarter turn so the tips stay inside the box while the smile turns.
  `LV_DRAW_SW_COMPLEX` (already 1) is what `lv_draw_arc` with round ends needs.

## How it differs from other assistants' looks

| Look | What it is | Crescent |
|---|---|---|
| Alexa (Amazon) | light ring round the rim, cyan swirl while listening | listening is shown in the eyes (rings), not at the rim |
| Siri (Apple) | glowing multicolour orb; since iOS 18 a glow round the screen edge | flat strokes, no glow |
| Google Assistant | four coloured dots (blue, red, yellow, green) that bounce into bars | no dots; thinking is two spinning arcs |
| Rabbit r1 | white pixel bunny on black that bounces and perks its ears to listen ([Tom's Guide](https://www.tomsguide.com/ai/rabbit-r1-review), [Dezeen](https://www.dezeen.com/2024/01/16/rabbit-r1-reimagines-digital-experience-ai-powered-device/)) | not a creature, no pixels |
| Humane Ai Pin | laser-projected interface, no face | – |
| Meta Muse Charm | an animated personal avatar ([report](https://thepcenthusiast.com/meta-muse-charm-ai-device/)) | one fixed face, not an avatar |
| Anki Vector, EMO, EVE | big rounded-square or oval eyes, often teal or blue | open strokes, not filled eyes |
| Nothing Glyph Matrix | round 25×25 dot-matrix display ([Android Authority](https://www.androidauthority.com/nothing-phone-3-glyph-matrix-teaser-3569071/)) | no dot grid |

None of these uses open arcs for eyes. Smiling arcs at rest, rings when it listens and spinners when it thinks give
OpenHomeHub a silhouette of its own; the ring eye also echoes the "O" of Open and Orb. Strokes on warm black are
quieter in a dark room than big filled shapes, and the face is one colour, so a personal colour simply recolours it.
