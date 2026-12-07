# AirPlay 2 receiver: status

As of 2026-12-06, on `main`, off by default (`AIRPLAY_ENABLED 0`; build with `EXTRA_FLAGS=-DAIRPLAY_ENABLED=1`). The
order follows SPEC 8.5.

## Summary

| Phase (SPEC 8.5) | Built | Tested |
|---|---|---|
| 0 Core: bplist, TLV8, HKDF, ChaCha frames, SRP | yes | host: all Appendix A vectors byte for byte |
| 1 mDNS, `GET /info` | yes | live (Mac): both services found, TXT correct, Music lists the speaker and reads `/info` |
| 2 Pairing, encrypted channel, `/fp-setup`, OPTIONS | yes (no fp-setup tables) | live: transient pair-setup accepted by the Mac, encrypted channel working; **blocked at authentication** (below) |
| 3 SETUP, event port, streams, RECORD, TEARDOWN, FLUSHBUFFERED, SETRATEANCHORTIME, volume | yes | host loopback test only (no real sender got this far) |
| 4 Buffered audio, AAC-LC + ALAC, playback | yes | host: ALAC end to end with our own decoder, bit-exact against FFmpeg's encoder; AAC through AudioToolbox self-test. On the ESP32s our ALAC decoder and esp_audio_codec's AAC decoder are only compiled and linked. |
| 5 PTP follower, output timing, anchors, drift | yes | host: simulated master, sync error ≤ 0.07 ms; not on hardware |
| 6 Realtime stream (type 96), retransmits | yes | host: ALAC with an induced loss and a retransmit |
| 7 Volume, ducking with the assistant | yes (no AEC) | not on hardware |
| 8 Metadata/artwork | no | not planned yet |
| 9 Minis | builds, no trimming needed | not on hardware |

## Host tests (`firmware/openhomehub/airplay_host/build.sh test`)

29 of 29 pass:

- `test_core`, 16 tests, with the SPEC Appendix A vectors: SRP-6a 3072 (vectors and a random agreement), channel key
  derivation, control and audio ChaCha20-Poly1305 framing, formats and sequence numbers, pair-verify M2, transient
  pair-setup, TLV8, features and TXT records, bplist `/info` round trip and hostile input, the RTSP parser, PTP
  parsing and following a simulated master (worst error 0.37 ms, 31.5 ppm estimated for 30 ppm true), the resampler
  (−78.7 dB error) and the drift controller.
- `test_alac`, 7 tests of our ALAC decoder (`engine/alac_decoder.cpp`): 294 streams (10,584 packets) encoded by
  FFmpeg's ALAC encoder — silence, sines, full-scale white noise, quiet noise, a log chirp, music-like harmonics,
  clipping, DC extremes, impulses, and in stereo identical, antiphase and independent channels; 16- and 24-bit, mono
  and stereo, 352-sample AirPlay packets and 4096-sample frames, prediction orders 1 to 30 — all decode bit-exact to
  the encoder's input, and libavcodec's decoder gives the same samples on the 3,528 packets cross-checked. The streams
  reach verbatim frames, frames with and without a sample count, mid/side and shifted low bits (24-bit); a spliced
  frame tests shifted low bits on a 16-bit core. Also: unsupported configurations (32-bit, 3 channels) refused, the
  int16 adapter, every truncation of a valid frame refused, and 20,000 fuzz inputs.
  `./build.sh sanitize` runs the same under AddressSanitizer + UBSan with 1,000,000 fuzz inputs (random bytes, bit
  flips, cuts, splices; random Rice tuning): no finding.
- `test_session`, 6 loopback tests over real sockets against the engine: plain-connection rules, encrypted control
  requests, buffered ALAC played in sync (start error 0.08–0.22 ms over runs, final error ≤ 0.07 ms), pause with a
  deferred flush, realtime ALAC with a lost packet and its retransmit, a second sender taking over.

## Live test with a real sender

Setup: receiver = host build (`airplay_host/receiver_mac.cpp`, same engine as the firmware) on one Mac;
sender = Music on a second Mac; both macOS 27.2.1 (26B131), same Wi-Fi. Sender-side errors were read from the sender Mac's
system log (`log show`).

| Step | Result |
|---|---|
| Discovery | OK. `dns-sd -B` shows `_airplay._tcp` and `_raop._tcp`. The speaker appears in Music's AirPlay menu. |
| `GET /info` | OK. The sender reads it (and shows the initial volume). |
| Transient pair-setup (SRP) | OK. Sender: `PairSetup transient client done -- server authenticated`. |
| Encrypted control channel | OK. The first encrypted request arrives and decrypts. |
| Authentication | **Fails, as below.** |
| SETUP, audio, sync | Not reached. |

What the sender does with each feature set (details in [QUESTIONS.md](QUESTIONS.md) Q1/Q2):

- **Bit 51 (default, `0x0009C340405C0A00`)**: the sender treats pairing as "MFi Transient Public", expects an MFi
  signature in M4 and stops with `kMFiVerifyErr`. An MFi signature needs Apple's authentication chip, so this path
  cannot work for us.
- **Neither bit 51 nor bit 14**: `No supported authentication types`; the sender does not try.
- **Bit 14 (`0x0001C340405C4A00`, `--features`)**: pairing OK, then `POST /fp-setup` arrives (16 bytes, decrypted
  correctly). We answer 501 (no tables): `FP-Setup failed: Not Implemented`.

So for current Macs SPEC 1.5's bit-51 shortcut does not work, and the receiver needs the fp-setup reply tables (SPEC 9.3
option 1, a decision for the maintainers; the hook is `ReceiverConfig::fpSetupReply1`). iPhone/iPad senders were not tested (no
iOS device was available to this session).

A sender on the same Mac as the receiver never connects (Q18), so tests need two machines.

## Firmware builds

`EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=<board> ./firmware/build.sh` (image in `firmware/build/<board>-custom/`), with
esp_audio_codec 2.6.2 installed by `setup_toolchain.sh`; the default build (`AIRPLAY_ENABLED 0`) is the baseline.
ALAC is decoded by our own `engine/alac_decoder.cpp` (about 3 KB of code), AAC-LC by esp_audio_codec. `nm` on the
AirPlay images finds no `ALACDecoder` (Apple's class) and no `esp_alac_*` symbol.

Built 2026-12-06 with Matter in all four images (docs/matter.md):

| Board | With AirPlay | App partition | Free | Default (no AirPlay) | AirPlay adds |
|---|---|---|---|---|---|
| orb (P4) | 5,232,176 B | 6,291,456 B (83 %) | 1,059,280 B | 4,866,576 B | 365,600 B |
| cube (P4) | 5,232,224 B | 6,291,456 B (83 %) | 1,059,232 B | 4,866,608 B | 365,616 B |
| orb-mini (S3) | 4,430,864 B | 6,488,064 B (68 %) | 2,057,200 B | 4,099,328 B | 331,536 B |
| cube-mini (S3) | 4,430,272 B | 6,488,064 B (68 %) | 2,057,792 B | 4,098,720 B | 331,552 B |

The images with AirPlay are 4,656 B (orb) and 5,744 B (orb-mini) smaller than with esp_audio_codec's ALAC decoder.
`CHIP_VARIANT=prev3 BOARD=orb` with AirPlay (ALAC only, no esp_audio_codec, no Matter in that core) is 4,252,432 B.

Link-map breakdown from an earlier build with the vendored Apple ALAC source (orb / orb-mini): our code 101 / 91 KB,
esp_audio_codec 124 / 115 KB, libsodium 111 / 107 KB, mDNS 42 / 35 KB. The minis keep more than the 100 KB SPEC 8.5 phase 9 asks for, so none of the SPEC 8.6 trims
were applied (the AAC library's SBR code is linked anyway; Q15).

## Not done, and why

- **Playback from a real Apple sender**: blocked by authentication (above); needs the fp-setup tables (the maintainers'
  decision, SPEC 9.3) or an Apple-side change.
- **No test on the boards**: no device was flashed in this session. The first hardware checks: the speaker appears
  (mDNS through esp-hosted on the P4, SPEC 8.3), RAM after `airplay_begin()` (the boot log prints internal RAM and
  PSRAM before and after), pairing time of the SRP step, ALAC and AAC decoding on the device (our ALAC decoder's CPU load on the S3 is not
  measured yet), output latency (Q13).
- **AEC for the wake word during music** (SPEC 8.4, phase 7): not implemented (Q14).
- **Metadata/artwork, remote pause on long interactions** (phase 8): not implemented.
- **iOS senders**: not tested.
