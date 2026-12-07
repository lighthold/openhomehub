// The I2C calls of Espressif's codec drivers (codec_i2c_shim.h renames them to these), carried out with Wire, which owns the
// bus. A legacy "command link" is collected into a small buffer and sent as one transaction when it runs.
#include "config.h"
#if AUDIO_ES8311_ES7210
#include <Arduino.h>
#include <Wire.h>
#include "driver/i2c.h"

extern "C" {

esp_err_t codec_i2c_write(i2c_port_t, uint8_t addr, const uint8_t* data, size_t len, TickType_t) {
  Wire.beginTransmission(addr);
  Wire.write(data, len);
  return Wire.endTransmission() == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t codec_i2c_write_read(i2c_port_t, uint8_t addr, const uint8_t* out, size_t outLen, uint8_t* in, size_t inLen,
                               TickType_t) {
  Wire.beginTransmission(addr);
  Wire.write(out, outLen);
  if (Wire.endTransmission(false) != 0) return ESP_FAIL;      // repeated start before the read
  if (Wire.requestFrom(addr, (uint8_t)inLen) != inLen) return ESP_FAIL;
  for (size_t i = 0; i < inLen; i++) in[i] = (uint8_t)Wire.read();
  return ESP_OK;
}

// A command link as the ES7210 driver builds it: start, the address byte with the write bit, register, value, stop.
struct CodecCmd { uint8_t bytes[8]; uint8_t n; };

i2c_cmd_handle_t codec_i2c_cmd_new(void) { return (i2c_cmd_handle_t)calloc(1, sizeof(CodecCmd)); }
esp_err_t codec_i2c_cmd_start(i2c_cmd_handle_t) { return ESP_OK; }
esp_err_t codec_i2c_cmd_byte(i2c_cmd_handle_t h, uint8_t byte, bool) {
  CodecCmd* c = (CodecCmd*)h;
  if (c->n >= sizeof c->bytes) return ESP_ERR_NO_MEM;
  c->bytes[c->n++] = byte;
  return ESP_OK;
}
esp_err_t codec_i2c_cmd_stop(i2c_cmd_handle_t) { return ESP_OK; }
esp_err_t codec_i2c_cmd_run(i2c_port_t port, i2c_cmd_handle_t h, TickType_t wait) {
  CodecCmd* c = (CodecCmd*)h;
  if (c->n < 1 || (c->bytes[0] & 1)) return ESP_ERR_NOT_SUPPORTED;   // writes only: the drivers never read this way
  return codec_i2c_write(port, c->bytes[0] >> 1, c->bytes + 1, c->n - 1, wait);
}
void codec_i2c_cmd_free(i2c_cmd_handle_t h) { free(h); }

}
#endif
