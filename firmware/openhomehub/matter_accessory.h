#pragma once
// Matter accessory (docs/matter.md): the device joins Apple Home, Google Home, Alexa and Home Assistant as
//   endpoint 1  Speaker (0x0022): On/Off = sound on (off = muted), Level Control = the 10 volume levels
//   endpoint 2  On/Off Plug-in Unit (0x010A) "Sound": the same mute, for Apple Home and Alexa (no Speaker type there)
//   endpoint 3  Generic Switch (0x000F), momentary: a press on the screen (hold 1 s, let go before 5 s) for automations
// Built on the Arduino Matter library (esp-matter / connectedhomeip). It only exists where the core's precompiled
// libraries include esp-matter: the ESP32-S3 minis always, the P4 boards only with the libraries that
// firmware/build_p4_matter_libs.sh makes. Elsewhere every function here is a stub and matter_available() is false.
#include <Arduino.h>

bool matter_available();          // compiled in and not switched off (serial MATTER-OFF, NVS)
void matter_begin();              // after Wi-Fi is up, before anything else calls mdns_init() (AirPlay starts after it)
void matter_loop();               // loop task: applies controller writes (volume, mute) and screen requests
bool matter_commissioned();       // at least one fabric (ecosystem) has added the device
bool matter_window_open();        // the commissioning window is open: the QR code works right now
bool matter_codes(String& qr, String& manual);   // "MT:..." payload and the 11-digit manual pairing code
void matter_open_window();        // open the commissioning window (15 min) so another ecosystem can add the device
void matter_dnssd_refresh();   // re-advertise Matter's DNS-SD services, e.g. after another mdns user removed them
                               // (AirPlay removes only its own services and needs no refresh; docs/matter.md)
void matter_request_card();   // voice tool show_matter_code (relay_client.cpp): the card once the session is idle
void matter_factory_reset();      // forget every fabric (restarts); Wi-Fi, volume, alarms stay
void matter_button_press();       // Generic Switch: one short press (InitialPress + ShortRelease)
void matter_hold(int uiHoldEvent);   // a screen hold (ui_hold_event(): HOLD_PRESS / HOLD_LONG / HOLD_RESET)
void matter_serial_command(const String& line);   // MATTER? | MATTER-PAIR | MATTER-RESET | MATTER-ON | MATTER-OFF
