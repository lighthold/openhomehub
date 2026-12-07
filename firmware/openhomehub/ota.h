#pragma once
#include <Arduino.h>
// Firmware updates from the relay. When the relay holds a signed image for this board (BOARD_NAME) that is newer than
// FW_VERSION it offers it in hello: {"ota":{"version","size","md5","board"}}. While the device is idle it downloads
// https://<relay>/fw/bin?board=<BOARD_NAME> with the device token in the Authorization header, checks the image's MD5
// and the owner's ed25519 signature over all of it (ota_sig.h; the relay passes it on as x-fw-sig), and restarts into
// it. An image without a valid signature is refused. Images carry "OPENHOMEHUB-BOARD:<board>;" (ota.cpp), which the
// relay and ota_push.sh check, so an image is never stored or offered for the wrong board. A new image has to prove
// itself (the relay connects, or 2 minutes pass without a crash), otherwise the bootloader returns to the old one.
// `board` is the offer's board ("" from an older relay); an offer naming another board is ignored.
void ota_offer(const char* version, uint32_t size, const char* md5, const char* board);   // relay_client.cpp
bool ota_pending();
void ota_run(const String& relayWsUrl, const String& token);   // blocks; restarts when the update is written
void ota_mark_good_if_due(bool relayConnected);                // from loop()
