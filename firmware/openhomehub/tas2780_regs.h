#pragma once
// TI TAS2780 set-up as data, for the Music devices' amplifier module (amp_tas2780.cpp). Plain C++ (no Arduino), so the
// host tests (dsp_host/) build it and check every value against the datasheet SLOSE75B, and the speaker chain
// (speaker_dsp.cpp) stages its volts from the same amplifier level the register is written with: one number,
// AMP_LEVEL_DBV, decides both, so the gain in the chip and the limits in the chain cannot drift apart.
// Section numbers are those of SLOSE75B (revised March 2023).
#include <stdint.h>
#include <stddef.h>
#include <math.h>

namespace tas2780 {

// ---- amplifier level -------------------------------------------------------------------------------------------
// The rms output for a full-scale sine with the digital volume at 0 dB (8.4.2.3, equation 1: VAMP = input dBFS + DVC +
// AMP_LEVEL). 15.5 dBV = 5.957 Vrms = 8.42 V peak: the -1 dBFS ceiling then gives 8.1 W of sine into the ND65-4's
// 3.5 ohm, about half its 15 W rating, and 0.845 x 9 V passes it unclipped (docs/sound.md). TI's PWR_MODE0 script
// (10.2) and Pimoroni's driver write 21 dBV (CHNL_0 = 0xA8); copying either would be 5.5 dB hotter than the chain is
// staged for, which is why the register value is never written down on its own.
static constexpr float AMP_LEVEL_DBV = 15.5f;

// CHNL_0 AMP_LEVEL[4:0] (8.9.9, the 48 ksps column; the stream is 48 kHz): 00h = 11.0 dBV up to 14h = 21.0 dBV in
// 0.5 dB steps, 15h to 1Fh reserved. -1 for a level the table does not have.
constexpr int amp_level_code(float dbv) {
  float c = (dbv - 11.0f) * 2.0f;
  int i = (int)c;
  return (c == (float)i && i >= 0 && i <= 0x14) ? i : -1;
}
constexpr float amp_level_dbv(int code) { return 11.0f + 0.5f * (float)code; }
// CHNL_0: CDS_MODE[1:0] in bits 7-6, AMP_LEVEL[4:0] in bits 5-1, bit 0 reserved (0).
enum : uint8_t { CDS_Y_BRIDGE_HIGH = 0, CDS_VBAT1S_ONLY = 1, CDS_PVDD_ONLY = 2, CDS_Y_BRIDGE_LOW = 3 };
constexpr uint8_t chnl0(uint8_t cdsMode, int levelCode) { return (uint8_t)(((cdsMode & 3) << 6) | ((levelCode & 0x1F) << 1)); }
// Speaker peak volts for a full-scale sine at a level (what the chain calls full scale; the supply decides how much of
// it comes out unclipped, 8.4.2.3 equation 2).
inline float full_scale_volts_peak(float dbv) { return 1.41421356f * powf(10.0f, dbv / 20.0f); }

static_assert(amp_level_code(AMP_LEVEL_DBV) >= 0, "AMP_LEVEL_DBV is not a level of the CHNL_0 table (8.9.9)");

// ---- registers (page 0 unless named; 8.9.1, 8.9.2, 8.9.4) -----------------------------------------------------
enum : uint8_t {
  REG_PAGE = 0x00, REG_SW_RESET = 0x01, REG_MODE_CTRL = 0x02, REG_CHNL_0 = 0x03, REG_DC_BLK0 = 0x04, REG_DC_BLK1 = 0x05,
  REG_TDM_CFG0 = 0x08, REG_TDM_CFG1 = 0x09, REG_TDM_CFG2 = 0x0A, REG_TDM_CFG5 = 0x0E, REG_TDM_CFG6 = 0x0F, REG_DVC = 0x1A,
  REG_NG_CFG0 = 0x35, REG_INT_MASK0 = 0x3B, REG_INT_MASK4 = 0x3D, REG_INT_MASK2 = 0x40, REG_INT_MASK3 = 0x41,
  REG_INT_LTCH0 = 0x49, REG_INT_LTCH1 = 0x4A, REG_INT_LTCH1_0 = 0x4B, REG_INT_LTCH2 = 0x4F, REG_INT_LTCH3 = 0x50,
  REG_PVDD_MSB = 0x54, REG_PVDD_LSB = 0x55, REG_TEMP = 0x56, REG_INT_CLK_CFG = 0x5C, REG_CLK_CFG = 0x68, REG_PVDD_UVLO = 0x71,
  REG_BOOK = 0x7F,
  // page 0x01 (8.9.103 to 8.9.117) and page 0xFD (8.9.175)
  P1_INIT_0 = 0x17, P1_LSR = 0x19, P1_INIT_1 = 0x21, P1_INIT_2 = 0x35, P1_INT_LDO = 0x36, P1_TG_EN = 0x47, PFD_INIT_3 = 0x3E,
};

// MODE_CTRL (8.9.8). BOP_SRC = 1: PVDD is the supply the chip watches and its under-voltage lockout is on (TI's own
// sequences for a PVDD-only supply set it, 10.2 and 10.4). ISNS_PD = VSNS_PD = 1: the current and voltage sense
// converters stay off, nothing reads them. MODE: 010b software shutdown, 001b active with mute, 000b active.
static const uint8_t MODE_BASE = 0x98, MODE_MASK = 0x07;
static const uint8_t MODE_SHUTDOWN = MODE_BASE | 0x02, MODE_MUTE = MODE_BASE | 0x01, MODE_ACTIVE = MODE_BASE;
// INT_CLK_CFG (8.9.84): reset value 19h plus INT_LTCH_CLR (bit 2, self-clearing): clears the latched faults.
static const uint8_t INT_CLK_CFG_CLEAR = 0x1D;

struct RegWrite { uint8_t page, reg, value; };

// 10.1 "Power Up and Software Reset": TI's fixed sequence around a software reset, also to be used after power-up.
// Its writes on page 0xFD and to page 1's 0x37 are not described in the register map; the values are TI's.
static const RegWrite BEFORE_RESET[] = {
  { 0x01, 0x37, 0x3A }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xC1 },
  { 0x01, P1_LSR, 0xC0 }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xD5 },
};
static const RegWrite AFTER_RESET[] = {
  { 0x01, 0x37, 0x3A }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xC1 }, { 0xFD, 0x06, 0xD5 },
  // The rest of TI's start-up script for a Class-D stage on PVDD alone (10.2, PWR_MODE0): INIT_0 = C8h (SAR_IDLE = 1,
  // TI's "SARBurstMask=0"), LSR modulation, comparator hysteresis off, lower noise, the optimal Dmin. INIT_0 is C8h
  // in every script whose Class-D runs on PVDD or VBAT1S alone or on the high-power Y-bridge (PWR_MODE0, 1 and 3, 10.2
  // to 10.5) and in Pimoroni's driver for this module, which uses the same supply arrangement as this one (CDS_MODE
  // 10b, VBAT1S from the internal LDO); only PWR_MODE2, the low-power Y-bridge (CDS_MODE 11b), writes C0h. The
  // value goes with the Class-D supply mode, and that is PVDD only here.
  { 0x01, P1_INIT_0, 0xC8 }, { 0x01, P1_LSR, 0x00 }, { 0x01, P1_INIT_1, 0x00 }, { 0x01, P1_INIT_2, 0x74 },
  { 0xFD, 0x0D, 0x0D }, { 0xFD, PFD_INIT_3, 0x4A }, { 0xFD, 0x0D, 0x00 },
  // Stay in software shutdown while the rest is written (8.5.3: registers keep their state there).
  { 0x00, REG_MODE_CTRL, MODE_SHUTDOWN },
  // CHNL_0 (8.9.9): CDS_MODE = 10b (the output stage on PVDD only, 8.4.2.6) and the amplifier level above.
  { 0x00, REG_CHNL_0, chnl0(CDS_PVDD_ONLY, amp_level_code(AMP_LEVEL_DBV)) },
  // DC_BLK0 (8.9.10): VBAT1S_MODE = 1 (generated from PVDD; the module has only capacitors on VBAT1S, and 8.4.2.4 wants
  // the bit set before leaving shutdown), spread spectrum on and the 2 Hz DC blocker as reset.
  { 0x00, REG_DC_BLK0, 0xA1 },
  // DC_BLK1 (8.9.11): thermal foldback on (8.4.7; reset has it off). From 115 C die temperature (reset threshold,
  // 8.9.151) it turns the level down by up to 9 dB instead of letting the chip run into its 142 C shutdown. It only
  // ever lowers the level, so the excursion and peak limits of the speaker chain still hold.
  { 0x00, REG_DC_BLK1, 0x49 },
  // The audio bus as the ESP32 sends it: I2S (Philips), 48 kHz, 16-bit slots, 64 clocks with MIC3 or 32 in stereo, the
  // same sample left and right. TDM_CFG0 (8.9.14): sample rate detected by the chip, frame starts when FSYNC falls.
  // TDM_CFG1 (8.9.15): left-justified in the slot, slot 0 begins one bit clock after the edge (8.4.1: 1 for I2S),
  // data taken on the rising edge. TDM_CFG2 (8.9.16): mono from the left slot, 16-bit word in a 16-bit slot. The
  // right slot's last bit falls after the next frame edge, which 8.4.1 says reads as silence: left only.
  { 0x00, REG_TDM_CFG0, 0x09 }, { 0x00, REG_TDM_CFG1, 0x02 }, { 0x00, REG_TDM_CFG2, 0x10 },
  // TDM_CFG5 / TDM_CFG6 (8.9.20, 8.9.21): no voltage or current sense words on SDOUT, the pin is not connected.
  { 0x00, REG_TDM_CFG5, 0x02 }, { 0x00, REG_TDM_CFG6, 0x00 },
  // DVC (8.9.32): digital volume 0 dB. The volume is the speaker chain's.
  { 0x00, REG_DVC, 0x00 },
  // NG_CFG0 (8.9.59): noise gate off (reset has it on). It would switch the output stage off during silence; the
  // rail is measured during silence, and the datasheet does not say that the SAR converter keeps running then.
  { 0x00, REG_NG_CFG0, 0xB9 },
  // Interrupt masks (8.9.63 to 8.9.67): everything masked, IRQZ is not connected. The latched registers still
  // record (8.6.2 reads warnings there that are masked by default).
  { 0x00, REG_INT_MASK0, 0xFF }, { 0x00, REG_INT_MASK4, 0xFF }, { 0x00, REG_INT_MASK2, 0xFF }, { 0x00, REG_INT_MASK3, 0xFF },
  // PVDD_UVLO (8.9.99): 1.753 V + 4 x 0.337 V = 3.10 V, just above the 3 V the chip works down to (6.3), so a 5 V
  // supply that sags under load keeps playing. The internal VBAT1S regulator gives up earlier (4 V, 6.5).
  { 0x00, REG_PVDD_UVLO, 0x04 },
  // A clean start for read_faults().
  { 0x00, REG_INT_CLK_CFG, INT_CLK_CFG_CLEAR },
};
// Left at their reset values on purpose: the supply tracking limiter (LIM_EN = 0, 8.9.33) and brown-out prevention
// (BOP_EN = 0, 8.9.35). The speaker chain stages its ceiling and gains for the measured rail; a second gain rider
// with its own time constants behind the peak limiter would only pump. The over-current and over-temperature
// shutdowns and the power-stage temperature detection (TG_EN, 8.9.117) are on at reset and stay on.

// What has to read back before the output stage may run, and in every service pass: the page-0 registers of
// AFTER_RESET except MODE_CTRL's mode bits (they change with mute and faults) and INT_CLK_CFG (its clear bit clears
// itself). An AVDD dip resets every register at once (8.6), and the reset values of CHNL_0 (28h: 21 dBV on the
// Y-bridge), DC_BLK0 (21h: VBAT1S expected from outside, where the module has only capacitors), TDM_CFG2 and
// PVDD_UVLO, among others, differ from these: a reset cannot go unnoticed. `reset` is the datasheet's value, for the
// host test that checks exactly that.
struct RegCheck { uint8_t reg, mask, value, reset; };
static const RegCheck CONFIG_CHECK[] = {
  { REG_MODE_CTRL, (uint8_t)~MODE_MASK, MODE_BASE, 0x1A },
  { REG_CHNL_0, 0xFE, chnl0(CDS_PVDD_ONLY, amp_level_code(AMP_LEVEL_DBV)), 0x28 },
  { REG_DC_BLK0, 0xFF, 0xA1, 0x21 }, { REG_DC_BLK1, 0xFF, 0x49, 0x41 },
  { REG_TDM_CFG0, 0xFF, 0x09, 0x09 }, { REG_TDM_CFG1, 0xFF, 0x02, 0x02 }, { REG_TDM_CFG2, 0xFF, 0x10, 0x0A },
  { REG_TDM_CFG5, 0xFF, 0x02, 0x42 }, { REG_TDM_CFG6, 0xFF, 0x00, 0x40 }, { REG_DVC, 0xFF, 0x00, 0x00 },
  { REG_NG_CFG0, 0xFF, 0xB9, 0xBD },
  { REG_INT_MASK0, 0xFF, 0xFF, 0xFC }, { REG_INT_MASK4, 0xFF, 0xFF, 0xDF }, { REG_INT_MASK2, 0xFF, 0xFF, 0xF6 },
  { REG_INT_MASK3, 0xFF, 0xFF, 0x00 }, { REG_PVDD_UVLO, 0xFF, 0x04, 0x02 },
};

// ---- identification --------------------------------------------------------------------------------------------
// The register map has no identity or revision register, so probe() checks registers whose documented reset values
// are unusual and which the set-up never writes: they read the same after power-up and after a restart of the
// firmware with the amplifier still configured. `value` is the reset value.
struct RegSig { uint8_t reg, value; };
static const RegSig SIGNATURE_P0[] = {
  { 0x0B, 0x80 },   // LIM_MAX_ATTN (8.9.17)
  { 0x1B, 0x62 },   // LIM_CFG0 (8.9.33)
  { 0x1C, 0x32 },   // LIM_CFG1 (8.9.34)
  { 0x1E, 0x32 },   // BOP_CFG1 (8.9.36)
  { 0x36, 0xAD },   // NG_CFG1 (8.9.60)
  { 0x37, 0xA8 },   // LVS_CFG0 (8.9.61)
  { 0x6A, 0x12 },   // LV_EN_CFG (8.9.92)
};
// Page 1 as a TAS2780 that was stopped in the middle of the set-up can be left on it: two registers the set-up never
// writes at their reset values, INT_LDO 08h (8.9.107) and TG_EN ABh (8.9.117), and INIT_0 at its reset D0h or at what
// AFTER_RESET writes.
static const RegSig SIGNATURE_P1[] = { { P1_INT_LDO, 0x08 }, { P1_TG_EN, 0xAB } };
static const uint8_t P1_INIT_0_SEEN[] = { 0xD0, 0xC8 };
// Page 0xFD's only documented register, INIT_3 (8.9.175): reset 45h, or what AFTER_RESET writes.
static const uint8_t PFD_INIT_3_SEEN[] = { 0x45, 0x4A };

}  // namespace tas2780
