// Builds Espressif's ES7210 driver (third_party/espressif/es7210, as published in esp-bsp) with its I2C calls going
// through Wire (codec_i2c_shim.h).
#include "config.h"
#if AUDIO_ES8311_ES7210
#include "codec_i2c_shim.h"
#include "third_party/espressif/es7210/es7210.c"
#endif
