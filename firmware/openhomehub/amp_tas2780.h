#pragma once
// External speaker amplifier for the Music devices: TI TAS2780 (mono, I2S in, class D) on Pimoroni's "Audio Amp Module
// for Yukon" (PIM689), fed from a 9 V rail and found on the codecs' I2C bus at AMP_TAS2780_ADDR. audio.cpp uses it
// instead of the board's NS4150B when it answers (SPK AMP, docs/sound.md); without it everything plays as before.
//
// Written from TI's datasheet SLOSE75B (TAS2780, revised March 2023); the comments name its sections. The driver sets
// the amplifier up as a fixed-gain stage (15.5 dBV at digital full scale, no in-chip level riding), because the speaker
// chain (speaker_dsp.cpp) already limits in volts and has to know what reaches the speaker. Every I2C transfer is
// checked: a call returns false as soon as one fails, and the caller falls back to the board's amplifier.
#include <stdint.h>
#include <stddef.h>

namespace tas2780 {

// True only for a TAS2780: an acknowledge at the address is not enough, the registers must read as the datasheet says.
bool probe(uint8_t addr);
// True when anything acknowledges the address (for SPK AMP ext, where the owner says the chip is there).
bool answers(uint8_t addr);

// Software reset and the whole configuration; the chip stays in software shutdown, so this needs no I2S clocks.
bool begin(uint8_t addr);

// Leaves software shutdown, muted. Call only with BCLK and FSYNC running on the chip's pins (8.6: entering active mode
// without clocks raises a clock error and puts the chip back into shutdown).
bool start();

// Mute keeps the output stage switching but passes no audio (8.5.4); the chip ramps the volume itself.
bool set_mute(bool muted);

// The supply at the PVDD pin and the die temperature, from the chip's SAR converter (8.4.3). false: no answer on I2C.
// read_pvdd() passes on whatever the converter holds, also 0 V (not converted yet, or nothing on the rail).
bool read_pvdd(float* volts);
bool read_temp(float* degC);

// The clocks as the chip detected them: bit clocks per frame (32 for this firmware) and the sample rate family in kHz
// (48 stands for 44.1 or 48). 0 in either: no valid clock, which on a new build means the BCLK or FSYNC wire.
bool read_clocks(int* bclkPerFrame, int* rateKHz);

// Latched faults since the last clear (8.6, table 8-7). The first row leaves the chip in software shutdown until
// recover(); the second row reports only (a clock error ends by itself once the clocks are valid again).
enum Fault : uint16_t {
  FAULT_OVER_CURRENT = 1 << 0, FAULT_OVER_TEMP = 1 << 1, FAULT_PVDD_UVLO = 1 << 2, FAULT_VBAT_SUPPLY = 1 << 3,
  FAULT_POWER_STAGE_TEMP = 1 << 4, FAULT_INTERNAL = 1 << 5,
  FAULT_CLOCK = 1 << 8, WARN_TEMP = 1 << 9, WARN_POWER_STAGE_TEMP = 1 << 10,
};
static const uint16_t FAULTS_STOPPING = 0x00FF;
bool read_faults(uint16_t* faults, bool clear);            // clear: the latches are reset if any fault was set
// "over-current, PVDD under-voltage" for a log line; "none" for 0.
const char* fault_text(uint16_t faults, char* buf, size_t len);

// After a stopping fault: through software shutdown, clear the latches, and back to the state before (8.6).
bool recover();

}  // namespace tas2780
