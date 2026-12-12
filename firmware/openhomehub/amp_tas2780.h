#pragma once
// External speaker amplifier for the Music devices: TI TAS2780 (mono, I2S in, class D) on Pimoroni's "Audio Amp Module
// for Yukon" (PIM689), fed from a 9 V rail and found on the codecs' I2C bus at AMP_TAS2780_ADDR. audio.cpp uses it
// instead of the board's NS4150B when it answers (SPK AMP, docs/sound.md); without it everything plays as before.
//
// Written from TI's datasheet SLOSE75B (TAS2780, revised March 2023); the comments name its sections. The driver sets
// the amplifier up as a fixed-gain stage (tas2780_regs.h: AMP_LEVEL_DBV at digital full scale, no in-chip level
// riding), because the speaker chain (speaker_dsp.cpp) already limits in volts and has to know what reaches the
// speaker. The register values live in tas2780_regs.h, which the host tests check against the datasheet. Every I2C
// transfer is checked: a call returns false as soon as one fails, and the caller falls back to the board's amplifier.
// The output stage is never let out of software shutdown before the set-up has been read back (config_ok()): an AVDD
// dip resets every register (8.6), and the reset values would play 5.5 dB hotter than the chain is staged for, on a
// supply arrangement this module does not have. Calls may come from several tasks; a lock keeps each one whole.
#include <stdint.h>
#include <stddef.h>

namespace tas2780 {

// True only for a TAS2780: an acknowledge at the address is not enough, the registers must read as the datasheet says.
// Only reads, unless the device's page register reads 1 or FDh and that page reads like a TAS2780's (see the .cpp).
bool probe(uint8_t addr);
// True when anything acknowledges the address (for SPK AMP ext, where the owner says the chip is there).
bool answers(uint8_t addr);

// Software reset and the whole configuration, read back; the chip stays in software shutdown, so this needs no I2S
// clocks.
bool begin(uint8_t addr);

// Leaves software shutdown, muted. Call only with BCLK and FSYNC running on the chip's pins (8.6: entering active mode
// without clocks raises a clock error and puts the chip back into shutdown). False, and still in shutdown, when the
// set-up does not read back.
bool start();

// Mute keeps the output stage switching but passes no audio (8.5.4); the chip ramps the volume itself. False, and the
// chip in software shutdown, when the set-up does not read back: restore() then sets it up again.
bool set_mute(bool muted);

// The set-up registers read back as begin() wrote them (tas2780_regs.h, CONFIG_CHECK). False after a register reset,
// or when the chip does not answer.
bool config_ok();
// begin() again on the same address, then out of shutdown into the mute state last asked for. For a chip that lost
// its set-up; needs the I2S clocks, like start().
bool restore();

// The supply at the PVDD pin and the die temperature, from the chip's SAR converter (8.4.3). false: no answer on I2C.
// read_pvdd() passes on whatever the converter holds, also 0 V (not converted yet, or nothing on the rail).
bool read_pvdd(float* volts);
bool read_temp(float* degC);

// The clocks as the chip detected them: bit clocks per frame (64 with MIC3, 32 in stereo) and the sample rate family in kHz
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

// After a stopping fault: through software shutdown, clear the latches, and back to the state before (8.6), but only
// if the set-up still reads back; false otherwise (the chip stays in shutdown; restore() is the way back then).
bool recover();
// Software shutdown, for when the caller gives up on the amplifier for now.
bool shutdown();

}  // namespace tas2780
