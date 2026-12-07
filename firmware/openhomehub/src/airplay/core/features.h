// Advertised identity: feature bits (SPEC 1.4), the two DNS-SD TXT records (1.2, 1.3) and the GET /info reply (2.4).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "bplist.h"
#include "../ap_config.h"

namespace ap {

// SPEC 1.4 recommended value: bits 9 11 14 18 19 20 22 30 38 40 41 46 47 48 (FairPlay bit 14, needs /fp-setup).
static const uint64_t kFeaturesFairPlay = 0x0001C340405C4A00ull;
// SPEC 1.5 alternative: bit 51 instead of bit 14 (no /fp-setup). Default for OpenHomeHub (QUESTIONS.md Q1).
static const uint64_t kFeaturesBit51 = 0x0009C340405C0A00ull;

// supportedFormats (SPEC 2.4): ALAC 44.1/16 for realtime; AAC-LC 44.1/48 (when AIRPLAY_AAC) and ALAC 44.1/16, 48/16,
// 48/24 buffered.
static const uint64_t kAudioStreamFormats = 0x40000;
static const uint64_t kBufferStreamFormats = 0x40000 | 0x100000 | 0x200000
#if AIRPLAY_AAC
                                             | 0x400000 | 0x800000
#endif
    ;

struct DeviceInfo {
  std::string name;           // instance name shown to the user
  std::string deviceId;       // "AA:BB:CC:DD:EE:FF"
  std::string model;          // e.g. "OpenHomeHubOrb1,1"
  std::string manufacturer = "OpenHomeHub";
  std::string pi, psi;        // UUIDs, lowercase with dashes
  uint8_t pk[32];             // Ed25519 public key
  uint64_t features = kFeaturesBit51;
  std::string srcvers = "366.0";
  int outputLatencyMicros = 0;
  bool realtime = true;       // advertise the realtime stream format (audioStream)
};

std::string features_txt(uint64_t f);   // "0x<low>,0x<high>"
std::string features_fex(uint64_t f);   // 8 bytes LE, base64, no '=' padding
std::string base64(const uint8_t* d, size_t n, bool pad);
std::string raop_instance_name(const DeviceInfo& d);   // "AABBCCDDEEFF@Name"

typedef std::vector<std::pair<std::string, std::string>> TxtRecord;
TxtRecord airplay_txt(const DeviceInfo& d);
TxtRecord raop_txt(const DeviceInfo& d);
std::vector<uint8_t> txt_rdata(const TxtRecord& t);   // DNS TXT rdata: length byte + "key=value" per entry

// GET /info reply dict. volumeDb: current AirPlay volume; senderAddress "ip:port".
Plist info_plist(const DeviceInfo& d, double volumeDb, const std::string& senderAddress);

// Random UUID v4 string, lowercase, from 16 random bytes.
std::string uuid_from_bytes(const uint8_t b[16]);

}  // namespace ap
