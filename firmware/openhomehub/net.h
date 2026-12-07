#pragma once
#include <Arduino.h>
// Wi-Fi, the setup hotspot and the settings in NVS (net.cpp).
bool   net_boot_counter_check();          // counts quick power cycles; true at BOOT_COUNT_RESET in a row
void   net_boot_counter_clear_later();    // the count resets once the device has stayed on BOOT_COUNT_WINDOW_MS
void   net_wipe_wifi();
bool   net_has_credentials();
void   net_entropy_on();                  // P4: the RNG's entropy source on (once, for good) before esp_random()
// The setup hotspot "<name>-XXXX" (WPA2), its captive form with a network picker; the saved network is still tried.
void   net_start_portal();
String net_portal_ssid();
String net_portal_password();             // new on every boot, shown on the screen; "" before net_start_portal()
bool   net_connected();
void   net_connect_blocking(uint32_t ms);
void   net_loop();
String net_relay_url();                   // e.g. ws://192.0.2.10:8787/ws
String net_device_token();
String net_tz();                          // the POSIX time zone ("TZ" over USB), else DEFAULT_TZ (config.h)
void   net_serial_command(const String& line);   // USB setup commands, listed in net.cpp
