# AirPlay 2 receiver: third-party code

Everything else in `firmware/openhomehub/src/airplay/` and `firmware/openhomehub/airplay_host/` was written for this
project from [SPEC.md](SPEC.md) (clean room: the implementer read only SPEC.md, no AirPlay/RAOP implementation or
protocol write-up; SPEC.md §9.4 records what the spec writer read). No
third-party source code is vendored, and no GPL code goes into the firmware.

## Vendored (in this repository)

None. (Until 2026-12-06 Apple's ALAC reference decoder and encoder from macosforge/alac were vendored here, then for a
few hours esp_audio_codec's ALAC decoder, which is the same Apple code compiled in. ALAC is now decoded by our own
`engine/alac_decoder.cpp` on the device and on the host, written from public format descriptions listed in its
header; no ALAC implementation's source was read.)

## Downloaded at build or setup time (not in the repository)

| What | Used for | Fetched by | Licence |
|---|---|---|---|
| Espressif esp_audio_codec 2.6.2 ([component registry](https://components.espressif.com/components/espressif/esp_audio_codec), zip sha256 `6f9f0695…d809e`) | AAC-LC decoder in the firmware (`esp/airplay_esp.cpp`, with `AIRPLAY_AAC`). Only the prebuilt `libesp_audio_codec.a` for esp32p4/esp32s3 and the headers are used. Its ALAC decoder (Apple's reference `ALACDecoder` compiled in) is not used: `nm` finds no `ALACDecoder` symbol in our images. | `firmware/setup_toolchain.sh` repackages it as a precompiled Arduino library | Espressif Modified MIT (`LicenseRef-Espressif-Modified-MIT`): use **only with Espressif chips**. The licence text is installed next to the library and noted in `NOTICE`. |
| Mbed TLS 3.6.7 (sha256 pinned in `airplay_host/build.sh`) | SHA-512, HMAC, HKDF and bignum (SRP) on the host build. The firmware uses the copy built into the Arduino-ESP32 core. | `airplay_host/build.sh`, into `airplay_host/.deps/` (git-ignored) | Apache-2.0 |
| libsodium (Homebrew) | ChaCha20-Poly1305, X25519 and Ed25519 on the host build | `brew install libsodium` | ISC |
| FFmpeg libavcodec (Homebrew) | Host tests only (`airplay_host/ff_alac.cpp`): the ALAC encoder of the test streams and the loopback test sender, and a second ALAC decoder to cross-check ours. Not in the firmware or `airplay_receiver`. | `brew install ffmpeg` | LGPL-2.1+ (Homebrew's build enables GPL parts; the host binaries are not distributed) |

## From the Arduino-ESP32 core 3.3.13 (already part of the toolchain)

| What | Used for | Licence |
|---|---|---|
| libsodium 1.0.x (`espressif__libsodium`) | ChaCha20-Poly1305, X25519, Ed25519 | ISC |
| Mbed TLS 3.6.x | SHA-512, HMAC, HKDF, bignum with the hardware MPI | Apache-2.0 |
| mDNS (`espressif__mdns`) | `_airplay._tcp` and `_raop._tcp` announcements | Apache-2.0 |

## macOS frameworks (host build only)

AudioToolbox (AAC decoding in `receiver_mac.cpp`, CoreAudio output) and the system's DNS-SD (Bonjour) API.
