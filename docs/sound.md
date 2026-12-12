# Sound on the P4 boards and minis

The orb and the cube (Waveshare ESP32-P4 3.4C and 4B) play everything through one processing chain in
`firmware/openhomehub/speaker_dsp.cpp`, set up for the speaker that is fitted. The same firmware image runs the compact
Orb and Cube (Visaton FRS 5 X) and the Orb Music and Cube Music (Dayton ND65-4 with two DMA58-PR passive radiators): the
**speaker profile** is chosen at runtime, stored in NVS and set over USB. The Music devices can carry a second amplifier
on a 9 V rail (TI TAS2780); the firmware finds it by itself and stages the chain for it, and without it the board's own
amplifier plays as before ([External amplifier](#external-amplifier-tas2780-on-a-9-v-rail)). The minis (Waveshare
ESP32-S3-CAM, the same ES8311 codec and NS4150B amplifier, a Visaton BF 32) have their own fixed filters.

No speaker and no device was measured for this page. The figures are computed from the lumped model and the data
sheets (host tests, `dsp_host/build.sh report`); the firmware compiles for `orb` and `cube`. The DMA58-PR boxes and the
external amplifier have not run on hardware yet.

## Playback reference

Both P4 boards feed the ES8311's differential output back to MIC3 on the ES7210. See the AEC circuit on
page 1 of the [3.4C schematic](https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-XC/ESP32-P4-WIFI6-Touch-LCD-XC-Schematic.pdf)
and [4B schematic](https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-4B/ESP32-P4-WIFI6-Touch-LCD-4B.pdf).
Each leg has 2.2, 10 and 20 kΩ in series with 4.3 kΩ across the pair. Ignoring loading and the filter
capacitors gives 4.3 / (64.4 + 4.3), about −24 dB. The P4 uses 15 dB of analogue gain on MIC3 and 30 dB
on the microphones. The [minis](../firmware/openhomehub/MINIS.md) keep their own gain for the two board revisions.

The default P4 firmware reads four 16-bit slots per 48 kHz frame. MIC1 and MIC3 occupy the first two slots.
The same decimator brings them to 16 kHz for [Espressif's speech-recognition echo canceller](https://docs.espressif.com/projects/esp-sr/en/latest/esp32p4/acoustic_echo_cancellation/README.html).
Its output feeds microWakeWord, the pre-roll and the live microphone stream. The wake engine applies its
echo guard during cancellation and when the reference clips. The P4 still pauses wake detection during a
spoken answer. The stop word and voice interruption during replies stay on the minis.

On the Music builds with the TAS2780, the onboard power amplifier stays off. The ES8311 still converts the
same PCM at 0 dB for MIC3. This reference omits the external amplifier's processing and any distortion from
the speaker. Test the kit separately. The P4 uses MIC1 directly if the codecs failed to initialise, the DAC
is muted, the external amplifier needs recovery, the reference clips or the canceller is unavailable.
Cancellation starts during playback at a mean absolute MIC3 level of 8 counts or more, about −72 dBFS.
It continues for up to 500 ms after the last such chunk to cover gaps and room reflections. These thresholds
need checking on hardware.

**Bench check.** Run `AUDIO?`, then `TONE` at a moderate level and `AUDIO?` again. Expect MIC3 ready and
DAC unmuted, a reference peak well above silence and below 32767, more chunks cancelled and no new clipped
chunks. The peak resets on each query. The counters accumulate from boot. Quiet chunks can include the
initial DMA delay or silence in a track. A quiet counter that keeps rising through a steady tone while the
cancelled count stays fixed suggests a missing reference. Compare wake successes at the same distance and
playback level in quiet and with music. Repeat with `EXTRA_FLAGS=-DP4_ECHO_REF=0` for the two-slot stereo
baseline. The alternative `WAKE_ESPSR=1` P4 build also keeps stereo for its two-microphone WakeNet input.

`firmware/openhomehub/echo_host/build.sh` tests frame order, reference selection, dropout, clipping and
amplifier recovery. Only a physical test can establish echo rejection and wake accuracy.

## Mini speaker filters

The [Orb Mini](../case/orb-mini/README.md#sound) and [Cube Mini](../case/cube-mini/README.md#sound) models predict
a peak of about 5 dB near 450 Hz in their 23–24 ml sealed boxes. Both paths in
[`mini_voicing.h`](../firmware/openhomehub/mini_voicing.h) already compensate for it. Speech and music each get
a 200 Hz high-pass and a 5 dB cut at 440 Hz (Q 1.7). Speech also gets a +6 dB high shelf at 2.8 kHz and a
gain of 0.6 for headroom. The mix passes through a soft clipper before the volume gain.

At 48 kHz, `dsp_host/build.sh report` measures −5.18 dB at 440 Hz on both paths after factoring out that speech
gain. This is the digital response. The actual bass roll-off and the residual peak depend on the driver, seals
and outlets. Measure a finished enclosure before adjusting the cut.

## The P4 chain

```
speech 24 kHz (relay replies, chimes, alarms, TONE)
  -> 2x upsampler -> speech voicing: high-pass, presence shelf, gain ----------+
music 48 kHz (AirPlay ALAC/AAC, SPK TONE / SWEEP)                               |
  -> music voicing: box EQ (fitted), loudness band, gain ----------------------+-> mix
mix -> PEQ (measured corrections, 6 bands) -> protective high-pass (Butterworth, 4th order)
    -> volume (digital, -50..0 dB) -> Linkwitz-Riley 4 split at the bass crossover
    -> bass band x gain from the excursion limiter (bank of box models, look-ahead 5 ms, hold 50 ms)
    -> peak limiter (look-ahead 1.3 ms, ceiling -1 dBFS, lower on a weak supply rail) -> 16 bit I2S
    -> ES8311 (fixed DAC volume) -> NS4150B -> speaker            the board's amplifier
    or TAS2780 (fixed gain, 9 V rail) -> speaker                  Music devices with the amplifier module
```

- **Presets by source.** Speech and music are separate inputs, each with its own voicing, so the preset follows the
  source without switching: a reply over ducked AirPlay music gets the speech voicing while the music under it keeps
  the music voicing. Speech is clear and has no bass extension or loudness; music gets the box EQ and loudness.
- **Protective high-pass.** 4th-order Butterworth. On a passive-radiator box it sits at 0.8 x the tuning (59 Hz for
  the Orb Music's 73.5 Hz): below the tuning the radiators and the driver go out of phase, the output falls at 24 dB/octave and the
  driver loses the air load and over-excurses. On the closed FRS 5 X boxes it is at 120 Hz (orb) and 140 Hz (cube).
- **Box EQ.** At load time the firmware models the box (driver, box, radiators; see the model below) and fits two
  biquads so that model x high-pass x EQ follows a 4th-order Butterworth high-pass at the target frequency, from
  0.8 x target to 2 kHz, never boosting more than the profile allows (6 dB FRS 5 X, 8 dB ND65). Closed boxes get a low
  shelf and a peak; radiator boxes two peaks, so the boost stays above the tuning instead of feeding the region below
  it. The fit runs in under 1 ms on the Mac, a few ms on the P4, every time the profile or the tuning changes.
- **Loudness.** Music only. A bass band (2nd-order band-pass at 90 Hz for the ND65, 200/230 Hz for the FRS 5 X, about
  an octave wide) is added with a weight that grows by 0.25-0.3 dB per dB of volume below -10 dB, up to +8 dB (ND65)
  or +5 dB (FRS 5 X). It follows the volume glide, so it never jumps.
- **Excursion limiter.** Both bands (split at 150 Hz ND65, 500 Hz FRS 5 X) run through digital copies of the
  displacement model (driver and radiator, in mm per full-scale unit, already including the volume and the gain
  staging): one for the nominal box, and on a radiator box up to three more for boxes of the tolerance set (below,
  "If the real box is off its tuning") that the design picks so that every box of the set stays within Xmax. Whenever
  the travel any of these models predicts (bass band plus the high band's share) would pass 90 % of Xmax (the linear
  excursion, not the mechanical limit), or the radiators' 90 % of theirs, the bass band's gain comes down. The gain
  computer looks 5 ms ahead (sliding minimum plus a boxcar of the same length, so the gain is down exactly when the
  peak comes out), holds the lowest gain for 50 ms (one period at 20 Hz: a gain that crept up between two peaks of a
  bass tone let the cone overshoot by up to 2 % at the next one), then releases over 250 ms. It holds its target to
  0.1 % in the host tests. At low and medium volume it does nothing; at the top levels it takes the box EQ's boost
  back as far as the cone needs.
- **Peak limiter.** Same look-ahead construction, 1.3 ms, 60 ms release, ceiling -1 dBFS. Nothing reaches the
  amplifier above the ceiling: the tests drive it with clipped noise, square bursts and clicks at full volume. With the
  external amplifier on a supply below 9 V the ceiling is lower, and the music and speech gains with it.
- **Volume.** Digital, inside the chain and before the limiters, so the limits are in volts at the speaker. 15 ms glide
  per step. The amplifier's gain stays fixed: the ES8311's DAC volume register at the profile's value, the TAS2780 at
  its 15.5 dBV.

Latency: 304 samples (6.3 ms) of look-ahead, constant in every mode; the AirPlay render time includes it.

## Profiles

| | frs5x (orb) | frs5x (cube) | nd65 (orb: Orb Music) | nd65 (cube: Cube Music) |
|---|---|---|---|---|
| Driver | Visaton FRS 5 X, 8 ohm | same | Dayton ND65-4, 4 ohm | same |
| Box | closed, 0.42 l (fc 236 Hz, Qtc 0.87) | closed, 0.14 l (fc 309 Hz, Qtc 1.14) | 0.59 l net with 2x DMA58-PR as they come, nothing on their rods: fb 73.5 Hz (`case/orb-music`). Built in | 0.70 l net with 2x DMA58-PR as they come: fb 69.3 Hz (`case/cube-music`). Built in |
| Protective high-pass | 120 Hz | 140 Hz | 0.8 x fb (59 Hz) | 0.8 x fb (55 Hz) |
| Box EQ target (-3 dB) | 170 Hz | 200 Hz | 0.9 x fb (66 Hz) | 0.9 x fb (62 Hz) |
| Fitted box EQ | LS 306 Hz +2.8 dB, PK 317 Hz Q 1.2 -1.8 dB | LS 360 Hz +4.5 dB, PK 347 Hz Q 1.1 -4.5 dB | PK 55 Hz Q 2.2 +8 dB, PK 155 Hz Q 1.2 -1.9 dB | PK 51 Hz Q 1.9 +8 dB, PK 159 Hz Q 1.3 -1.5 dB |
| Loudness | 200 Hz, up to +5 dB | 230 Hz, up to +5 dB | 90 Hz, up to +8 dB | same |
| Speech voicing | HP 150 Hz, HS 2.8 kHz +6 dB, -4.4 dB (the old chain) | same | HP 100 Hz, HS 3 kHz +3 dB, -3 dB | same |
| Music gain | -3 dB | -3 dB | -4 dB | -4 dB |
| Bass limiter | below 500 Hz, 0.45 mm | same | below 150 Hz, 3.15 mm driver, 6.3 mm radiators | same |
| Amplifier | NS4150B on the board | same | NS4150B on the board, or the TAS2780 module when fitted | same |

`frs5x` is the default. The model in the profile: FRS 5 X from Visaton's data (Fs 190 Hz, Qms 3.49, Mms 0.7 g,
Bl 2.67 Tm, Rdc 7.7 ohm, Sd 12.5 cm2, rated power 5 W; Visaton's +-2 mm is the mechanical limit, the linear Xmax of
0.5 mm is an estimate, see below), ND65-4 and DMA58-PR from Dayton's spec sheets (ND65-4: Fs 89.5 Hz, Qms 5.56,
Mms 2.5 g, Bl 2.68 Tm, Re 3.5 ohm, Sd 15.6 cm2, Xmax 3.5 mm, RMS power handling 15 W, no separate mechanical limit
stated; DMA58-PR: Fs 39.8 Hz, Qms 3.93, Mms 6.7 g, Sd 14.5 cm2, Xmax 7 mm, all "for the passive only with no additional
mass added"). The limiter allows 90 % of Xmax: 3.15 mm for the driver, 6.3 mm for the radiators.

The radiators are used bare: nothing goes on their rods, and the tuning is where the box's air and the two suspensions
put 2 x 6.7 g. The model's added mass for the built-in tunings is zero:

| Box | `SPK` settings | Tuning of the bare radiators (model) | Added mass per radiator (model) |
|---|---|---|---|
| Orb Music, `case/orb-music` | `SPK PROFILE nd65` (built in: 0.59 l, 73.5 Hz) | 73.49 Hz | 0.0 g |
| Cube Music, `case/cube-music` | `SPK PROFILE nd65` (built in: 0.70 l, 69.3 Hz) | 69.29 Hz | 0.0 g |

`SPK?` prints the mass for the current setting. A negative figure means `SPK FB` is set above what the bare radiators
reach in that volume. No mass can be taken off, so the model then takes the radiators' suspensions as stiffer than the
sheet says, by as much as the measured tuning needs. Of the three things that put a real box above its bare tuning
(lighter radiators, stiffer suspensions, less air) this one predicts the most driver travel below the tuning, so the
limiter errs on the safe side whichever it was (host test `spk_fb_above_the_bare_tuning`). `SPK FB` and `SPK VB` refuse
a box that needs suspensions more than twice as stiff as the sheet's: above 83.6 Hz in the Orb Music's 0.59 l, above
79.9 Hz in the Cube Music's 0.70 l. A box measured that high is more likely mis-measured or has less air than set
(`SPK VB`). The tuning rests on the spec sheet alone, and the tolerance set below covers a box that is off it. Measuring
fb (retuning, step 1) makes the box EQ fit and brings back the level the tolerance models cost. The built-in volumes are
the cases' targets: the Cube Music's case comes to 0.70 l net in CAD, the Orb Music's to about 0.58 l (0.572 l, with the
parts' own volumes estimated to about 0.02 l), for which this model gives 74.1 Hz instead of 73.5 Hz (computed at
0.576 l, before the box's lid got its screw bosses; the case's own model moves 0.1 Hz between the two).

Computed (host tests, `dsp_host/build.sh report`), nominal box, full-scale sine from 20 to 1000 Hz at volume 10 on a
1/9-octave grid:

| | driver peak | without the limiter | radiators |
|---|---|---|---|
| orb frs5x | 0.45 mm (Xmax 0.5, estimated; mechanical limit 2) | 1.49 mm | |
| cube frs5x | 0.45 mm | 1.08 mm | |
| orb nd65 (Orb Music), 0.59 l, 73.5 Hz, board amplifier | 2.75 mm (Xmax 3.5) | 5.95 mm | 2.40 mm (Xmax 7) |
| cube nd65 (Cube Music), 0.70 l, 69.3 Hz, board amplifier | 2.88 mm | 6.36 mm | 2.55 mm |
| orb nd65, external amplifier at 9 V | 3.07 mm | 12.31 mm | 3.90 mm |
| orb nd65, external amplifier at 5 V | 2.98 mm | 6.93 mm | 2.79 mm |
| cube nd65, external amplifier at 9 V | 3.02 mm | 13.15 mm | 4.14 mm |
| cube nd65, external amplifier at 5 V | 2.96 mm | 7.40 mm | 2.97 mm |
| nd65, 0.6 l, set to 60 Hz (3.2 g added to each radiator), board / external at 9 V | 2.93 / 3.09 mm | 6.82 / 14.11 mm | 2.99 / 4.52 mm |
| nd65, 0.6 l, set to 75 Hz (above the bare 73.1 Hz), board / external at 9 V | 2.70 / 3.06 mm | 6.14 / 12.70 mm | 2.33 / 3.54 mm |
| nd65, 2.0 l, set to 55 Hz (above the bare 52.1 Hz), board / external at 9 V | 2.83 / 3.15 mm | 7.56 / 15.65 mm | 2.36 / 2.90 mm |

The FRS 5 X stays inside its 2 mm mechanical limit with the amplifier's 4 V, but not inside its linear range: without
the limiter it would reach 1.49 mm (orb) and 1.08 mm (cube), two to three times the estimated 0.5 mm Xmax, so at the top
levels the limiter takes most of the bass boost back. (Before the limiter took the high band's share from the model
instead of a fixed bound, it let the FRS 5 X reach 0.49 mm, past its own 0.45 mm target; it now stops there.) Its band
reaches up to 500 Hz, because with a 350 Hz split the high band alone drove the cone to 0.56 mm at 242 Hz. The 0.5 mm is
an estimate ((3 mm winding - 2.5 mm plate) / 2 = 0.25 mm overhang plus a fringe-field allowance; Visaton publishes only
the mechanical figure): measure it (Klippel, or the excursion where THD at fs reaches 10 %) and correct `FRS5X` in
`speaker_dsp.cpp`. The ND65 needs the limiter even more: without it the boosted range around the tuning would drive the
cone to nearly twice its Xmax at volume 10 on the board's amplifier and to more than three times on the external one.
A 45 + 70 Hz two-tone at volume 10 in the nominal box stays at 1.37 mm (driver) and 1.85 mm (radiators) in the Orb
Music and 1.69 / 2.00 mm in the Cube Music on the board's amplifier; on the external amplifier at 9 V at 2.42 / 3.25 mm
and 2.78 / 3.20 mm. The worst box of the tolerance set reaches 3.19 / 3.34 mm (orb) and 3.20 / 3.43 mm (cube) there, at
any volume.

**If the real box is off its tuning.** The limiter works from a model, and the real box differs from it. The design
therefore covers a written-down tolerance set, 33 boxes: the nominal one; radiator moving mass -10 % and +10 %; radiator
suspension stiffness -20 % and +20 %; driver suspension stiffness -20 % and +20 %; 0.05 l less and more air; and every
combination of two of these four (24 pairs). For each amplifier and rail the design checks, with the model, how far
every box of the set would move under full-scale sines from 20 to 400 Hz, and adds tolerance boxes to the limiter's
bank (up to three, each time the one that lowers the worst case most) until the worst box stays at or under 95 % of
Xmax. On the board's amplifier the ceiling keeps every box short of that with the nominal model alone (and at 4 V and
below on the external one), so these play as the nominal design. On the external one
at 9 V the bank is [nominal], [radiators -10 %, radiator suspensions +20 %] and [radiators +10 %, driver suspension -20 %]
in the Orb Music, [nominal], [radiators -10 %, radiator suspensions +20 %] and [driver suspension -20 %, 0.05 l more air]
in the Cube Music (`SPK?` names them). Computed: the chain designed for the built-in tuning, the box really different,
full-scale sines on a 1/12-octave grid from 20 to 400 Hz at volume 10:

| The real box | Orb Music at | board amplifier: driver / radiators | external, 9 V: driver / radiators | Cube Music at | board amplifier | external, 9 V |
|---|---|---|---|---|---|---|
| as the spec sheet says | 73.5 Hz | 2.69 / 2.42 mm | 3.11 / 3.80 mm | 69.3 Hz | 2.88 / 2.55 mm | 3.07 / 4.18 mm |
| radiators 10 % lighter | 77.5 Hz | 2.71 / 2.28 | 3.13 / 4.03 | 73.0 Hz | 2.87 / 2.41 | 3.12 / 4.40 |
| radiators 10 % heavier | 70.1 Hz | 2.63 / 2.53 | 3.05 / 3.49 | 66.1 Hz | 2.84 / 2.69 | 2.97 / 3.77 |
| radiator suspensions 20 % softer | 71.3 Hz | 2.64 / 2.53 | 3.05 / 3.58 | 67.0 Hz | 2.83 / 2.68 | 2.96 / 3.91 |
| radiator suspensions 20 % stiffer | 75.6 Hz | 2.72 / 2.31 | 3.15 / 3.97 | 71.6 Hz | 2.87 / 2.43 | 3.13 / 4.36 |
| driver suspension 20 % softer | 73.5 Hz | 2.79 / 2.38 | 3.23 / 3.79 | 69.3 Hz | 3.03 / 2.51 | 3.17 / 4.18 |
| driver suspension 20 % stiffer | 73.5 Hz | 2.56 / 2.42 | 2.96 / 3.81 | 69.3 Hz | 2.67 / 2.56 | 2.91 / 4.18 |
| 0.05 l less air | 75.9 Hz | 2.73 / 2.34 | 3.16 / 3.84 | 71.1 Hz | 2.90 / 2.49 | 3.11 / 4.24 |
| 0.05 l more air | 71.4 Hz | 2.67 / 2.48 | 3.09 / 3.73 | 67.7 Hz | 2.87 / 2.60 | 3.04 / 4.09 |
| worst pair: radiator suspensions 20 % stiffer, driver suspension 20 % softer | 75.6 Hz | 2.84 / 2.26 | 3.29 / 3.92 | 71.6 Hz | 3.07 / 2.39 | 3.28 / 4.32 |
| worst of all 33 boxes | | 2.84 / 2.66 | 3.29 / 4.10 | | 3.07 / 2.82 | 3.28 / 4.44 |

Every box of the set stays inside the driver's 3.5 mm and the radiators' 7 mm, on the board's amplifier and on the
external one at every rail the staging uses (2.5 to 9 V in 0.5 V steps) and every volume, also for the two-tone; the
host tests check each of these. So the external amplifier needs no measurement before playing loud. What the safety
costs, computed with the external amplifier at 9 V against the nominal-only limiter of the previous version: nothing
at the tuning (83.3 dB SPL in the Orb Music, 83.6 dB in the Cube Music, the amplifier's ceiling binds there), 1.5 dB at
60 Hz in the Orb Music (74.7 to 73.2 dB) and 2.3 dB in the Cube Music (77.7 to 75.4 dB), 0.6 and 0.7 dB at 50 Hz. From
70 Hz up nothing changes. Measuring fb and setting `SPK FB` does not take the tolerance models out (the set describes
the parts, not the measurement), but the box EQ then fits the real box.

Electrical response of the music path in the Orb Music (nd65, 0.59 l, 73.5 Hz), relative to 1 kHz (small signal; the
box adds its own roll-off around the tuning, which the EQ fills in down to the 66 Hz target):

| Hz | 30 | 40 | 50 | 60 | 70 | 80 | 100 | 150 | 200 | 500 |
|---|---|---|---|---|---|---|---|---|---|---|
| volume 10 | -22.5 | -11.0 | -0.3 | +4.1 | +2.5 | +1.4 | +0.1 | -1.6 | -1.2 | -0.1 |
| volume 7 | -22.4 | -10.8 | +0.1 | +4.5 | +3.0 | +1.9 | +0.7 | -1.2 | -1.0 | -0.1 |
| volume 1 | -19.5 | -6.6 | +5.4 | +10.7 | +9.7 | +8.9 | +7.7 | +4.5 | +3.3 | +0.8 |

## Gain staging (ES8311 -> NS4150B)

The board's own amplifier: the only one on the compact Orb and Cube, and the fallback on the Music devices.

- ES8311 full-scale output: 0.9 x AVDD / 3.3 Vrms (datasheet rev 10, "Full Scale Output Level"), AVDD 3.3 V. The
  datasheet does not say whether that is per output pin or between OUTP and OUTN; the profiles take the louder reading,
  0.9 Vrms per pin = 1.8 Vrms differential, so that the limits err on the safe side.
- NS4150B gain: internal 240 kOhm feedback over the external input resistor (Nsiway NS4150B datasheet V1.1, gain
  setting: Av = 240k / Rin). Waveshare's XC schematic (3.4C; the 4B uses the same audio circuit) has 150 kOhm
  (R102/R103) and 0.1 uF: Av = 1.6 (+4.1 dB), input high-pass 10.6 Hz.
- So digital full scale with the DAC volume at 0 dB is 1.8 x 1.6 x 1.414 = **4.07 V peak** at the speaker.
- NS4150B at 5 V: 2.0 W into 4 ohm at 1 % THD (4.0 V peak), 1.3 W into 8 ohm (4.6 V peak), 2.8 / 1.7 W at 10 %.
  With the ceiling at -1 dBFS the peak is 3.63 V: 1.9 W of sine into the ND65's 3.5 ohm, 0.86 W into the FRS 5 X.
  Peak current into the ND65 is about 1.0 A. The NS4150B's over-current protection is for shorts (output to VDD, or
  output to output) and is not reached by a 3.5-4 ohm voice coil at these levels; it latches until power is cycled.
  Music averages 10-15 dB below its peaks, so the amplifier stays far below its thermal limit (90 C/W, SOP8).
- The DAC volume is fixed at the profile's `dacGainDb` (0 dB). The ten volume levels are digital: -50, -43, -36, -29,
  -23, -17, -12, -8, -4, 0 dB (default level 6, -17 dB). They used to be the DAC volume (ES8311 0-100 scale 35..90):
  -51.5 to +19 dB in 7.5 dB steps, and the top two levels (+10 and +19 dB) clipped the DAC's digital stage and then the
  amplifier. 16-bit samples at -50 dB still leave the quantisation noise around 60 uV at the speaker, below the
  amplifier's own noise.

**Check on hardware** (once per board type): `SPK MODE flat`, `VOL 10`, `SPK TONE 1000 -6 10`, and measure the AC
voltage across the speaker terminals with a true-RMS meter through a simple RC low-pass (1 kOhm in series, 10 nF
across the meter: corner 16 kHz, so the 1 kHz tone passes and the PWM carrier does not; the NS4150B output is
filterless PWM). Expect 4.07 x 0.5 / 1.414 = 1.44 Vrms. If it reads about half (0.72 V), the datasheet means
0.9 V differential: set `SPK DACGAIN 6` (up to 5 dB more output, still under the amplifier's clip point with the
-1 dBFS ceiling) and update `VFS` and `dacGainDb` in `speaker_dsp.cpp` for good.

## External amplifier (TAS2780 on a 9 V rail)

The board's NS4150B clips at about 4 V peak: 1.9 W of sine into the ND65-4. The Music devices can take a second
amplifier, Pimoroni's "Audio Amp Module for Yukon" (PIM689) with TI's TAS2780, on a 9 V rail from a USB-C PD trigger
board; a 5 V buck converter feeds the Waveshare board from the same rail. It is optional. Without the kit the device is
wired and plays as before (5 V into the board, the speaker on the board's speaker header).

**Selection.** `SPK AMP auto` (the default) looks for the chip at I2C address 0x38 at start. An acknowledge alone does
not count: seven registers must read as the datasheet's reset values say, so another part at 0x38 is not taken for the
amplifier. The look only reads. The one exception is a device whose page register reads 1 or FDh (a TAS2780 that a
restart caught in the middle of its set-up) and whose registers on that page read like a TAS2780's: it gets its page
register set back to 0 before the check. A foreign device that happens to match that gets one write to its register
0; any other device is never written to. If it is there and takes its setup, it plays: the NS4150B's enable pin stays low and the chain is staged for
the TAS2780. Otherwise the board's amplifier plays exactly as before. `SPK AMP int` never looks; `SPK AMP ext` also
accepts a device whose registers read differently, and falls back with one log line if nothing answers. The setting is
stored in NVS (`spk` / `amp`, not per profile) and takes effect after a restart: the amplifier is set up around the
start of I2S, and the speaker hangs on one of the two.

**Wiring** (the case pages have the build; module header names as Pimoroni prints them):

| Module | Orb Music, header J8 (2 x 20) | Cube Music, header P3 (2 x 7, 2.0 mm) |
|---|---|---|
| BCLK | GPIO2, pin 19 | GPIO2, pin 7 |
| FSYNC | GPIO3, pin 21 | GPIO3, pin 9 |
| DIN | GPIO4, pin 24 | GPIO4, pin 11 |
| SDA / SCL | GPIO7, pin 37 / GPIO8, pin 35 | GPIO7, pin 3 / GPIO8, pin 5 |
| 3V3 (bridged to ENABLE on the module) | pin 23 | pin 1 |
| GND | pin 22 | pin 4 |
| V+ / GND | the 9 V rail | the 9 V rail |

J8 is counted the way Waveshare's schematic counts it, not the way a Raspberry Pi header is: go by the GPIO names on
the silk. The module's DOUT, INT and THERM pins stay open.

**The same I2S bus.** The amplifier gets the codec bus's bit clock, word clock and data, not a second stream: after
I2S starts, the firmware reads from the GPIO matrix which output signals drive the codec's BCK, LRCK and DOUT pads and
connects the same three signals to GPIO2, 3 and 4 as well (the matrix lets one signal feed several pads). So the
amplifier plays sample-exact with what the ES8311 would have played and with the microphone clock, there is no second
DMA stream and no extra CPU time, and the latency figure above stands. The pins are touched only when the amplifier is
in use. The [TAS2780](https://www.ti.com/lit/ds/symlink/tas2780.pdf) takes the first 16-bit slot and finds the
sample rate itself. The default frame has 64 bit clocks with the same sample in slots 0 and 2, and zeros in
slots 1 and 3. The stereo fallback sends the sample twice in 32 bit clocks.

**Gain staging in volts.** The TAS2780's amplifier level is set to 15.5 dBV (`AMP_LEVEL_DBV` in `tas2780_regs.h`: the
same constant gives the register value, CHNL_0 = 92h with the output stage on PVDD, and the volts the chain is staged
for; the host tests check the encoding against the datasheet's table), which is its rms output for a full-scale
sine: 5.957 Vrms, **8.42 V peak** at digital full scale, with its digital volume at 0 dB. That gain does not depend on
the supply, and the ES8311's DAC volume is not in this path (`SPK DACGAIN` has no effect). With the ceiling at -1 dBFS
the peak is 7.51 V: **8.1 W of sine into the ND65-4's 3.5 ohm** (7.0 W into 4 ohm), 2.15 A peak. That is the power
ceiling at any supply voltage, about half the driver's 15 W rating; the chain also refuses any ceiling whose sine would
pass the driver's rated power (5 W for the FRS 5 X). All the limits of the chain (excursion model, ceiling) are in
volts, so they move with the amplifier by themselves.

**The supply rail.** How much of the 8.42 V comes out unclipped depends on PVDD (datasheet 8.4.2.3): the peak is
PVDD x RL / (RL + RFET + wiring) = 0.909 x PVDD for 3.5 ohm against 0.25 ohm of output FETs and 0.1 ohm of wire; with
7 % kept for supply tolerance and sag the chain allows **0.845 x PVDD**. At 9 V that is 7.61 V, so the 7.51 V ceiling
stands. On less, the ceiling comes down to 0.845 x PVDD and the music and speech gains by the same number of dB, so a
weak supply makes the whole device quieter instead of pushing everything into the peak limiter. Above 9 V nothing
changes.

| Rail | Ceiling | Sine power into 3.5 ohm | Music / speech gain |
|---|---|---|---|
| 9 V and more | -1.0 dBFS = 7.51 V peak | 8.05 W | -4.0 / -3.0 dB (the profile's) |
| 8 V | -1.9 dBFS = 6.76 V | 6.53 W | -4.9 / -3.9 dB |
| 7 V | -3.1 dBFS = 5.91 V | 5.00 W | -6.1 / -5.1 dB |
| 6 V | -4.4 dBFS = 5.07 V | 3.67 W | -7.4 / -6.4 dB |
| 5 V | -6.0 dBFS = 4.23 V | 2.55 W | -9.0 / -8.0 dB |

The firmware reads PVDD from the chip's own converter once at start, with the amplifier up and muted, and then every
3 s, but only after a second without sound: the rail sags under load, and a reading taken then would retune the device
to its own music. Readings are rounded to 0.5 V; the chain is restaged when a new step shows in two readings in a row
and lies more than 0.35 V from the staged value. If PVDD cannot be read, 9 V is assumed and `SPK?` says so.

**If the PD trigger falls back to 5 V**, the 5 V row predicts the amplifier's digital settings only.
The buck converter can leave the display board below 5 V. The TAS2780 also makes its own VBAT1S supply from
PVDD and shuts down when that falls below 4 V (datasheet 6.5). Verify the [9 V supply and jumper settings](hardware.md#music-power)
before connecting either load. For plain 5 V operation use the board's own amplifier without the kit.

**The chip's own protections.** Over-current and over-temperature shutdown and the power-stage temperature detection
stay on, as after reset. Thermal foldback is switched on: from 115 C die temperature the chip turns the level down by
up to 9 dB instead of running into its 142 C shutdown. PVDD under-voltage lockout is on at 3.1 V. The supply tracking
limiter and brown-out prevention stay off: the chain already stages its level for the measured rail, and a second gain
rider behind the peak limiter, with time constants of its own, would only pump. The noise gate is off, because it
switches the output stage off in silence, which is when the rail is measured. Interrupts are masked (the IRQ pin is
not connected); every 3 s the firmware reads the latched fault registers, logs a new fault once, and after one that
stopped the output stage (over-current, over-temperature, a supply fault) puts the chip through software shutdown and
back, as the datasheet prescribes. Mute (`output_silenced()`) uses the chip's mute mode.

**Set-up checks and restarts.** A dip on the chip's 1.8 V AVDD resets every register at once (datasheet 8.6), and the
reset values would play 5.5 dB hotter than the chain is staged for, on a supply arrangement the module does not have.
So the firmware never lets the output stage out of software shutdown (at start, on unmute, after a fault) before 16
set-up registers read back as written, and reads them back every 3 s as well: the gain, the supply mode, the audio
format, the noise gate, the interrupt masks and the under-voltage threshold. A reset cannot pass the check (the gain
and supply registers differ from their reset values). A chip that lost its set-up gets the whole set-up again, then
goes back to the mute state last asked for; a chip stopped by a fault is restarted as above. Restarts back off: the
second waits 3 s after the first, then 6, 12 and 24 s. If the trouble is still there 48 s after the fifth, the
firmware gives up: the chip stays in software shutdown and the speaker silent until the next playback start (one more
round of five) or a power cycle. Ten minutes without trouble forget the count. `SPK?` shows the restarts since start,
the tries used, and whether it gave up.

**Computed output.** Highest sine level the box can give within the amplifier's ceiling, 90 % of the driver's Xmax
and 90 % of the radiators' Xmax for every model of the excursion limiter's bank (the tolerance models cost level at 60
Hz and below on the external amplifier, above): lumped model, dB SPL at 1 m in a half space (82.2 dB for the ND65-4 at 2.83 V in its
passband), no room, no baffle step, no power compression. "Old build" is the box before this change: two ND65-PR with
5.3 g added to each, 74 Hz (orb) and 70 Hz (cube), board amplifier.

| Orb Music, Hz | old build | new radiators, board amplifier | external, 9 V | external, 5 V |
|---|---|---|---|---|
| 50 | 57.1 (amplifier) | 60.8 (amplifier) | 60.9 (driver) | 60.8 (driver) |
| 60 | 69.7 (amplifier) | 71.4 (amplifier) | 73.2 (driver) | 72.7 (amplifier) |
| 70 | 76.5 | 76.9 | 83.0 (driver) | 78.2 |
| at the tuning (74 / 73.5 Hz) | 77.8 | 77.9 | 84.3 | 79.3 |
| 80 | 79.1 | 79.3 | 85.6 | 80.6 |
| 100 | 81.2 | 81.4 | 86.8 (driver) | 82.8 |
| 150 | 82.7 | 82.8 | 89.2 | 84.2 |
| 200 | 82.5 | 82.6 | 88.9 | 83.9 |
| 500 | 81.6 | 81.6 | 87.9 | 83.0 |
| 1000 | 81.5 | 81.5 | 87.8 | 82.8 |

| Cube Music, Hz | old build | new radiators, board amplifier | external, 9 V | external, 5 V |
|---|---|---|---|---|
| 50 | 58.9 (amplifier) | 62.6 (amplifier) | 62.8 (driver) | 62.7 (driver) |
| 60 | 71.8 (amplifier) | 73.3 (amplifier) | 75.5 (driver) | 74.7 (amplifier) |
| 70 | 77.7 | 78.0 | 84.3 | 79.3 |
| at the tuning (70 / 69.3 Hz) | 77.7 | 77.8 | 84.1 | 79.1 |
| 80 | 79.4 | 79.6 | 85.8 (driver) | 80.9 |
| 100 | 81.0 | 81.2 | 86.0 (driver) | 82.5 |
| 150 | 82.3 | 82.4 | 88.7 | 83.7 |
| 200 | 82.2 | 82.2 | 88.6 | 83.6 |
| 500 | 81.6 | 81.6 | 87.9 | 82.9 |
| 1000 | 81.4 | 81.4 | 87.8 | 82.8 |

Where nothing is noted the amplifier's ceiling is the limit. The external amplifier at 9 V adds 6.3 dB wherever the
amplifier was the limit (7.51 V against 3.63 V); at 60 Hz and below, and at some frequencies up to 100 Hz, the
driver's excursion takes over, and the radiators never do. The new radiators change nothing in the mid-band on the
same amplifier, and give 1.7 dB (orb) and 1.5 dB (cube) more at 60 Hz and 3.7 dB more at 50 Hz.

What the running chain puts out for a full-scale sine on the music path at volume 10 (the voicing with its -4 dB
music gain, both limiters), Orb Music: volts peak at the speaker, level from the model, driver / radiator excursion:

| Hz | board amplifier | external, 9 V | external, 5 V |
|---|---|---|---|
| 50 | 2.49 V, 57.5 dB, 2.04 / 1.42 mm | 3.68 V, 60.9 dB, 3.01 / 2.10 mm | 2.90 V, 58.9 dB, 2.37 / 1.65 mm |
| 60 | 3.63 V, 71.4 dB, 2.24 / 2.42 mm | 4.47 V, 73.2 dB, 2.74 / 2.96 mm | 4.23 V, 72.7 dB, 2.60 / 2.81 mm |
| 70 | 3.42 V, 76.4 dB, 0.83 / 1.95 mm | 7.06 V, 82.7 dB, 1.71 / 4.04 mm | 3.98 V, 77.7 dB, 0.96 / 2.27 mm |
| 73.5 (tuning) | 3.24 V, 77.0 dB, 0.60 / 1.65 mm | 6.70 V, 83.3 dB, 1.24 / 3.41 mm | 3.77 V, 78.3 dB, 0.70 / 1.92 mm |
| 80 | 3.00 V, 77.6 dB, 0.75 / 1.19 mm | 6.21 V, 83.9 dB, 1.55 / 2.47 mm | 3.49 V, 78.9 dB, 0.87 / 1.39 mm |
| 100 | 2.59 V, 78.5 dB, 1.12 / 0.49 mm | 5.35 V, 84.8 dB, 2.32 / 1.01 mm | 3.01 V, 79.8 dB, 1.30 / 0.57 mm |
| 150 | 2.14 V, 78.2 dB, 0.71 / 0.09 mm | 4.42 V, 84.5 dB, 1.47 / 0.18 mm | 2.49 V, 79.6 dB, 0.83 / 0.10 mm |
| 200 | 2.23 V, 78.3 dB, 0.45 / 0.03 mm | 4.61 V, 84.6 dB, 0.92 / 0.05 mm | 2.60 V, 79.6 dB, 0.52 / 0.03 mm |
| 500 | 2.53 V, 78.5 dB, 0.08 / 0.00 mm | 5.24 V, 84.8 dB, 0.16 / 0.00 mm | 2.95 V, 79.8 dB, 0.09 / 0.00 mm |
| 1000 | 2.56 V, 78.4 dB, 0.02 / 0.00 mm | 5.29 V, 84.7 dB, 0.04 / 0.00 mm | 2.98 V, 79.8 dB, 0.02 / 0.00 mm |

The Cube Music's rows are within 0.2 dB of these from 100 Hz up, 0.5 dB higher at 80 Hz and 1 to 5 dB higher from 50
to 70 Hz (its box is tuned lower); `./build.sh report` prints them.

**Check on hardware** (once per build, before anything loud). Take the speaker off the module's screw terminal or
expect a loud tone (2.5 W). `SPK MODE flat`, `VOL 10`, `SPK TONE 1000 -6 10`, and measure the AC voltage across the
module's speaker terminals with a true-RMS meter through the same RC low-pass as for the board's amplifier (1 kOhm in
series, 10 nF across the meter; the TAS2780's output is filterless PWM too). Expect 8.42 x 0.501 / 1.414 =
**2.98 Vrms** on a 9 V rail. With the chain staged for 5.0 V the tone sits just under the ceiling and reads the same
(`flat` has no music gain); staged lower, it reads 0.845 x the staged rail / 1.414 (2.69 Vrms at 4.5 V). Then
`SPK?`: the amplifier line should name the TAS2780 and "found", a rail near 9 V, 64 bit clocks per frame (32 in stereo) at
44.1/48 kHz, a temperature near the room's, and no faults. If the reading is 1.44 Vrms at the board's speaker header
instead, the board's amplifier is playing: `SPK?` says why. If `SPK?` reports no valid I2S clocks, check the BCLK and
FSYNC wires; if the rail reads near 0 V, the amplifier has no supply.

Not verified on hardware, and to be confirmed with that check: the register setup as a whole (written from the
datasheet, `tas2780_regs.h` names the section for every value), the set-up read-back and the restart after a register
reset or a fault (written from the datasheet, tested only as data on the host), the identity check against real silicon, the mirrored
I2S signals on GPIO2 to 4 and their signal quality over the wires (across the hinge on the Cube Music), the PVDD
reading and its scale, the behaviour at 5 V, clicks at start, mute and restart, and the power-up order (the module's
enable pin rises with 3V3 while the 9 V rail is already there).

## ES8311 hardware EQ and DRC: not used

The ES8311's DAC has one **first-order** equalizer (low- or high-pass; registers 0x37-0x43, user guide rev 1.11
section 11.4) and a **DRC** that watches the peak level in a window and moves the DAC volume between a minimum and a
maximum level (registers 0x34-0x35; when it is on, DAC_VOLUME becomes its maximum gain). That is a level rider: no
parametric bass EQ, no high-pass steeper than 6 dB/octave, no look-ahead, nothing that knows about excursion, and the
EQ coefficients need Everest's own tool. The P4 has a single-precision FPU, so the chain runs in float biquads on the
CPU: Direct Form I (good with float at low f/fs; the tests run 40 Hz Q 1.3 high-passes against the analytic response
to 0.05 dB), fixed latency, and exact control over every stage. The register path stays in `es8311_init()`: DAC EQ
bypassed, DRC off.

## CPU, memory and the other tasks

- 13 biquad sections per sample for frs5x, 15 for nd65 on the board's amplifier and 25 for nd65 on the external one
  at 9 V, when speech and music play at the same time (4, 6 and 16 of them the excursion limiter's models: each model
  of the bank runs on both bands), plus the two look-ahead gain computers and the delay lines. Espressif's esp-dsp
  benchmark puts a float biquad in plain C at 21 cycles per sample on the P4 at -O2 (`speaker_dsp.cpp` is built at
  -O2). Scaled from the host timings (19.5 ns per sample for nd65 before the bank, 21.9 ns on the board's amplifier and
  30.5 ns on the external one now), the chain is about 470 cycles per sample on the board's amplifier and about 650 on
  the external one: 23 to 31 M cycles/s, **about 6 to 8 % of one 400 MHz core**. `SPK?` prints the measured cycles
  per sample (running mean and maximum) on the device.
- It runs in `play_task` on core 0 (priority 5), which already did the upsampling and EQ. The mic task, the wake word
  (esp-sr on core 1) and Home Assistant are on core 1 and do not share it. LVGL (core 0, priority 4) loses those 6 to
  8 % while sound plays.
- Four-slot output adds 3,840 bytes to the chain's stereo buffer in PSRAM. The microphone task has an 8 KB
  stack and uses three aligned buffers of one canceller chunk each. `AUDIO?` shows the stack margin after
  100 cancelled chunks. The speaker processing estimates above exclude the canceller.
- The chain, its designs and the block buffers use about 39 KB in PSRAM with four slots. Designing a radiator profile (at start,
  and on every `SPK` change or rail step) borrows another 17 KB from the heap while it picks the
  limiter's models; without it the design is refused and the chain stays silent rather than unprotected. Internal RAM (.dram0 data + bss) is
  about 4 KB smaller than the main build before this change: the old 16-bit output buffers are gone.

## Serial commands (USB)

| Command | What it does |
|---|---|
| `SPK?` | Profile, box and tuning (and the radiators' added mass), the amplifier in use and why (found, forced, not found), with the external one also the measured rail and the rail the chain is staged for, the amplifier's temperature, the clocks it sees, its faults since the last `SPK?`, its restarts and whether the firmware gave up on it; gain staging (full scale and ceiling in volts, watts and dB SPL from the model, music and speech gain), protection and the excursion limiter's box models, fitted EQ, loudness now, PEQ, volume, the lowest limiter gains since the last `SPK?`, cycles per sample, latency, and the model's SPL and excursion at a few frequencies |
| `SPK PROFILE frs5x` / `SPK PROFILE nd65` | Choose the speaker; stored in NVS; takes effect at once |
| `SPK AMP auto` / `int` / `ext` | Which amplifier plays: `auto` (default) uses the TAS2780 when it is found, `int` always the board's, `ext` the TAS2780 even if its registers read differently. Stored in NVS; takes effect after a restart. `SPK AMP` alone shows the setting |
| `SPK MODE full` / `flat` / `raw` | `flat`: the music path without voicing (no box EQ, loudness, music gain or PEQ) but with all the protection, for measuring the speaker; `raw`: no filters at all, only the peak limiter, volume capped at -20 dB. Not stored: a reboot is back to `full` |
| `SPK FB <Hz>` | Radiator box tuning (nd65 only, 30-150 Hz). The high-pass, the EQ target and the excursion models follow it. Refused above what the model takes in the set volume (83.6 Hz in the Orb Music's 0.59 l, 79.9 Hz in the Cube Music's 0.70 l; see Profiles) |
| `SPK VB <litres>` | Net box volume. Refused when the set tuning would then be above what the model takes |
| `SPK DACGAIN <dB>` | Fixed ES8311 DAC volume (gain staging). No effect with the external amplifier; the reply says so |
| `SPK PEQ <1-6> <pk|ls|hs|lp|hp> <Hz> <Q> <dB>` / `SPK PEQ <1-6> off` | Measured correction bands (both sources) |
| `SPK RESET` | This profile's FB, VB, DACGAIN and PEQ back to the built-in values |
| `SPK TONE <Hz> <dBFS> [s]` | Sine on the music path |
| `SPK SWEEP <dBFS> [s] [from Hz] [to Hz]` | Exponential sweep on the music path (default 20 Hz-20 kHz, 10 s) |
| `SPK STOP` | Ends a tone or sweep |
| `AUDIO?` | Also names the amplifier and the speaker profile |

`FB`, `VB`, `DACGAIN` and `PEQ` are stored per profile (NVS namespace `spk`, keys `<profile>.fb` etc.), so switching
between profiles keeps each one's tuning. `AMP` is stored once for the device (key `amp`).

## Retuning after measuring

1. **Box tuning (Orb Music, Cube Music).** `SPK PROFILE nd65` is enough: 0.59 l and 73.5 Hz (orb), 0.70 l and
   69.3 Hz (cube) are built in. Then check fb on the built box with an impedance sweep (the minimum between the two
   peaks) and set `SPK FB` to the measured value. This is not needed for safety (the excursion limiter covers a box
   that is off its tuning, see Profiles), but the box EQ then fits the real box. A reading above what `SPK FB` takes
   usually means the measurement or the volume is off.
2. **Gain staging.** The meter check for the amplifier in use, once.
3. **Frequency response.** Measure in the room where it stands (REW or similar) with `SPK MODE full`, volume 7,
   `SPK SWEEP -12 10`. Correct broad deviations only (1/6-octave smoothing, nothing narrower than Q 4, cuts rather than
   boosts) with `SPK PEQ`. To see the speaker without the voicing, use `SPK MODE flat`.
4. **Bass at full volume.** Play bass-heavy music at volume 10 and read `SPK?`: "least gain ... bass" says how far the
   excursion limiter went (-6 dB is normal on the ND65 at the top on the board's amplifier, more on the external
   one). If the cone still slaps or the radiators rattle,
   lower `xmaxUse` in the profile (0.9) or the box EQ's `maxBoostDb`; if it never limits and sounds thin, the model is
   too cautious for this box (check `VB` and `FB` first).
5. **Make it the default.** Copy the PEQ bands into the profile's `peq` table in `speaker_dsp.cpp` (per board and
   driver), run `firmware/openhomehub/dsp_host/build.sh` and `SPK RESET` on the device.

## Host tests

`firmware/openhomehub/dsp_host/build.sh` builds `speaker_dsp.cpp` with clang and runs 23 tests (2978 checks, about
25 s): RBJ designs against their analytic values and the float Direct Form I against them down to 20 Hz; the LR4 split
summing to an allpass; the digital excursion filters against the analog model (within 0.2 dB, 20 Hz-2 kHz, for the
limiter's bank and all 33 boxes of the tolerance set, fourteen box and amplifier variants); the box EQ fit (within
0.75 dB of the target above 1.25 x target for 18 of 19 profile and tuning combinations; 0.88 dB at 1.5 l/60 Hz); the
responses of every preset at volumes 1, 4, 7 and 10 (loudness present for music, absent for speech, speech cut below
the music response at 50 Hz, the high-pass well down half an octave below its corner); driver and radiator excursion
at volume 10 for full-scale sines from 20 to 1000 Hz, below Xmax, the limiter's models at its target within 1 %, and
no sample above the ceiling; the peak limiter against clipped noise, square bursts and clicks; the look-ahead gain
never late (200 000 random steps for four window lengths, and the bass limiter's with its hold); no NaN, no
subnormals, and exact zeros 20 s into silence after full-scale int16 noise in every mode; every section stable over fb
40-100 Hz, Vb 0.1-4 l and random PEQ (11 856 sections); constant latency; a 50 dB volume step without zipper; and the
CPU time per block. The excursion, peak limiter, silence and stability tests run for every built-in profile on the
board's amplifier and for both Music boxes staged for the external amplifier at 9 V and at 5 V.

Ten tests belong to the Music boxes: the DMA58-PR's data against the spec sheet (including the Cms, Rms, Vd and Vas
the sheet derives from them) and both tunings with no added mass (within 0.1 g, the tuning recomputed independently in
the test); the amplifier staging (the board's amplifier bit for bit as before; the external one 8.42 V at full scale
and a 7.51 V ceiling at 9 V, the same at 12 and 20 V, 0.845 x the rail and gains down by the same dB at 5 V, never
louder on a weaker rail); the sine power at the ceiling within the driver's rating for every profile, amplifier, rail
and DAC volume; the capability table; the chain's output table; the tolerance set (all 33 boxes, full-scale sines from
20 to 400 Hz on a 1/12-octave grid at volume 10, on the board's amplifier and on the external one at every rail from
2.5 to 9 V in 0.5 V steps: driver and radiators within Xmax, the nominal box and the bank within the limiter's target,
which the external amplifier at 9 V also reaches); every volume (levels 1 to 9, the board's amplifier and the external
one at 9, 7, 5 and 3 V, all 33 boxes); the 45 + 70 Hz two-tone (every rail, every level, all 33 boxes); `SPK FB` above
the bare tuning (the model follows the setting, each of the three causes combined with the tolerance set stays within
Xmax, the refusal starts at `PR_STIFF_MAX`); and the TAS2780's register values (the CHNL_0 level table of the datasheet,
92h for 15.5 dBV, the value written equal to what the chain is staged for, INIT_0 C8h with the output stage on PVDD,
every set-up register read back, a register reset caught, the identification registers never written).
`./build.sh report` prints the tables this page quotes.

## Sources

- Robert Bristow-Johnson, Audio EQ Cookbook (W3C Audio EQ Cookbook note): biquad formulas for peak, shelves, low-,
  high-, band- and allpass.
- Richard H. Small, "Passive-Radiator Loudspeaker Systems", JAES 22 (1974), parts 1 and 2: the lumped driver, box and
  radiator equations behind `model_at()` and the excursion filters.
- Siegfried Linkwitz, "Active Crossover Networks for Noncoincident Drivers", JAES 24 (1976): LR4 low + high = allpass.
- Angelo Farina, "Simultaneous Measurement of Impulse Response and Distortion with a Swept-Sine Technique", AES 108th
  Convention (2000): the exponential sweep of `SPK SWEEP`.
- Dayton Audio ND65-4 spec sheet (Parts Express 290-204) and DMA58-PR spec sheet (295-593,
  daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf); ND65-PR spec sheet (290-205)
  for the old build in the comparison; Visaton FRS 5 X 8 ohm product data (visaton.de, art. 2235: rated power 5 W).
- Texas Instruments TAS2780 datasheet SLOSE75B (revised March 2023, ti.com/lit/ds/symlink/tas2780.pdf): amplifier level
  and clipping (8.4.2.3), supply modes (8.4.2.6, 11.1), SAR converter (8.4.3), faults (8.6), register map (8.9),
  initialisation (10.1, 10.4). Pimoroni PIM689 schematic (how ADDR, VBAT1S, SDZ, SDOUT and IRQZ are wired).
- Everest ES8311 datasheet rev 10 (full-scale output) and user guide rev 1.11 (DAC volume 0x32, DRC 0x34/0x35, DAC EQ
  0x37-0x43); Nsiway NS4150B datasheet V1.1 (gain 240k/Rin, output power, protection); Waveshare
  ESP32-P4-WIFI6-Touch-LCD-XC schematic (R102/R103 150 kOhm, C143/C149 0.1 uF; header J8) and
  ESP32-P4-WIFI6-Touch-LCD-4B schematic (header P3).
- Espressif ESP32-P4 Technical Reference Manual, IO MUX and GPIO matrix: one peripheral output on several pads.
- Espressif esp-dsp benchmarks (`docs/esp_bm_results.csv`): dsps_biquad_f32 on the ESP32-P4.
