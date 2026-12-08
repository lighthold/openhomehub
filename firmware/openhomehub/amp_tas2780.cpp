// TI TAS2780 on the codecs' I2C bus: see amp_tas2780.h. Section numbers are those of the datasheet SLOSE75B; the
// register values and the reasons for them are in tas2780_regs.h.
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
#include "tas2780_regs.h"
#include <Arduino.h>
#include <Wire.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace tas2780 {

static uint8_t s_addr = 0;
static bool s_muted = true;        // what the caller last asked for; recover() and restore() go back to it

// One lock for every public call: the set-up switches pages, and a mute from the Matter task or the volume keys in
// between would land on the wrong page. Recursive, because restore() calls begin() and set_mute().
static SemaphoreHandle_t lock_handle() {
  static SemaphoreHandle_t h = xSemaphoreCreateRecursiveMutex();
  return h;
}
struct Lock {
  Lock() { xSemaphoreTakeRecursive(lock_handle(), portMAX_DELAY); }
  ~Lock() { xSemaphoreGiveRecursive(lock_handle()); }
};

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

static bool reads_as(uint8_t reg, const uint8_t* seen, size_t n) {
  uint8_t v = 0;
  if (!rd(reg, &v)) return false;
  for (size_t i = 0; i < n; i++) if (v == seen[i]) return true;
  return false;
}

bool answers(uint8_t addr) {
  Lock l;
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// Reads only, as long as the device's page register reads 0 (power-up, and wherever this driver leaves the chip).
// Page 1 or FDh means a TAS2780 stopped in the middle of begin() (a restart of the firmware then, with the module still
// powered), or another device. Neither page has an identity register, so the check reads what the datasheet
// documents there (tas2780_regs.h: SIGNATURE_P1, PFD_INIT_3_SEEN) and only a device that matches gets the one write
// that is unavoidable: page 0 into register 0, without which the TAS2780's page-0 signature cannot be read at all. The
// residual risk is a foreign device at 0x38 whose register 0 reads 1 and whose registers 17h, 36h and 47h read like a
// TAS2780's page 1 (or 0 reads FDh and 3Eh reads 45h or 4Ah): it gets 0 written to its register 0, once. Any other
// page value, and the device is left alone (a TAS2780 left like that is found again after a power cycle).
bool probe(uint8_t addr) {
  Lock l;
  Wire.beginTransmission(addr);
  if (Wire.endTransmission() != 0) return false;
  s_addr = addr;
  uint8_t v = 0;
  if (!rd(REG_PAGE, &v)) return false;
  if (v == 0x01) {
    for (const RegSig& s : SIGNATURE_P1) { uint8_t r = 0; if (!rd(s.reg, &r) || r != s.value) return false; }
    if (!reads_as(P1_INIT_0, P1_INIT_0_SEEN, sizeof P1_INIT_0_SEEN)) return false;
    if (!wr(REG_PAGE, 0)) return false;
  } else if (v == 0xFD) {
    if (!reads_as(PFD_INIT_3, PFD_INIT_3_SEEN, sizeof PFD_INIT_3_SEEN)) return false;
    if (!wr(REG_PAGE, 0)) return false;
  } else if (v != 0) {
    Serial.printf("[amp] the device at 0x%02X is not a TAS2780 (register 0x00 reads 0x%02X)\n", addr, v);
    return false;
  }
  if (!rd(REG_BOOK, &v) || v != 0) return false;             // this driver never leaves book 0 (8.3.2)
  for (const RegSig& s : SIGNATURE_P0) {
    if (!rd(s.reg, &v)) return false;
    if (v != s.value) {
      Serial.printf("[amp] the device at 0x%02X is not a TAS2780 (register 0x%02X reads 0x%02X, a TAS2780 has 0x%02X)\n", addr, s.reg, v, s.value);
      return false;
    }
  }
  return true;
}

static bool config_ok_locked() {
  for (const RegCheck& c : CONFIG_CHECK) {
    uint8_t v = 0;
    if (!rd(c.reg, &v) || (v & c.mask) != (c.value & c.mask)) return false;
  }
  return true;
}

bool config_ok() {
  Lock l;
  return config_ok_locked();
}

bool begin(uint8_t addr) {
  Lock l;
  s_addr = addr;
  if (!write_all(BEFORE_RESET, sizeof BEFORE_RESET / sizeof BEFORE_RESET[0])) return false;
  // Page 0 is selected. Book 0, then the reset (8.9.7: every register back to its reset value) as the last write
  // before the pause: section 11 asks for at least 1 ms after a reset before the next command.
  if (!wr(REG_BOOK, 0x00) || !wr(REG_SW_RESET, 0x01)) return false;
  delay(2);
  if (!write_all(AFTER_RESET, sizeof AFTER_RESET / sizeof AFTER_RESET[0])) return false;
  uint8_t mode = 0;
  return config_ok_locked() && rd(REG_MODE_CTRL, &mode) && mode == MODE_SHUTDOWN;
}

// Every way out of software shutdown goes through here: the set-up must read back first. If it does not, the chip is
// put (back) into software shutdown, where nothing reaches the speaker.
static bool leave_shutdown(uint8_t mode) {
  if (!config_ok_locked()) { wr(REG_MODE_CTRL, MODE_SHUTDOWN); return false; }
  return wr(REG_MODE_CTRL, mode);
}

bool start() {
  Lock l;
  s_muted = true;
  return leave_shutdown(MODE_MUTE);
}

bool set_mute(bool muted) {
  Lock l;
  s_muted = muted;
  return leave_shutdown(muted ? MODE_MUTE : MODE_ACTIVE);
}

bool restore() {
  Lock l;
  bool muted = s_muted;
  if (!begin(s_addr)) return false;
  s_muted = muted;
  return leave_shutdown(muted ? MODE_MUTE : MODE_ACTIVE);
}

bool shutdown() {
  Lock l;
  return wr(REG_MODE_CTRL, MODE_SHUTDOWN);
}

// PVDD_MSB, PVDD_LSB (8.9.81, 8.9.82): a 12-bit conversion, volts = value / 64; 8.4.3 asks for MSB first.
bool read_pvdd(float* volts) {
  Lock l;
  uint8_t msb = 0, lsb = 0;
  if (!rd(REG_PVDD_MSB, &msb) || !rd(REG_PVDD_LSB, &lsb)) return false;
  uint16_t raw = (uint16_t)(msb << 4) | (lsb >> 4);
  *volts = raw / 64.0f;                                      // 0 before the first conversion or without a supply: the caller judges
  return true;
}

// TEMP (8.9.83): degrees Celsius = value - 95.
bool read_temp(float* degC) {
  Lock l;
  uint8_t raw = 0;
  if (!rd(REG_TEMP, &raw) || raw == 0) return false;
  *degC = (float)raw - 95.0f;
  return true;
}

bool read_faults(uint16_t* faults, bool clear) {
  Lock l;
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
  if (clear && f && !wr(REG_INT_CLK_CFG, INT_CLK_CFG_CLEAR)) return false;   // INT_LTCH_CLR, self-clearing (8.9.84)
  return true;
}

// CLK_CFG (8.9.91): what the chip's clock detection found on SBCLK and FSYNC. Reset reads "invalid" in both fields.
bool read_clocks(int* bclkPerFrame, int* rateKHz) {
  Lock l;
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
// 1.5 s of an over-current or over-temperature event; the caller backs off far longer than that between attempts.
bool recover() {
  Lock l;
  if (!wr(REG_MODE_CTRL, MODE_SHUTDOWN) || !wr(REG_INT_CLK_CFG, INT_CLK_CFG_CLEAR)) return false;
  delay(2);
  return leave_shutdown(s_muted ? MODE_MUTE : MODE_ACTIVE);
}

}  // namespace tas2780
#endif
