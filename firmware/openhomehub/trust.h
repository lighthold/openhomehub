#pragma once
#include <Arduino.h>
// What the device trusts (trust.cpp): the keys that sign its firmware and wake-word models, and the relay it paired
// with. Keys built into the image (baked.h) win; a generic image uses the ones pinned at pairing (pairing.cpp).
const uint8_t* trust_ota_key();           // nullptr: no key yet, every image is refused
// The project's release key (ota_project_pubkey.h), trusted next to trust_ota_key() by a generic image only; nullptr in
// a self-built image or while the project has no key. ota.cpp takes such an image only when it is newer.
const uint8_t* trust_project_key();
const uint8_t* trust_wake_key();          // nullptr: no key yet, every new model is refused
bool trust_paired();                      // the relay's identity key is pinned
// Pairing succeeded: keep the relay's address, the token and both keys (NVS "sphere": relay, token, relayid, otakey).
bool trust_store(const String& relayUrl, const String& token, const uint8_t relayId[32], const uint8_t otaKey[32]);
void trust_forget();                      // back to unpaired: the token, the address and the pinned keys go
// Before a paired device sends its token: the relay at `url` signs a fresh nonce for the address the device dials
// (relay/src/pairing.ts, GET /id). When that address no longer answers as the paired relay, the LAN is searched for it
// (mDNS, its fingerprint) and `url` is changed (and stored) when it is found. true: the relay is the paired one. A
// device that never paired (a token built in) has nothing to check: true.
bool trust_check_relay(String& url);
// Relays announced on the LAN (_openhomehub._tcp), as ws://<address>:<port><path> URLs, at most `max`.
struct RelayFound { String url, pairPath, fp; };
int trust_discover(RelayFound* out, int max, uint32_t timeoutMs);
void trust_serial_command(const String& line);   // PAIR? | PAIR-FORGET
