#pragma once
// Board selection: build.sh passes -DBOARD_<NAME> (BOARD=orb|cube|orb-mini|cube-mini ./build.sh). Each board_*.h
// sets the chip, the display/touch/audio drivers, the pins and the screen size; everything below is shared.
#if defined(BOARD_CUBE)
#include "board_cube.h"
#elif defined(BOARD_ORB_MINI)
#include "board_orb_mini.h"
#elif defined(BOARD_CUBE_MINI)
#include "board_cube_mini.h"
#else
#include "board_orb.h"
#endif

// Screen layouts are written for a 360-unit-wide screen; this turns design units into panel pixels.
#define UI_SCALE (SCREEN_W / 360.0f)
// Allow / Deny buttons on the approval card (ui_approval). The minis answer approvals by voice only: their
// screens (1.85 and 1.54 inch) are too small for two buttons a finger hits reliably. hello reports it as "touch" (relay/src/device.ts).
#ifndef APPROVE_BUTTONS
#if defined(CHIP_S3)
#define APPROVE_BUTTONS 0
#else
#define APPROVE_BUTTONS 1
#endif
#endif
// The relay's extra swipe screens (ui_screens.cpp): how many the device keeps, items and buttons on each. hello reports
// them; the relay sends no more. The minis keep fewer (S3 memory) and have one button, for the same reason as above.
#ifndef SCREENS_MAX
#if defined(CHIP_S3)
#define SCREENS_MAX 4
#define SCREEN_ITEMS 4
#define SCREEN_BUTTONS 1
#else
#define SCREENS_MAX 8
#define SCREEN_ITEMS 6
#define SCREEN_BUTTONS 2
#endif
#endif
#ifndef BACKLIGHT_PERCENT
#define BACKLIGHT_PERCENT 80      // 0-100
#endif

// Sample rates (Hz). I2S and the codecs run at CODEC_RATE with four slots for MIC3 or two for stereo. The wake word and the relay get the microphone at
// MIC_RATE; the relay's speech arrives at SPK_RATE and audio.cpp doubles it to CODEC_RATE.
#define CODEC_RATE 48000
#define MIC_RATE   16000
#define SPK_RATE   24000

// ---- The face: Crescent (docs/design/faces/README.md; ui.cpp draws it) ----
// One colour for the face, its labels and accents on warm black. The relay's personal look (ui_set_look) replaces the
// face and accent colours; the background stays.
#define UI_BG_RGB          0x100E0C   // warm black behind the face and the cards
#define FACE_RGB_DEFAULT   0xFFC56B   // amber: the eyes, the mouth, the pupils
#define ACCENT_RGB_DEFAULT 0xFFC56B   // labels, the badge, the Allow button

// ---- Device config (stored in NVS, set via captive portal) ----
// Installer previews report the same revision as their manifest. A release supersedes its own previews.
#define FW_RELEASE "0.9"
#ifdef FW_DEV_REVISION
#define OHH_STRINGIFY_INNER(x) #x
#define OHH_STRINGIFY(x) OHH_STRINGIFY_INNER(x)
#define FW_VERSION FW_RELEASE "-dev." OHH_STRINGIFY(FW_DEV_REVISION)
#else
#define FW_VERSION FW_RELEASE
#endif
// Name shown on the screen and in the setup hotspot/page (ASCII only: the built-in fonts have no umlauts). The
// spoken name and persona live on the relay (assistantName in the relay's config.json): keep the two the same.
#ifndef ASSISTANT_NAME
#define ASSISTANT_NAME "Orb"
#endif
#define PORTAL_SSID_PREFIX ASSISTANT_NAME "-"

// ---- Locale. On-screen text lives in i18n.h; the voice language and the spoken time/weather are the relay's. ----
#ifndef UI_LANG_DE
#define UI_LANG_DE 1              // 1 = German screen text, dates and setup page; 0 = English
#endif
#ifndef CLOCK_24H
#define CLOCK_24H 1               // 0 = 12-hour clock (9:41), 1 = 24-hour clock (21:41)
#endif
#ifndef TEMP_CELSIUS
#define TEMP_CELSIUS 1            // the relay sends Fahrenheit ({"wx":..,"f":72}); 1 = show it converted to Celsius
#endif
// POSIX TZ for the on-device clock, alarms and watch faces (Europe/Berlin). The relay does not send a timezone, so
// each device keeps its own: change it over USB with the serial command `TZ <posix string>` (stored in NVS).
#ifndef DEFAULT_TZ
#define DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3"
#endif
#define BOOT_COUNT_RESET   3       // 3 quick power cycles => wipe Wi-Fi + reopen portal
#define BOOT_COUNT_WINDOW_MS 8000  // a boot counts as "quick" if we are powered off again within this

// Wake words: microWakeWord models (TFLite Micro, wake_tflm.cpp), one per bot, kept in the "model" flash partition
// (wake_store.cpp) and sent by the relay (relay/src/bots.ts); "Okay Nabu" is the default bot's. Tap-to-talk always works.
#ifndef WAKE_WORD_ENABLED
#define WAKE_WORD_ENABLED 1
#endif
// Build fallback only: WAKE_ESPSR=1 (EXTRA_FLAGS=-DWAKE_ESPSR=1) uses esp-sr WakeNet "Hi ESP" from srmodels.bin in the
// model partition instead, with no bots (README_BUILD.md). Kept for a board where TFLite Micro would not run.
#ifndef WAKE_ESPSR
#define WAKE_ESPSR 0
#endif
#define WAKE_MAX_MODELS 16    // engine slots; the flash store and the relay's per-board limit allow fewer
// A wake-word turn starts with this much of the microphone from before the detection (audio.cpp, relay/src/preroll.ts).
#define PREROLL_MS 1500
// The stop word ("Stopp"/"stop": stop_model.h, trained with tools/wakeword, see its README): heard only while the
// device speaks or an alarm rings. Only the minis enable interruption during replies. P4 pauses the wake
// engine during replies even with the playback reference enabled (README_BUILD.md, "Stop word").
#ifndef STOP_WORD
#if AUDIO_ECHO_REF && !WAKE_ESPSR && WAKE_WORD_ENABLED && __has_include("stop_model.h")
#define STOP_WORD 1
#else
#define STOP_WORD 0
#endif
#endif

// TLS (a wss:// RELAY_URL): check the relay's certificate (WebSocket and OTA download) against the CA bundle built into
// the esp32 core. Without it anyone on the network path could read the device token and push firmware. 0 = old insecure
// behaviour. A ws:// relay on the LAN has no TLS at all: the token and the firmware download travel in the clear there.
#ifndef RELAY_TLS_VERIFY
#define RELAY_TLS_VERIFY 1
#endif

// AirPlay 2 speaker (src/airplay/, docs/airplay2/README.md): the device shows up as "<ASSISTANT_NAME>" in the AirPlay
// list of Macs and iPhones. Music is ducked while the assistant listens and muted while it speaks or an alarm rings.
// 0 leaves the whole receiver out of the image. Off by default: current Macs stop at FairPlay setup (/fp-setup),
// which needs Apple's fixed reply tables; the clean-room rule keeps Apple material out (docs/airplay2/STATUS.md).
// Set 1 only to test pairing and the receiver up to that step.
#ifndef AIRPLAY_ENABLED
#define AIRPLAY_ENABLED 0
#endif
