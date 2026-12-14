#pragma once
// The wake-word engine (wake_tflm.cpp): several microWakeWord models at once, each in a numbered slot.
#include <stddef.h>
#include <stdint.h>
bool wake_engine_begin(void (*cb)(int slot));          // cb runs in the wake task when a slot's model fires
// Takes `data` (heap_caps memory; freed here on failure and when the slot is removed). nullptr when the model runs,
// else why not: bad_model, bad_schema, no_memory, no_arena, bad_io.
const char* wake_engine_add(int slot, uint8_t* data, size_t len, uint8_t cutoff, uint8_t window, uint32_t arenaBytes);
void wake_engine_remove(int slot);
int  wake_engine_count();
void wake_engine_feed(const int16_t* mono, size_t n);
void wake_engine_set_enabled(bool on);
void wake_engine_test_mode(bool on);
// The device hears its own sound (audio.cpp, minis): stricter detection while on (the echo guard in wake_tflm.cpp).
void wake_engine_set_echo(bool on);
void wake_engine_set_echo_guard(uint32_t holdMs, int gapPct);   // ECHOGUARD, until the next boot
void wake_engine_set_cutoff(int slot, uint8_t cutoff);
void wake_engine_print_stats();
uint32_t wake_engine_fingerprint(uint32_t seed);
// The last detection: when its audio was heard (esp_timer_get_time) and how long before that the firing model's score
// began to rise (preroll.h). false before the first one.
bool wake_engine_last_fire(int64_t* atUs, uint32_t* riseMs);
// The stop word: the model goes in slot WAKE_MAX_MODELS (wake_engine_add); it runs only while set_stop(true), and its
// detection calls this callback (in the wake task) instead of the wake word's.
void wake_engine_set_stop_callback(void (*onStop)());
void wake_engine_set_stop(bool on);
bool wake_engine_has_stop();
