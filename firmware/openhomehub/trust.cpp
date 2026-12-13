// What the device trusts: the keys that sign its firmware and wake-word models, and the relay it paired with (trust.h).
//
// A generic image (baked.h) has no keys of its own. Pairing (pairing.cpp) pins two: the relay's identity key, which is
// also the key its wake-word models are signed with (relay/src/pairing.ts), and the owner's OTA key. Both sit in NVS
// next to the relay's address and the token, in the namespace net.cpp has always used ("sphere"). Keys built into a
// self-built image win, so such a device behaves exactly as before. A generic image also trusts the project's release
// key for firmware (trust_project_key), so the installer's devices can take the project's releases once their owner
// agreed on the relay (relay/src/updates.ts); a self-built image never does.
//
// Before a paired device sends its token (relay_client.cpp asks before every connection), the relay must sign a fresh
// nonce together with the address the device dials (GET /id). The relay signs only for the address the request came in
// on, so a host that took over the relay's IP address, or one that forwards to the relay, gets no signature the device
// accepts. When the stored address does not answer as the paired relay (the Mac got a new address from DHCP), the LAN
// is searched for relays (mDNS, _openhomehub._tcp), and the one whose advert carries the pinned key's fingerprint is
// asked the same way; its address is then stored. What this cannot stop (no TLS): someone who sits between device and
// relay and passes the traffic through unchanged sees the token; SECURITY.md says so.
//
// mDNS: Matter and AirPlay share one mDNS instance (docs/matter.md). mdns_init() returning ESP_ERR_INVALID_STATE means
// one of them runs it, and it is used as it is; when this file started it (pairing mode, or a build without either),
// it is freed after the query, so Matter still finds it unstarted.
#include "trust.h"
#include "hub.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <mdns.h>
#include "baked.h"
#include "config.h"
#include "net.h"
#include "pair_proto.h"
#if OPENHOMEHUB_GENERIC
#include "ota_project_pubkey.h"
#endif

namespace {

constexpr const char* kNvs = "sphere";     // net.cpp: the network, the relay's address and the token live here too
constexpr uint32_t kIdTimeoutMs = 2500;

uint8_t relayId[32], otaKey[32];
bool loaded = false, haveId = false, haveOta = false;

void load() {
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin(kNvs, true)) return;
  haveId = p.getBytesLength("relayid") == 32 && p.getBytes("relayid", relayId, 32) == 32;
  haveOta = p.getBytesLength("otakey") == 32 && p.getBytes("otakey", otaKey, 32) == 32;
  p.end();
}

// GET http://<ip>:<port>/id?n=<nonce>&at=<ip>:<port>, and the relay's signature checked with the pinned key.
bool answers_as_paired(const IPAddress& ip, uint16_t port) {
  char nonce[33], at[40];
  uint8_t n[16];
  net_entropy_on();
  for (int i = 0; i < 16; i += 4) {
    uint32_t r = esp_random();
    memcpy(n + i, &r, 4);
  }
  pair_hex(n, 16, nonce);
  snprintf(at, sizeof at, "%s:%u", ip.toString().c_str(), (unsigned)port);
  WiFiClient tcp;
  HTTPClient http;
  http.setConnectTimeout(kIdTimeoutMs);
  http.setTimeout(kIdTimeoutMs);
  if (!http.begin(tcp, String("http://") + at + "/id?n=" + nonce + "&at=" + at)) return false;
  int status = http.GET();
  String body = status == 200 ? http.getString() : String();
  http.end();
  JsonDocument d;
  bool ok = status == 200 && !deserializeJson(d, body) && d["sig"].is<const char*>() &&
            pair_id_ok(relayId, nonce, at, d["sig"].as<const char*>());
  Serial.printf("[trust] relay at %s: %s\n", at, ok ? "the paired one" : status == 200 ? "WRONG signature" : "no answer");
  return ok;
}

// ws://host:port/path with the host resolved to IPv4: the address the identity check and the socket both use.
bool resolve(const String& url, IPAddress& ip, uint16_t& port, String& path) {
  char host[96], p[48];
  if (!pair_split_url(url.c_str(), host, sizeof host, &port, p, sizeof p)) return false;
  path = p;
  return ip.fromString(host) || WiFi.hostByName(host, ip) == 1;
}

String ws_url(const IPAddress& ip, uint16_t port, const String& path) {
  return "ws://" + ip.toString() + ":" + String(port) + path;
}

}  // namespace

const uint8_t* trust_ota_key() {
  if (BAKED_KEYS && baked_key_set(OTA_PUBKEY)) return OTA_PUBKEY;
  load();
  return haveOta ? otaKey : nullptr;
}

const uint8_t* trust_project_key() {
#if OPENHOMEHUB_GENERIC
  return baked_key_set(OTA_PROJECT_PUBKEY) ? OTA_PROJECT_PUBKEY : nullptr;
#else
  return nullptr;
#endif
}

const uint8_t* trust_wake_key() {
  if (BAKED_KEYS && baked_key_set(WAKE_PUBKEY)) return WAKE_PUBKEY;
  load();
  return haveId ? relayId : nullptr;      // the relay signs its models with its identity key
}

bool trust_paired() {
  load();
  return haveId;
}

bool trust_store(const String& relayUrl, const String& token, const uint8_t id[32], const uint8_t ota[32]) {
#if HUB_ENABLED
  // A new pairing must never inherit the previous relay's permissions.
  if (!hub_revoke()) return false;
#endif
  Preferences p;
  if (!p.begin(kNvs, false)) return false;
  bool ok = p.putString("relay", relayUrl) && p.putString("token", token) && p.putBytes("relayid", id, 32) == 32 &&
            p.putBytes("otakey", ota, 32) == 32;
  p.end();
  loaded = false;
  return ok;
}

void trust_forget() {
#if HUB_ENABLED
  if (!hub_revoke()) Serial.println("[hub] could not remove targets");
#endif
  Preferences p;
  if (p.begin(kNvs, false)) {
    for (const char* key : {"relay", "token", "relayid", "otakey"}) p.remove(key);
    p.end();
  }
  loaded = false;
  Serial.println("[trust] pairing forgotten");
}

bool trust_check_relay(String& url) {
  if (!trust_paired()) return true;       // a token built in or typed in: nothing pinned to check against
  IPAddress ip;
  uint16_t port;
  String path;
  if (resolve(url, ip, port, path) && answers_as_paired(ip, port)) {
    url = ws_url(ip, port, path);
    return true;
  }
  char fp[17];
  pair_fingerprint(relayId, fp);
  RelayFound found[4];
  int n = trust_discover(found, 4, 3000);
  for (int i = 0; i < n; i++) {
    if (found[i].fp != fp || !resolve(found[i].url, ip, port, path) || !answers_as_paired(ip, port)) continue;
    url = ws_url(ip, port, path);
    Preferences p;
    if (p.begin(kNvs, false)) {
      p.putString("relay", url);
      p.end();
    }
    Serial.printf("[trust] the paired relay moved to %s\n", url.c_str());
    return true;
  }
  return false;
}

int trust_discover(RelayFound* out, int max, uint32_t timeoutMs) {
  esp_err_t e = mdns_init();
  bool ours = e == ESP_OK;
  if (!ours && e != ESP_ERR_INVALID_STATE) {
    Serial.printf("[trust] mDNS unavailable (%d)\n", (int)e);
    return 0;
  }
  mdns_result_t* results = nullptr;
  int n = 0;
  if (mdns_query_ptr("_openhomehub", "_tcp", timeoutMs, 8, &results) == ESP_OK) {
    for (mdns_result_t* r = results; r && n < max; r = r->next) {
      if (!r->port) continue;
      IPAddress ip;
      for (mdns_ip_addr_t* a = r->addr; a; a = a->next)
        if (a->addr.type == ESP_IPADDR_TYPE_V4) { ip = IPAddress(a->addr.u_addr.ip4.addr); break; }
      if (ip == IPAddress() && r->hostname) {
        esp_ip4_addr_t v4 = {};
        if (mdns_query_a(r->hostname, 1000, &v4) == ESP_OK) ip = IPAddress(v4.addr);
      }
      if (ip == IPAddress()) continue;
      String path = "/ws", pairPath = "/pair", fp;
      for (size_t t = 0; t < r->txt_count; t++) {
        const char* k = r->txt[t].key;
        String v = r->txt[t].value ? String(r->txt[t].value).substring(0, 40) : String();
        if (!strcmp(k, "path") && v.startsWith("/")) path = v;
        else if (!strcmp(k, "pair") && v.startsWith("/")) pairPath = v;
        else if (!strcmp(k, "id")) fp = v;
      }
      out[n++] = {ws_url(ip, r->port, path), pairPath, fp};
    }
    mdns_query_results_free(results);
  }
  if (ours) mdns_free();
  Serial.printf("[trust] mDNS: %d relay(s) on the LAN\n", n);
  return n;
}

// USB: PAIR? (paired or not, the relay's address and the pinned key's fingerprint; never the token) | PAIR-FORGET
void trust_serial_command(const String& line) {
  if (line == "PAIR?") {
    char fp[17] = "-";
    if (trust_paired()) pair_fingerprint(relayId, fp);
    Serial.printf("[trust] paired=%d relay=%s id=%s ota_key=%s token=%s\n", (int)trust_paired(), net_relay_url().c_str(), fp,
                  trust_ota_key() ? (BAKED_KEYS && baked_key_set(OTA_PUBKEY) ? "built in" : "pinned") : "none",
                  net_device_token().isEmpty() ? "none" : "set");
  } else if (line == "PAIR-FORGET") {
    trust_forget();
    Serial.println("[trust] OK restarting");
    delay(300);
    ESP.restart();
  }
}
