#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "features.h"
#include "crypto.h"
#include <stdio.h>
#include <ctype.h>

namespace ap {

std::string features_txt(uint64_t f) {
  char b[40];
  snprintf(b, sizeof b, "0x%X,0x%X", (unsigned)(f & 0xFFFFFFFFu), (unsigned)(f >> 32));
  return b;
}

std::string base64(const uint8_t* d, size_t n, bool pad) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string s;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < n ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    s += t[v >> 18 & 63];
    s += t[v >> 12 & 63];
    if (i + 1 < n) s += t[v >> 6 & 63]; else if (pad) s += '=';
    if (i + 2 < n) s += t[v & 63]; else if (pad) s += '=';
  }
  return s;
}

std::string features_fex(uint64_t f) {
  uint8_t b[8];
  for (int i = 0; i < 8; i++) b[i] = (uint8_t)(f >> (8 * i));
  return base64(b, 8, false);
}

std::string raop_instance_name(const DeviceInfo& d) {
  std::string id;
  for (char c : d.deviceId) if (c != ':') id += (char)toupper((unsigned char)c);
  return id + "@" + d.name;
}

TxtRecord airplay_txt(const DeviceInfo& d) {
  return {
      {"acl", "0"},
      {"deviceid", d.deviceId},
      {"features", features_txt(d.features)},
      {"fex", features_fex(d.features)},
      {"flags", "0x4"},
      {"gid", d.pi},
      {"igl", "0"},
      {"gcgl", "0"},
      {"pgid", d.pi},
      {"pgcgl", "0"},
      {"model", d.model},
      {"manufacturer", d.manufacturer},
      {"protovers", "1.1"},
      {"pi", d.pi},
      {"psi", d.psi},
      {"pk", to_hex(d.pk, 32)},
      {"srcvers", d.srcvers},
      {"vv", "2"},
  };
}

TxtRecord raop_txt(const DeviceInfo& d) {
  return {
      {"cn", AIRPLAY_AAC ? "0,1,2" : "0,1"},   // QUESTIONS.md Q17: listing 2 (AAC) is unverified; 0,1 also works per SPEC 1.3
      {"da", "true"},
      {"et", "0,1"},
      {"ft", features_txt(d.features)},
      {"sf", "0x4"},
      {"md", "0,1,2"},
      {"am", d.model},
      {"pk", to_hex(d.pk, 32)},
      {"tp", "UDP"},
      {"vn", "65537"},
      {"vs", d.srcvers},
      {"vv", "2"},
      {"sr", "44100"},
      {"ss", "16"},
      {"ch", "2"},
  };
}

std::vector<uint8_t> txt_rdata(const TxtRecord& t) {
  std::vector<uint8_t> out;
  for (auto& kv : t) {
    std::string e = kv.first + "=" + kv.second;
    if (e.size() > 255) e.resize(255);
    out.push_back((uint8_t)e.size());
    out.insert(out.end(), e.begin(), e.end());
  }
  return out;
}

Plist info_plist(const DeviceInfo& d, double volumeDb, const std::string& senderAddress) {
  Plist p = Plist::dict();
  p.set("deviceID", Plist::string(d.deviceId));
  p.set("features", Plist::uinteger(d.features));
  p.set("featuresEx", Plist::string(features_fex(d.features)));
  p.set("statusFlags", Plist::integer(4));
  p.set("name", Plist::string(d.name));
  p.set("model", Plist::string(d.model));
  p.set("manufacturer", Plist::string(d.manufacturer));
  p.set("pi", Plist::string(d.pi));
  p.set("psi", Plist::string(d.psi));
  p.set("pk", Plist::data(d.pk, 32));
  p.set("protocolVersion", Plist::string("1.1"));
  p.set("sourceVersion", Plist::string(d.srcvers));
  p.set("vv", Plist::integer(2));
  p.set("initialVolume", Plist::real(volumeDb));
  p.set("volumeControlType", Plist::integer(3));   // QUESTIONS.md Q12 (value from SPEC 2.4, meaning unverified)
  p.set("senderAddress", Plist::string(senderAddress));
  p.set("keepAliveLowPower", Plist::boolean(true));
  p.set("keepAliveSendStatsAsBody", Plist::boolean(false));
  p.set("canRecordScreenStream", Plist::boolean(false));
  p.set("screenDemoMode", Plist::boolean(false));
  Plist caps = Plist::dict();
  caps.set("supportsInterstitials", Plist::boolean(false));
  caps.set("supportsFPSSecureStop", Plist::boolean(false));
  caps.set("supportsUIForAudioOnlyContent", Plist::boolean(false));
  p.set("playbackCapabilities", caps);
  Plist fmts = Plist::dict();
  fmts.set("audioStream", Plist::uinteger(d.realtime ? kAudioStreamFormats : 0));
  fmts.set("bufferStream", Plist::uinteger(kBufferStreamFormats));
  p.set("supportedFormats", fmts);
  Plist lat = Plist::array();
  for (int type : {100, 102}) {   // the two entries of the SPEC 2.4 example
    Plist e = Plist::dict();
    e.set("type", Plist::integer(type));
    e.set("audioType", Plist::string("default"));
    e.set("inputLatencyMicros", Plist::integer(0));
    e.set("outputLatencyMicros", Plist::integer(d.outputLatencyMicros));
    lat.push(e);
  }
  p.set("audioLatencies", lat);
  p.set("txtAirPlay", Plist::data(txt_rdata(airplay_txt(d))));
  return p;
}

std::string uuid_from_bytes(const uint8_t in[16]) {
  uint8_t b[16];
  for (int i = 0; i < 16; i++) b[i] = in[i];
  b[6] = (b[6] & 0x0F) | 0x40;
  b[8] = (b[8] & 0x3F) | 0x80;
  std::string h = to_hex(b, 16);
  return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20);
}

}  // namespace ap
#endif
