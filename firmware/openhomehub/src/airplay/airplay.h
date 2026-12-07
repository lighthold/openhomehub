// OpenHomeHub's AirPlay 2 receiver, as the sketch sees it (implementation: esp/airplay_esp.cpp, engine/, core/).
// Written clean-room from docs/airplay2/SPEC.md; docs/airplay2/README.md describes it. With AIRPLAY_ENABLED 0
// (config.h) every call below is an empty inline and none of the receiver is compiled.
#pragma once
#include <Arduino.h>
#include "ap_config.h"

#if AIRPLAY_ENABLED
// Starts the receiver (mDNS announcement, RTSP port 7000, PTP). Call once Wi-Fi is up.
void   airplay_begin();
// A sender is playing to us (the speaker task then keeps the I2S fed and mixes airplay_render()).
bool   airplay_active();
// play_task: `frames` stereo int16 frames at 48 kHz (CODEC_RATE) that will be heard from esp_timer time heardAtNs on.
// AirPlay volume and ducking are applied. Returns the frames that carry music (0: silence, out zeroed).
size_t airplay_render(int16_t* stereo, size_t frames, int64_t heardAtNs);
// Speaker sharing (SPEC 8.4): music gain 0..1 reached over rampMs; repeated calls with the same gain are cheap.
void   airplay_duck(float gain, int rampMs);
// Serial "AIRPLAY?": status line.
void   airplay_serial_command(const String& c);
#else
inline void   airplay_begin() {}
inline bool   airplay_active() { return false; }
inline size_t airplay_render(int16_t*, size_t, int64_t) { return 0; }
inline void   airplay_duck(float, int) {}
inline void   airplay_serial_command(const String&) {}
#endif
