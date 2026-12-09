#pragma once
#include <Arduino.h>
// Pairing mode (pairing.cpp): a device without a token finds the relay, shows a code, and once the owner has confirmed
// it on the Mac stores what the relay sent (trust.h) and restarts into normal use.
void pairing_begin();                     // after Wi-Fi is up, instead of relay_init()
void pairing_loop();
