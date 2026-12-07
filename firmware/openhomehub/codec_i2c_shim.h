// Included by codec_es8311.c and codec_es7210.c before Espressif's driver sources: the legacy I2C calls those drivers
// make are renamed to codec_i2c_* (codec_i2c.cpp), which send the same bytes through Wire. Arduino's Wire runs the bus
// with ESP-IDF's new i2c_master driver, and IDF refuses the legacy driver on the same bus, so the drivers' calls must
// not reach it. The drivers' code itself is not changed.
#pragma once
#include "codec_es.h"

esp_err_t codec_i2c_write(i2c_port_t port, uint8_t addr, const uint8_t* data, size_t len, TickType_t wait);
esp_err_t codec_i2c_write_read(i2c_port_t port, uint8_t addr, const uint8_t* out, size_t outLen, uint8_t* in, size_t inLen,
                               TickType_t wait);
i2c_cmd_handle_t codec_i2c_cmd_new(void);
esp_err_t codec_i2c_cmd_start(i2c_cmd_handle_t cmd);
esp_err_t codec_i2c_cmd_byte(i2c_cmd_handle_t cmd, uint8_t byte, bool ackCheck);
esp_err_t codec_i2c_cmd_stop(i2c_cmd_handle_t cmd);
esp_err_t codec_i2c_cmd_run(i2c_port_t port, i2c_cmd_handle_t cmd, TickType_t wait);
void codec_i2c_cmd_free(i2c_cmd_handle_t cmd);

#define i2c_master_write_to_device codec_i2c_write
#define i2c_master_write_read_device codec_i2c_write_read
#define i2c_cmd_link_create codec_i2c_cmd_new
#define i2c_master_start codec_i2c_cmd_start
#define i2c_master_write_byte codec_i2c_cmd_byte
#define i2c_master_stop codec_i2c_cmd_stop
#define i2c_master_cmd_begin codec_i2c_cmd_run
#define i2c_cmd_link_delete codec_i2c_cmd_free
