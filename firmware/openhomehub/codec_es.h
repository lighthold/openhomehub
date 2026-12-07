// The P4 boards' audio codecs: Espressif's ES8311 (speaker DAC) and ES7210 (microphone ADC) drivers from esp-bsp
// (third_party/espressif, unchanged), built by codec_es8311.c and codec_es7210.c on the I2C bus that Wire already runs.
#pragma once
#include "third_party/espressif/es8311/es8311.h"
#include "third_party/espressif/es7210/es7210.h"

#ifdef __cplusplus
extern "C" {
#endif
// The DAC's digital volume in dB: register 0x32 counts 0.5 dB steps from 0x00 (-95.5 dB) through 0xBF (0 dB) to 0xFF
// (+32 dB), as the ES8311 user guide describes it. The speaker chain (speaker_dsp.cpp) keeps it fixed.
esp_err_t es8311_dac_gain_db_set(es8311_handle_t dev, float db);
#ifdef __cplusplus
}
#endif
