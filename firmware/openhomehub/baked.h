#pragma once
// What an image is built with, as opposed to what a device learns. A generic image (the installer's, build.sh
// GENERIC=1, or any build without secrets.h) holds nothing of its owner: no relay address, no token, no Home Assistant
// token and no signing keys. Such a device finds the relay on the LAN and pairs with it (pairing.cpp); the relay's
// address, the token, the relay's identity key and the owner's OTA key then live in its NVS (trust.cpp), and the relay
// asks Home Assistant for it (relay/src/homeassistant.ts).
// A self-built image with secrets.h (make_secrets.sh) and ota_pubkey.h (build.sh) works as before: its values are the
// defaults below what NVS holds, and its built-in keys win over pinned ones (trust.cpp).
// secrets.h from build.sh before generic images existed held a placeholder relay (relay.invalid) and token: those
// count as none, so an old checkout builds the generic image too.
#include <string.h>

#if !OPENHOMEHUB_GENERIC && __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef RELAY_URL
#define RELAY_URL ""
#endif
#ifndef DEVICE_TOKEN
#define DEVICE_TOKEN ""
#endif
#ifndef HA_URL
#define HA_URL ""            // secrets.h from before make_secrets.sh knew about Home Assistant
#endif
#ifndef HA_TOKEN
#define HA_TOKEN ""
#endif

#if !OPENHOMEHUB_GENERIC && __has_include("ota_pubkey.h")
#include "ota_pubkey.h"
#define BAKED_KEYS 1
#else
// No built-in keys: the device takes firmware and wake-word models only once it has paired (all zero = none).
static const unsigned char OTA_PUBKEY[32] = {0};
static const unsigned char WAKE_PUBKEY[32] = {0};
#define BAKED_KEYS 0
#endif

static inline const char* baked_relay_url() { return strstr(RELAY_URL, "relay.invalid") ? "" : RELAY_URL; }
static inline const char* baked_device_token() { return strcmp(DEVICE_TOKEN, "placeholder-device-token") ? DEVICE_TOKEN : ""; }
static inline bool baked_key_set(const unsigned char k[32]) {
  for (int i = 0; i < 32; i++) if (k[i]) return true;
  return false;
}
