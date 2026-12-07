# AirPlay 2 receiver

OpenHomeHub's own AirPlay 2 audio receiver. It is off by default (`AIRPLAY_ENABLED 0` in `config.h`); an image built
with `EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=<board> ./firmware/build.sh` (written to `firmware/build/<board>-custom/`)
includes it. Each device (orb, cube, both minis) can then show up as a speaker named after the
assistant (`ASSISTANT_NAME`, default "Orb") in the AirPlay list of a Mac or iPhone, and play music in sync with other
AirPlay speakers. It was written clean-room from [SPEC.md](SPEC.md); [THIRD_PARTY.md](THIRD_PARTY.md) lists the few
outside parts. The ALAC decoder is our own code too (`engine/alac_decoder.cpp`, written from public format
descriptions, no Apple or FFmpeg source read); only the AAC-LC decoder comes from outside (esp_audio_codec).

**State:** see [STATUS.md](STATUS.md). In short: discovery, pairing and the encrypted channel work with a real Mac,
but current Macs then insist on FairPlay `/fp-setup`, whose reply tables are not included, so a real sender does not
play yet. Everything after that step is tested only against our own test sender. Open points are in
[QUESTIONS.md](QUESTIONS.md).

## Layout (`firmware/openhomehub/src/airplay/`)

| Part | What |
|---|---|
| `core/` | Portable protocol code, no I/O: bplist, TLV8, RTSP parser, SRP-6a, pairing state machines, ChaCha20-Poly1305 framing, features/TXT/`/info`, RTP formats, PTP follower, resampler and drift controller. |
| `engine/` | The receiver on POSIX sockets and `std::thread` (macOS and ESP-IDF alike): RTSP connections, event channel, buffered (TCP) and realtime (UDP) audio, the player that schedules audio against the PTP clock, and our own ALAC decoder (`alac_decoder.cpp`; its header names the public documents it was written from). `platform.h` is everything it needs from the machine. |
| `esp/airplay_esp.cpp` | The ESP32 platform (threads, NVS, mDNS, AAC-LC through esp_audio_codec) and the sketch API in `airplay.h`. |
| `ap_config.h` | Build switches (below). |

`firmware/openhomehub/airplay_host/` builds the same code on macOS: unit tests, a loopback session test with a fake
sender and PTP master, and `airplay_receiver`, a receiver for live tests with a real sender.

## In the firmware

- `openhomehub.ino` calls `airplay_begin()` once Wi-Fi and the wake word are up. RTSP listens on port 7000, PTP on
  319/320.
- `audio.cpp`'s `play_task` keeps the I2S output running while a sender plays and mixes the music (48 kHz, downmixed
  to mono, 150 Hz high-pass for the small speaker) under the assistant's speech. The sender's volume slider sets the
  music gain; the device volume (swipe, button) applies to everything.
- Speaker sharing (SPEC 8.4), in `loop()`: an alarm mutes the music within 50 ms, a reply mutes it within 100 ms,
  listening and thinking duck it to −25 dB, and it comes back over 300 ms. The receiver keeps decoding meanwhile, so
  the music stays in sync.
- Serial `AIRPLAY?` prints the receiver status (sender, volume, packets, sync error, drift, PTP clocks).
- Identity keys, device ID fallback and the last volume are stored in NVS namespace `airplay`. The device ID is the
  Wi-Fi MAC.

### Switches (`config.h` / `ap_config.h`)

| Define | Default | Effect |
|---|---|---|
| `AIRPLAY_ENABLED` | 0 | 1 builds the receiver in (`EXTRA_FLAGS=-DAIRPLAY_ENABLED=1`); 0 leaves it out completely. |
| `AIRPLAY_REALTIME` | 1 | 0 drops the realtime (UDP, type 96) stream that Macs use for system audio (SPEC 8.6 last trim step). |
| `AIRPLAY_AAC` | 1 (0 on `CHIP_VARIANT=prev3`) | 0 leaves esp_audio_codec's AAC decoder out: only ALAC streams play, and the receiver no longer advertises AAC (`supportedFormats`, TXT `cn`). |

ALAC is decoded by our own decoder on every chip. AAC-LC comes from Espressif's esp_audio_codec 2.6.2, which supports
ESP32-P4 silicon v3 only, so `CHIP_VARIANT=prev3` images get AirPlay with ALAC only (`ap_config.h` refuses
`AIRPLAY_AAC=1` there).

The minis use smaller buffers (1 MiB buffered audio, 256 KB RTSP body, 3 connections) per SPEC 8.1.

### FairPlay

Not included. `ReceiverConfig::fpSetupReply1` is the hook for the fixed `/fp-setup` reply tables (SPEC 2.6, 9.3); set
it together with `features = kFeaturesFairPlay`. Without it the receiver advertises the bit-51 feature set and answers
`/fp-setup` message 1 with 501. Why that is not enough for current Macs: QUESTIONS.md Q1.

## Building and testing

```sh
./firmware/setup_toolchain.sh                 # once: also installs esp_audio_codec 2.6.2 (AAC) as an Arduino library
EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=orb ./firmware/build.sh   # or cube, orb-mini, cube-mini; image in firmware/build/orb-custom/

cd firmware/openhomehub/airplay_host          # host side (needs Xcode CLT and `brew install libsodium ffmpeg`)
./build.sh test                               # unit tests, ALAC decoder vs FFmpeg, loopback session tests
./build.sh sanitize                           # ALAC decoder tests + 1M fuzz inputs under ASan/UBSan
./build.sh receiver                           # out/airplay_receiver
out/airplay_receiver --name "Orb Test" --wav /tmp/out.wav     # or no --wav for the speakers; --features HEX to experiment
```

Play to the host receiver from a **different** Mac or an iPhone: a sender on the same Mac never connects (Q18).
`out/airplay_receiver --selftest` checks the AAC decoder.
