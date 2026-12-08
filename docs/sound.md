# Sound: the speaker chain on the P4 boards

The orb and the cube (Waveshare ESP32-P4 3.4C and 4B) play everything through one processing chain in
`firmware/openhomehub/speaker_dsp.cpp`, set up for the speaker that is fitted. The same firmware image runs the compact
Orb and Cube (Visaton FRS 5 X) and the Orb Music and Cube Music (Dayton ND65-4 with two ND65-PR passive radiators): the
**speaker profile** is chosen at runtime, stored in NVS and set over USB. The minis (Waveshare ESP32-S3-CAM: the
same ES8311 codec and NS4150B amplifier, a Visaton BF 32) play through a simpler path in `audio.cpp`, a digital gain
and a soft limiter, and are not affected.

## The chain

```
speech 24 kHz (relay replies, chimes, alarms, TONE)
  -> 2x upsampler -> speech voicing: high-pass, presence shelf, gain ----------+
music 48 kHz (AirPlay ALAC/AAC, SPK TONE / SWEEP)                               |
  -> music voicing: box EQ (fitted), loudness band, gain ----------------------+-> mix
mix -> PEQ (measured corrections, 6 bands) -> protective high-pass (Butterworth, 4th order)
    -> volume (digital, -50..0 dB) -> Linkwitz-Riley 4 split at the bass crossover
    -> bass band x gain from the excursion limiter (look-ahead 5 ms)
    -> peak limiter (look-ahead 1.3 ms, ceiling -1 dBFS) -> 16 bit -> ES8311 (fixed DAC volume) -> NS4150B -> speaker
```

- **Presets by source.** Speech and music are separate inputs, each with its own voicing, so the preset follows the
  source without switching: a reply over ducked AirPlay music gets the speech voicing while the music under it keeps
  the music voicing. Speech is clear and has no bass extension or loudness; music gets the box EQ and loudness.
- **Protective high-pass.** 4th-order Butterworth. On a passive-radiator box it sits at 0.8 x the tuning (59 Hz for
  the Orb Music's 74 Hz): below the tuning the radiators and the driver go out of phase, the output falls at 24 dB/octave and the
  driver loses the air load and over-excurses. On the closed FRS 5 X boxes it is at 120 Hz (orb) and 140 Hz (cube).
- **Box EQ.** At load time the firmware models the box (driver, box, radiators; see the model below) and fits two
  biquads so that model x high-pass x EQ follows a 4th-order Butterworth high-pass at the target frequency, from
  0.8 x target to 2 kHz, never boosting more than the profile allows (6 dB FRS 5 X, 8 dB ND65). Closed boxes get a low
  shelf and a peak; radiator boxes two peaks, so the boost stays above the tuning instead of feeding the region below
  it. The fit runs in under 1 ms on the Mac, a few ms on the P4, every time the profile or the tuning changes.
- **Loudness.** Music only. A bass band (2nd-order band-pass at 90 Hz for the ND65, 200/230 Hz for the FRS 5 X, about
  an octave wide) is added with a weight that grows by 0.25-0.3 dB per dB of volume below -10 dB, up to +8 dB (ND65)
  or +5 dB (FRS 5 X). It follows the volume glide, so it never jumps.
- **Excursion limiter.** The bass band (below 150 Hz ND65, 500 Hz FRS 5 X) runs through a digital copy of the
  displacement model (driver and radiator, in mm per full-scale unit, already including the volume and the gain
  staging). The high band's share is bounded with the model's gain at the crossover. Whenever the predicted driver
  excursion would pass 90 % of Xmax (the linear excursion, not the mechanical limit), or the radiators' 90 % of theirs, the bass band's gain comes down. The gain
  computer looks 5 ms ahead (sliding minimum plus a boxcar of the same length, so the gain is down exactly when the
  peak comes out), then releases over 250 ms. At low and medium volume it does nothing; at the top levels it takes the
  box EQ's boost back as far as the cone needs.
- **Peak limiter.** Same look-ahead construction, 1.3 ms, 60 ms release, ceiling -1 dBFS. Nothing reaches the DAC
  above the ceiling: the tests drive it with clipped noise, square bursts and clicks at full volume.
- **Volume.** Digital, inside the chain and before the limiters, so the limits are in volts at the speaker. 15 ms glide
  per step. The DAC volume register stays at the profile's fixed gain.

Latency: 304 samples (6.3 ms) of look-ahead, constant in every mode; the AirPlay render time includes it.

## Profiles

| | frs5x (orb) | frs5x (cube) | nd65 (orb: Orb Music) | nd65 (cube: Cube Music) |
|---|---|---|---|---|
| Driver | Visaton FRS 5 X, 8 ohm | same | Dayton ND65-4, 4 ohm | same |
| Box | closed, 0.42 l (fc 236 Hz, Qtc 0.87) | closed, 0.14 l (fc 309 Hz, Qtc 1.14) | 0.59 l net with 2x ND65-PR, each with its 4.3 g weight and wing nut (about 5.3 g): fb 74 Hz (121 Hz without; `case/orb-music`). Built in | 0.70 l net with 2x ND65-PR, each with its weight and wing nut: fb 70 Hz (114 Hz without; `case/cube-music`). Built in |
| Protective high-pass | 120 Hz | 140 Hz | 0.8 x fb (59 Hz) | 0.8 x fb (56 Hz) |
| Box EQ target (-3 dB) | 170 Hz | 200 Hz | 0.9 x fb (67 Hz) | 0.9 x fb (63 Hz) |
| Fitted box EQ | LS 306 Hz +2.8 dB, PK 317 Hz Q 1.2 -1.8 dB | LS 360 Hz +4.5 dB, PK 347 Hz Q 1.1 -4.5 dB | PK 56 Hz Q 2.1 +8 dB, PK 156 Hz Q 1.4 -1.9 dB | PK 55 Hz Q 2.5 +8 dB, PK 169 Hz Q 1.3 -1.2 dB |
| Loudness | 200 Hz, up to +5 dB | 230 Hz, up to +5 dB | 90 Hz, up to +8 dB | same |
| Speech voicing | HP 150 Hz, HS 2.8 kHz +6 dB, -4.4 dB (the old chain) | same | HP 100 Hz, HS 3 kHz +3 dB, -3 dB | same |
| Music gain | -3 dB | -3 dB | -4 dB | -4 dB |
| Bass limiter | below 500 Hz, 0.45 mm | same | below 150 Hz, 3.15 mm driver, 4.5 mm radiators | same |

`frs5x` is the default. The model in the profile: FRS 5 X from Visaton's data (Fs 190 Hz, Qms 3.49, Mms 0.7 g,
Bl 2.67 Tm, Rdc 7.7 ohm, Sd 12.5 cm2; Visaton's +-2 mm is the mechanical limit, the linear Xmax of 0.5 mm is an
estimate, see below), ND65-4 and ND65-PR from Dayton's spec sheets (ND65-4: Fs 89.5 Hz,
Qms 5.56, Mms 2.5 g, Bl 2.68 Tm, Re 3.5 ohm, Sd 15.6 cm2, Xmax 3.5 mm, no separate mechanical limit stated; ND65-PR: Fs 73 Hz, Qms 2.69, Mms 3.2 g,
Sd 15.6 cm2, Xmax 5 mm). The radiators' added mass follows from the tuning, and the model agrees with both case designs:

| Box | `SPK` settings | Added mass per radiator (model) | Bare radiators (model / case) |
|---|---|---|---|
| Orb Music, `case/orb-music` | `SPK PROFILE nd65`, `SPK VB 0.59`, `SPK FB 74` | 5.32 g (case: 4.3 g disc + about 1 g wing nut) | 121.0 Hz / 121 Hz |
| Cube Music, `case/cube-music` | `SPK PROFILE nd65`, `SPK VB 0.70`, `SPK FB 70` | 5.37 g (case: 4.3 g disc + about 1 g wing nut) | 114.6 Hz / 114.5 Hz |

Both case designs count the disc and the wing nut (about 5.3 g per radiator). Without the nut the Orb Music would be at
about 79 Hz and the Cube Music at about 75 Hz. Either way the chain stays safe (see below), but measure fb on the built
box (retuning, step 1).
`SPK?` prints the mass for the current setting.

Predicted (host tests, `dsp_host/build.sh report`), with a full-scale sine from 20 to 1000 Hz at volume 10:

| | driver peak | without the limiter | radiators |
|---|---|---|---|
| orb frs5x | 0.49 mm (Xmax 0.5, estimated; mechanical limit 2) | 1.49 mm | |
| cube frs5x | 0.48 mm | 1.07 mm | |
| orb nd65 (Orb Music), 0.59 l, 74 Hz | 2.71 mm (Xmax 3.5) | 6.13 mm | 2.10 mm (Xmax 5) |
| cube nd65 (Cube Music), 0.70 l, 70 Hz | 2.65 mm | 6.82 mm | 2.21 mm |
| nd65, 0.6 l, 60 Hz | 3.16 mm | 6.96 mm | 2.59 mm |
| nd65, 0.6 l, 75 Hz | 2.72 mm | 5.95 mm | 2.06 mm |
| nd65, 2.0 l, 55 Hz | 2.97 mm | 7.77 mm | 1.94 mm |

The FRS 5 X stays inside its 2 mm mechanical limit with the amplifier's 4 V, but not inside its linear range: without
the limiter it would reach 1.49 mm (orb) and 1.07 mm (cube), two to three times the estimated 0.5 mm Xmax, so at the top
levels the limiter takes most of the bass boost back. Its band reaches up to 500 Hz, because with a 350 Hz split the
high band alone drove the cone to 0.56 mm at 242 Hz. The 0.5 mm is an estimate ((3 mm winding - 2.5 mm plate) / 2 =
0.25 mm overhang plus a fringe-field allowance; Visaton publishes only the mechanical figure): measure it (Klippel, or
the excursion where THD at fs reaches 10 %) and correct `FRS5X` in `speaker_dsp.cpp`. The ND65 needs the limiter even
more: without it the boosted range around the tuning would drive the cone to nearly twice its Xmax at
volume 10. A 45 + 70 Hz two-tone at volume 10 stays at 1.46 mm (driver) and 1.70 mm (radiators) in the Orb Music,
1.46 / 1.64 mm in the Cube Music.

The Cube Music's design found that the bare box (no filter) passes Xmax below about 54 Hz at 2.8 W and suggested a
45 Hz 2nd-order high-pass (2.89 mm, F3 81.5 Hz). The firmware's protection is stricter: a 4th-order high-pass at
0.8 x fb (56 Hz) plus the excursion limiter. The same model gives, for the bare box with only that high-pass, at most
2.05 mm at digital full scale (4.07 V) and 2.39 mm at the case design's 2.8 W (4.73 V); with the box EQ and the limiter at
volume 10 the driver peaks at 2.75 mm (54 Hz; the table's coarser 1/6-octave grid reads 2.65 mm). If the real
tuning is off, the chain still holds: set to 70 Hz with the box really at 74.9 Hz, 2.78 mm; the Orb Music set to 74 Hz
with the box at 69 or 79 Hz (79 Hz: the disc without the nut), 2.57 / 2.71 mm (all on a 1/12-octave grid).

Electrical response of the music path in the Orb Music (nd65, 0.59 l, 74 Hz), relative to 1 kHz (small signal; the
box adds its own roll-off around the tuning, which the EQ fills in down to the 67 Hz target):

| Hz | 30 | 40 | 50 | 60 | 70 | 80 | 100 | 150 | 200 | 500 |
|---|---|---|---|---|---|---|---|---|---|---|
| volume 10 | -22.6 | -11.0 | -0.4 | +4.3 | +2.9 | +1.8 | +0.4 | -1.5 | -1.1 | -0.1 |
| volume 7 | -22.5 | -10.8 | -0.1 | +4.7 | +3.5 | +2.3 | +1.0 | -1.1 | -0.8 | -0.0 |
| volume 1 | -19.6 | -6.6 | +5.3 | +10.9 | +10.1 | +9.3 | +8.0 | +4.6 | +3.4 | +0.9 |

## Gain staging (ES8311 -> NS4150B)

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
voltage across the speaker terminals with a true-RMS meter through a simple RC low-pass (1 kOhm + 1 uF; the NS4150B
output is filterless PWM). Expect 4.07 x 0.5 / 1.414 = 1.44 Vrms. If it reads about half (0.72 V), the datasheet means
0.9 V differential: set `SPK DACGAIN 6` (up to 5 dB more output, still under the amplifier's clip point with the
-1 dBFS ceiling) and update `VFS` and `dacGainDb` in `speaker_dsp.cpp` for good.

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

- 10 biquad sections per sample for frs5x, 12 for nd65, when speech and music play at the same time, plus the two
  look-ahead gain computers and the delay lines. Espressif's esp-dsp benchmark puts a float biquad in plain C at
  21 cycles per sample on the P4 at -O2 (`speaker_dsp.cpp` is built at -O2), so the chain is about 420 cycles per
  sample: about 20 M cycles/s, **about 5 % of one 400 MHz core**. On the Mac (M-series) it takes 25-75 ns per sample.
  `SPK?` prints the measured cycles per sample (running mean and maximum) on the device.
- It runs in `play_task` on core 0 (priority 5), which already did the upsampling and EQ. The mic task, the wake word
  (esp-sr on core 1) and Home Assistant are on core 1 and do not share it. LVGL (core 0, priority 4) loses those 5 %
  while sound plays.
- The chain, its two designs and the block buffers are about 35 KB in PSRAM. Internal RAM (.dram0 data + bss) is
  about 4 KB smaller than the main build before this change: the old 16-bit output buffers are gone.

## Serial commands (USB)

| Command | What it does |
|---|---|
| `SPK?` | Profile, box and tuning (and the radiators' added mass), gain staging, protection, fitted EQ, loudness now, PEQ, volume, the lowest limiter gains since the last `SPK?`, cycles per sample, latency, and the model's SPL and excursion at a few frequencies |
| `SPK PROFILE frs5x` / `SPK PROFILE nd65` | Choose the speaker; stored in NVS; takes effect at once |
| `SPK MODE full` / `flat` / `raw` | `flat`: the music path without voicing (no box EQ, loudness, music gain or PEQ) but with all the protection, for measuring the speaker; `raw`: no filters at all, only the peak limiter, volume capped at -20 dB. Not stored: a reboot is back to `full` |
| `SPK FB <Hz>` | Radiator box tuning (nd65 only, 30-150 Hz). The high-pass and the EQ target follow it |
| `SPK VB <litres>` | Net box volume |
| `SPK DACGAIN <dB>` | Fixed ES8311 DAC volume (gain staging) |
| `SPK PEQ <1-6> <pk|ls|hs|lp|hp> <Hz> <Q> <dB>` / `SPK PEQ <1-6> off` | Measured correction bands (both sources) |
| `SPK RESET` | This profile's FB, VB, DACGAIN and PEQ back to the built-in values |
| `SPK TONE <Hz> <dBFS> [s]` | Sine on the music path |
| `SPK SWEEP <dBFS> [s] [from Hz] [to Hz]` | Exponential sweep on the music path (default 20 Hz-20 kHz, 10 s) |
| `SPK STOP` | Ends a tone or sweep |
| `AUDIO?` | Now also names the speaker profile |

`FB`, `VB`, `DACGAIN` and `PEQ` are stored per profile (NVS namespace `spk`, keys `<profile>.fb` etc.), so switching
between profiles keeps each one's tuning.

## Retuning after measuring

1. **Box tuning (Orb Music, Cube Music).** Orb Music: `SPK PROFILE nd65`, `SPK VB 0.59`, `SPK FB 74` (0.59 l and
   74 Hz are also the orb `nd65` row's built-in values). Cube Music: `SPK PROFILE nd65`, `SPK VB 0.70`, `SPK FB 70`
   (0.70 l and 70 Hz are also the cube `nd65` row's built-in values). Then check fb on the built box with an impedance sweep (the minimum between the two peaks) and set
   `SPK FB` to the measured value (without the wing nuts the Orb Music sits near 79 Hz; see Profiles).
2. **Gain staging.** The meter check above, once.
3. **Frequency response.** Measure in the room where it stands (REW or similar) with `SPK MODE full`, volume 7,
   `SPK SWEEP -12 10`. Correct broad deviations only (1/6-octave smoothing, nothing narrower than Q 4, cuts rather than
   boosts) with `SPK PEQ`. To see the speaker without the voicing, use `SPK MODE flat`.
4. **Bass at full volume.** Play bass-heavy music at volume 10 and read `SPK?`: "least gain ... bass" says how far the
   excursion limiter went (-6 dB is normal on the ND65 at the top). If the cone still slaps or the radiators rattle,
   lower `xmaxUse` in the profile (0.9) or the box EQ's `maxBoostDb`; if it never limits and sounds thin, the model is
   too cautious for this box (check `VB` and `FB` first).
5. **Make it the default.** Copy the PEQ bands into the profile's `peq` table in `speaker_dsp.cpp` (per board and
   driver), run `firmware/openhomehub/dsp_host/build.sh` and `SPK RESET` on the device.

## Host tests

`firmware/openhomehub/dsp_host/build.sh` builds `speaker_dsp.cpp` with clang and runs 14 tests (702 checks): RBJ
designs against their analytic values and the float Direct Form I against them down to 20 Hz; the LR4 split summing
to an allpass; the digital excursion filters against the analog model (within 0.1 dB, 20 Hz-2 kHz, eight box
variants); the box EQ fit (within 0.75 dB of the target above 1.25 x target for 18 of 19 profile and tuning combinations;
1.18 dB at 1.0 l/75 Hz); the responses of every preset at volumes 1, 4, 7 and 10 (loudness present for music, absent
for speech, speech cut below the music response at 50 Hz, the high-pass well down half an octave below its corner);
driver and radiator excursion at volume 10 for full-scale sines from 20 to 400 Hz and for a 45 + 70 Hz two-tone, below
Xmax; the peak limiter against clipped noise, square bursts and clicks; the look-ahead gain never late (200 000 random
steps for four window lengths); no NaN, no subnormals, and exact zeros 20 s into silence after full-scale int16 noise
in every mode; every section stable over fb 40-100 Hz, Vb 0.1-4 l and random PEQ (5928 sections); constant latency;
a 50 dB volume step without zipper; and the CPU time per block. `./build.sh report` prints the tables this page
quotes.

## Sources

- Robert Bristow-Johnson, Audio EQ Cookbook (W3C Audio EQ Cookbook note): biquad formulas for peak, shelves, low-,
  high-, band- and allpass.
- Richard H. Small, "Passive-Radiator Loudspeaker Systems", JAES 22 (1974), parts 1 and 2: the lumped driver, box and
  radiator equations behind `model_at()` and the excursion filters.
- Siegfried Linkwitz, "Active Crossover Networks for Noncoincident Drivers", JAES 24 (1976): LR4 low + high = allpass.
- Angelo Farina, "Simultaneous Measurement of Impulse Response and Distortion with a Swept-Sine Technique", AES 108th
  Convention (2000): the exponential sweep of `SPK SWEEP`.
- Dayton Audio ND65-4 and ND65-PR spec sheets (Parts Express 290-204, 290-205); Visaton FRS 5 X 8 ohm product data.
- Everest ES8311 datasheet rev 10 (full-scale output) and user guide rev 1.11 (DAC volume 0x32, DRC 0x34/0x35, DAC EQ
  0x37-0x43); Nsiway NS4150B datasheet V1.1 (gain 240k/Rin, output power, protection); Waveshare
  ESP32-P4-WIFI6-Touch-LCD-XC schematic (R102/R103 150 kOhm, C143/C149 0.1 uF).
- Espressif esp-dsp benchmarks (`docs/esp_bm_results.csv`): dsps_biquad_f32 on the ESP32-P4.
