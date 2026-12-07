// AirPlay 2 receiver, written clean-room from docs/airplay2/SPEC.md (see docs/airplay2/README.md).
// Build switch shared by every file of the receiver. In the Arduino sketch AIRPLAY_ENABLED comes from config.h
// (default 0); the host build (airplay_host/) compiles everything.
#pragma once
#if defined(ARDUINO)
#include "config.h"
#endif
#ifndef AIRPLAY_ENABLED
#define AIRPLAY_ENABLED 1
#endif
// The realtime stream (type 96, UDP, ALAC 44.1 kHz) is what Macs use for system audio and video. SPEC 8.6 lets the
// minis drop it if flash runs out; 1 keeps it.
#ifndef AIRPLAY_REALTIME
#define AIRPLAY_REALTIME 1
#endif
// AAC-LC (buffered streams from Music / Apple Music). On the ESP32s the AAC decoder is Espressif's esp_audio_codec
// (setup_toolchain.sh); 0 leaves it out: the receiver then plays and advertises ALAC only. ALAC is our own decoder
// (engine/alac_decoder.cpp) and works on every chip. esp_audio_codec 2.6.x supports ESP32-P4 silicon v3 only (its
// changelog: "Requires ESP32-P4 chip version >= 3.0"), so pre-v3 images (CHIP_VARIANT=prev3, build.sh sets
// CHIP_P4_PREV3) default to 0.
#ifndef AIRPLAY_AAC
#if defined(CHIP_P4_PREV3) && CHIP_P4_PREV3
#define AIRPLAY_AAC 0
#else
#define AIRPLAY_AAC 1
#endif
#endif
#if defined(ARDUINO) && AIRPLAY_ENABLED && AIRPLAY_AAC && defined(CHIP_P4_PREV3) && CHIP_P4_PREV3
#error "AIRPLAY_AAC needs esp_audio_codec 2.6, which supports ESP32-P4 silicon v3 only: build CHIP_VARIANT=prev3 images with AIRPLAY_AAC=0"
#endif
