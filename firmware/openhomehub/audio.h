#pragma once
#include <Arduino.h>

// Microphone, speaker, volume and wake word (audio.cpp). Call audio_init() once at boot, before wake_begin().
void audio_init();
void audio_loop();                                 // from loop(): on the P4 boards, watches the external amplifier's rail and faults

// --- microphone: MIC_RATE mono PCM16 for the relay ---
// on: start filling the relay ring (emptied first), with the last PREROLL_MS first when withPreRoll (a wake word's
// turn); returns the pre-roll's samples and, in endUs, when its newest one was taken. off: stop.
size_t audio_mic_stream(bool on, bool withPreRoll = false, int64_t* endUs = nullptr);
size_t audio_read_mic(int16_t* out, size_t maxSamples, uint32_t timeoutMs);   // samples copied, 0 on timeout

// --- speaker: SPK_RATE mono PCM16, queued in PSRAM and played by a task ---
void    audio_play(const int16_t* samples, size_t count);
void    audio_stream_begin();                      // a reply starts: hold playback until enough is buffered
void    audio_stream_end();                        // the reply is complete: play out what is queued
void    audio_flush_playback();                    // drop everything queued (barge-in, stop)
bool    audio_playing();
uint8_t audio_out_level();                         // 0..255, how loud the speech playing now is (drives the face)
void    audio_chime(int kind);                     // 0 result ready, 1 alarm, 2 volume tick

// --- volume and mute, both kept in NVS ---
int  audio_volume_level();                         // 0 .. audio_volume_levels() - 1
int  audio_volume_levels();
// unmute: a step by hand or by voice also ends a mute; Matter's level changes pass false.
void audio_set_volume_level(int level, bool chime, bool unmute = true);
bool audio_muted();
void audio_set_muted(bool muted);                  // silences speech and chimes
void audio_mute_bypass(bool on);                   // a ringing alarm or timer is heard even when muted
void audio_on_volume_change(void (*cb)());         // runs after every level or mute change

// --- wake word: the bots' microWakeWord models, or esp-sr WakeNet in a WAKE_ESPSR=1 build ---
bool        wake_begin(void (*onWake)());          // false without a usable engine; a tap still starts a turn
void        wake_pause();                          // while a turn streams to the relay
void        wake_resume();
const char* wake_last_bot();                       // bot whose wake word fired last; "" for the default bot
// The last detection: when its audio was heard (esp_timer_get_time) and how long before that the model's score rose
// (riseMs UINT32_MAX when the engine cannot say). false when there is none.
bool        wake_last_detection(int64_t* atUs, uint32_t* riseMs);
// The stop word ("Stopp"/"stop", stop_model.h) on the boards with echo cancelling: loaded once, heard only while
// wake_stop_listen(true). false when this build has none.
bool        wake_stop_begin(void (*onStop)());
void        wake_stop_listen(bool on);

// Serial diagnostics: TONE, MIC, MICDUMP, AUDIO?, VOL n, CHIME, SPK ... (docs/sound.md), CUTOFF / WAKE? / WAKETEST.
void audio_debug_command(const String& c);
