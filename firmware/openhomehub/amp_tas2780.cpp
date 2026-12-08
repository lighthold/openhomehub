// TI TAS2780 on the codecs' I2C bus: see amp_tas2780.h. Section numbers are those of the datasheet SLOSE75B.
//
// How the module is wired (Pimoroni PIM689 schematic) decides the configuration:
// - ADDR to GND: 7-bit address 0x38 (table 8-2 lists it shifted, 0x70).
// - VBAT1S has only its capacitors: the chip makes that supply itself from PVDD (VBAT1S_MODE = 1) and the output stage
//   switches on PVDD alone (CDS_MODE = 10b), the combination 8.4.2.6 names for a PVDD-only supply. The Y-bridge of
//   TI's PWR_MODE2 (11.1) is left out on purpose: it wants PVDD at least 2.5 V above the internal 4.8 V, and this
//   amplifier should also play, more quietly, from a plain 5 V supply.
// - SDZ is tied to 3V3, so the chip is switched by I2C only; SDOUT and IRQZ go nowhere on our side, so nothing is sent
//   back on the audio bus and every interrupt is masked. Faults are read from the latched registers instead.
#include "config.h"
#if AUDIO_ES8311_ES7210
#include "amp_tas2780.h"
#include <Arduino.h>
#include <Wire.h>

namespace tas2780 {

// Register addresses, page 0 unless named otherwise (8.9.1, 8.9.2, 8.9.4).
enum : uint8_t {
  REG_PAGE = 0x00, REG_SW_RESET = 0x01, REG_MODE_CTRL = 0x02, REG_CHNL_0 = 0x03, REG_DC_BLK0 = 0x04, REG_DC_BLK1 = 0x05,
  REG_TDM_CFG0 = 0x08, REG_TDM_CFG1 = 0x09, REG_TDM_CFG2 = 0x0A, REG_TDM_CFG5 = 0x0E, REG_TDM_CFG6 = 0x0F, REG_DVC = 0x1A,
  REG_NG_CFG0 = 0x35, REG_INT_MASK0 = 0x3B, REG_INT_MASK4 = 0x3D, REG_INT_MASK2 = 0x40, REG_INT_MASK3 = 0x41,
  REG_INT_LTCH0 = 0x49, REG_INT_LTCH1 = 0x4A, REG_INT_LTCH1_0 = 0x4B, REG_INT_LTCH2 = 0x4F, REG_INT_LTCH3 = 0x50,
  REG_PVDD_MSB = 0x54, REG_PVDD_LSB = 0x55, REG_TEMP = 0x56, REG_INT_CLK_CFG = 0x5C, REG_CLK_CFG = 0x68, REG_PVDD_UVLO = 0x71,
  REG_BOOK = 0x7F,
};

// MODE_CTRL (8.9.8). BOP_SRC = 1: PVDD is the supply the chip watches and its under-voltage lockout is on (TI's own
// sequences for a PVDD-only supply set it, 10.2 and 10.4). ISNS_PD = VSNS_PD = 1: the current and voltage sense
// converters stay off, nothing reads them. MODE: 010b software shutdown, 001b active with mute, 000b active.
static const uint8_t MODE_BASE = 0x98, MODE_SHUTDOWN = MODE_BASE | 0x02, MODE_MUTE = MODE_BASE | 0x01, MODE_ACTIVE = MODE_BASE;

static uint8_t s_addr = 0;
static bool s_muted = true;        // what the caller last asked for; recover() goes back to it

static bool wr(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(s_addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

static bool rd(uint8_t reg, uint8_t* value) {
  Wire.beginTransmission(s_addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;        // repeated start before the read
  if (Wire.requestFrom(s_addr, (uint8_t)1) != 1) return false;
  *value = (uint8_t)Wire.read();
  return true;
}

struct RegWrite { uint8_t page, reg, value; };

// Writes a list, switching the page where it changes, and always ends on page 0 (every other function expects it).
static bool write_all(const RegWrite* list, size_t count) {
  bool ok = true;
  uint8_t page = 0xFF;                                       // unknown: select the first entry's page
  for (size_t i = 0; i < count && ok; i++) {
    if (list[i].page != page) { page = list[i].page; ok = wr(REG_PAGE, page); }
    if (ok) ok = wr(list[i].reg, list[i].value);
  }
  return wr(REG_PAGE, 0) && ok;
}

bool answers(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// The register map has no identity or revision register, so the check is a set of registers whose documented reset
// values are unusual and which begin() never writes: they read the same after power-up and after a restart of the
// firmware with the amplifier still configured. Another chip at this address (a touch controller, a humidity sensor,
// a port expander) does not answer all seven like this.
bool probe(uint8_t addr) {
  static const uint8_t signature[][2] = {
    { 0x0B, 0x80 },   // LIM_MAX_ATTN (8.9.17)
    { 0x1B, 0x62 },   // LIM_CFG0 (8.9.33)
    { 0x1C, 0x32 },   // LIM_CFG1 (8.9.34)
    { 0x1E, 0x32 },   // BOP_CFG1 (8.9.36)
    { 0x36, 0xAD },   // NG_CFG1 (8.9.60)
    { 0x37, 0xA8 },   // LVS_CFG0 (8.9.61)
    { 0x6A, 0x12 },   // LV_EN_CFG (8.9.92)
  };
  if (!answers(addr)) return false;
  s_addr = addr;
  uint8_t v = 0;
  if (!rd(REG_PAGE, &v)) return false;
  // Only a restart in the middle of begin() leaves another page selected; nothing is written to a chip that reads 0.
  if (v != 0 && !wr(REG_PAGE, 0)) return false;
  if (!rd(REG_BOOK, &v) || v != 0) return false;             // this driver never leaves book 0 (8.3.2)
  for (const auto& s : signature) {
    if (!rd(s[0], &v)) return false;
    if (v != s[1]) {
      Serial.printf("[amp] the device at 0x%02X is not a TAS2780 (register 0x%02X reads 0x%02X, a TAS2780 has 0x%02X)\n", addr, s[0], v, s[1]);
      return false;
    }
  }
  return true;
}

bool begin(uint8_t addr) {
  s_addr = addr;
  s_muted = true;
  // 10.1 "Power Up and Software Reset": TI's fixed sequence around a software reset, to be used after power-up too.
  // Its registers on pages 0x01 and 0xFD are not described in the register map; the values are TI's.
  static const RegWrite beforeReset[] = {
    { 0x01, 0x37, 0x3A }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xC1 },
    { 0x01, 0x19, 0xC0 }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xD5 },
  };
  static const RegWrite afterReset[] = {
    { 0x01, 0x37, 0x3A }, { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x06, 0xC1 }, { 0xFD, 0x06, 0xD5 },
    // 10.4 (the internally generated VBAT1S supply): SAR and comparator settings, LSR modulation, lower noise, Dmin.
    { 0x01, 0x17, 0xC0 }, { 0x01, 0x19, 0x00 }, { 0x01, 0x21, 0x00 }, { 0x01, 0x35, 0x74 },
    { 0xFD, 0x0D, 0x0D }, { 0xFD, 0x3E, 0x4A }, { 0xFD, 0x0D, 0x00 },
    // Stay in software shutdown while the rest is written (8.5.3: registers keep their state there).
    { 0x00, REG_MODE_CTRL, MODE_SHUTDOWN },
    // CHNL_0 (8.9.9): CDS_MODE = 10b (PVDD only), AMP_LEVEL = 09h = 15.5 dBV at 48 kHz: 5.957 Vrms = 8.42 V peak at
    // digital full scale. speaker_dsp.cpp stages its limits for exactly this figure.
    { 0x00, REG_CHNL_0, 0x92 },
    // DC_BLK0 (8.9.10): VBAT1S_MODE = 1 (generated from PVDD), spread spectrum on and the 2 Hz DC blocker as reset.
    { 0x00, REG_DC_BLK0, 0xA1 },
    // DC_BLK1 (8.9.11): thermal foldback on (8.4.7; reset has it off). From 115 C die temperature (reset threshold,
    // 8.9.151) it turns the level down by up to 9 dB instead of letting the chip run into its 142 C shutdown. It only
    // ever lowers the level, so the excursion and peak limits of the speaker chain still hold.
    { 0x00, REG_DC_BLK1, 0x49 },
    // The audio bus as the ESP32 sends it: I2S (Philips), 48 kHz, 16-bit stereo frames, 32 bit clocks per frame, the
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
    // INT_CLK_CFG (8.9.84): reset value plus INT_LTCH_CLR, a clean start for read_faults().
    { 0x00, REG_INT_CLK_CFG, 0x1D },
  };
  // Left at their reset values on purpose: the supply tracking limiter (LIM_EN = 0, 8.9.33) and brown-out prevention
  // (BOP_EN = 0, 8.9.35). The speaker chain stages its ceiling and gains for the measured rail; a second gain rider
  // with its own time constants behind the peak limiter would only pump. The over-current and over-temperature
  // shutdowns and the power-stage temperature detection (TG_EN, 8.9.117) are on at reset and stay on.
  if (!write_all(beforeReset, sizeof beforeReset / sizeof beforeReset[0])) return false;
  // Page 0 is selected. Book 0, then the reset (8.9.7: every register back to its reset value) as the last write
  // before the pause: section 11 asks for at least 1 ms after a reset before the next command.
  if (!wr(REG_BOOK, 0x00) || !wr(REG_SW_RESET, 0x01)) return false;
  delay(2);
  if (!write_all(afterReset, sizeof afterReset / sizeof afterReset[0])) return false;
  // What the level and the supply arrangement depend on must have arrived.
  static const uint8_t expect[][2] = { { REG_MODE_CTRL, MODE_SHUTDOWN }, { REG_CHNL_0, 0x92 }, { REG_DC_BLK0, 0xA1 }, { REG_TDM_CFG2, 0x10 } };
  for (const auto& e : expect) {
    uint8_t v = 0;
    if (!rd(e[0], &v) || v != e[1]) return false;
  }
  return true;
}

bool start() {
  s_muted = true;
  return wr(REG_MODE_CTRL, MODE_MUTE);
}

bool set_mute(bool muted) {
  s_muted = muted;
  return wr(REG_MODE_CTRL, muted ? MODE_MUTE : MODE_ACTIVE);
}

// PVDD_MSB, PVDD_LSB (8.9.81, 8.9.82): a 12-bit conversion, volts = value / 64; 8.4.3 asks for MSB first.
bool read_pvdd(float* volts) {
  uint8_t msb = 0, lsb = 0;
  if (!rd(REG_PVDD_MSB, &msb) || !rd(REG_PVDD_LSB, &lsb)) return false;
  uint16_t raw = (uint16_t)(msb << 4) | (lsb >> 4);
  *volts = raw / 64.0f;                                      // 0 before the first conversion or without a supply: the caller judges
  return true;
}

// TEMP (8.9.83): degrees Celsius = value - 95.
bool read_temp(float* degC) {
  uint8_t raw = 0;
  if (!rd(REG_TEMP, &raw) || raw == 0) return false;
  *degC = (float)raw - 95.0f;
  return true;
}

bool read_faults(uint16_t* faults, bool clear) {
  uint8_t l0 = 0, l1 = 0, l10 = 0, l2 = 0, l3 = 0;
  if (!rd(REG_INT_LTCH0, &l0) || !rd(REG_INT_LTCH1, &l1) || !rd(REG_INT_LTCH1_0, &l10) || !rd(REG_INT_LTCH2, &l2) || !rd(REG_INT_LTCH3, &l3))
    return false;
  uint16_t f = 0;
  if (l0 & 0x02) f |= FAULT_OVER_CURRENT;                    // IR_OC (8.9.73)
  if (l0 & 0x01) f |= FAULT_OVER_TEMP;                       // IR_OT
  if (l0 & 0x04) f |= FAULT_CLOCK;                           // IR_TDMCE
  if (l1 & 0x40) f |= FAULT_INTERNAL;                        // IR_OTPCRC (8.9.74)
  if (l10 & 0x80) f |= FAULT_CLOCK;                          // IR_PLL_CLK (8.9.75)
  if (l10 & 0x20) f |= FAULT_VBAT_SUPPLY;                    // IR_VBAT1S_UVLO
  if (l2 & 0xF0) f |= WARN_TEMP;                             // IR_TO105 .. IR_TO135 (8.9.76)
  if (l2 & 0x0E) f |= FAULT_VBAT_SUPPLY;                     // IR_LDO_UV, IR_LDO_OV, IR_LDO_OL: the internal VBAT1S regulator
  if (l2 & 0x01) f |= FAULT_PVDD_UVLO;                       // IR_PUVLO
  if (l3 & 0x80) f |= FAULT_POWER_STAGE_TEMP;                // IR_TDTH2 (8.9.77, 8.4.8)
  if (l3 & 0x40) f |= WARN_POWER_STAGE_TEMP;                 // IR_TDTH1: the chip is folding back
  *faults = f;
  if (clear && f && !wr(REG_INT_CLK_CFG, 0x1D)) return false;   // INT_LTCH_CLR, self-clearing (8.9.84)
  return true;
}

// CLK_CFG (8.9.91): what the chip's clock detection found on SBCLK and FSYNC. Reset reads "invalid" in both fields.
bool read_clocks(int* bclkPerFrame, int* rateKHz) {
  static const int16_t ratios[] = { 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 125, 250, 500 };
  uint8_t v = 0;
  if (!rd(REG_CLK_CFG, &v)) return false;
  uint8_t ratio = (v >> 3) & 0x0F, rate = v & 0x07;
  *bclkPerFrame = ratio < sizeof ratios / sizeof ratios[0] ? ratios[ratio] : 0;
  *rateKHz = rate == 4 ? 48 : rate == 5 ? 96 : 0;            // 4: 44.1 or 48 kHz, 5: 88.2 or 96 kHz
  return true;
}

const char* fault_text(uint16_t faults, char* buf, size_t len) {
  static const struct { uint16_t bit; const char* name; } names[] = {
    { FAULT_OVER_CURRENT, "over-current" }, { FAULT_OVER_TEMP, "over-temperature" }, { FAULT_PVDD_UVLO, "PVDD under-voltage" },
    { FAULT_VBAT_SUPPLY, "internal VBAT1S supply" }, { FAULT_POWER_STAGE_TEMP, "power stage over-temperature" },
    { FAULT_INTERNAL, "OTP checksum" }, { FAULT_CLOCK, "clock error" }, { WARN_TEMP, "die above 105 C" },
    { WARN_POWER_STAGE_TEMP, "power stage hot" },
  };
  size_t n = 0;
  if (len) buf[0] = 0;
  for (const auto& e : names) {
    if (!(faults & e.bit)) continue;
    int w = snprintf(buf + n, len - n, "%s%s", n ? ", " : "", e.name);
    if (w < 0 || (size_t)w >= len - n) break;
    n += (size_t)w;
  }
  if (!n) snprintf(buf, len, "none");
  return buf;
}

// 8.6: after an under-voltage, over-current or over-temperature shutdown the chip has to be put into software shutdown
// and the interrupt cleared before it can go active again. The chip itself refuses to restart its output stage within
// 1.5 s of an over-current or over-temperature event, so the caller waits longer than that between attempts.
bool recover() {
  if (!wr(REG_MODE_CTRL, MODE_SHUTDOWN) || !wr(REG_INT_CLK_CFG, 0x1D)) return false;
  delay(2);
  return wr(REG_MODE_CTRL, s_muted ? MODE_MUTE : MODE_ACTIVE);
}

}  // namespace tas2780
#endif
