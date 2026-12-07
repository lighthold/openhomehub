// Builds Espressif's ES8311 driver (third_party/espressif/es8311, as published in esp-bsp) with its I2C calls going
// through Wire (codec_i2c_shim.h), and adds the DAC volume in dB.
#include "config.h"
#if AUDIO_ES8311_ES7210
#include <math.h>
#include "codec_i2c_shim.h"
#include "third_party/espressif/es8311/es8311.c"

esp_err_t es8311_dac_gain_db_set(es8311_handle_t dev, float db) {
  long v = 191 + lroundf(db * 2);
  return es8311_write_reg(dev, ES8311_DAC_REG32, (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v));
}
#endif
