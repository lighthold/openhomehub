// Pairing mode: how a device without a token (the installer's generic image, or one whose pairing was forgotten) gets
// one. The protocol and its reasons are in relay/src/pairing.ts; pair_proto.h has the device's arithmetic.
//
// 1. Find the relay: the address typed into the setup page if there is one, else the relays the LAN announces over
//    mDNS (trust_discover). With several, each round tries the next.
// 2. Open ws://<ip>:<port>/pair (no token) and say pair_hello with a fresh nonce. "at" is <ip>:<port> as dialled.
// 3. The relay answers with its nonce and identity key: the six-digit code goes on the screen. It stays the same
//    across reconnects until it is PAIR_CODE_TTL_MS old, so the owner can type it while the device retries.
// 4. The owner types it on the Mac (`npm run pair -- <code> ...`); the relay sends its CPace share. The device answers
//    with its own share and a tag (pair_answer). The share it got is one guess at the code for whoever made it, so a
//    run that does not end in keys with a matching tag (the relay says the code was wrong, sends another share, sends
//    keys that do not match, or goes away) counts in pair_guard: after PAIR_MAX_FAILS the device waits and makes a
//    new code.
// 5. The relay sends the token and the owner's OTA key with a tag made with the run's key (pair_keys_ok). They are
//    stored (trust_store) with the relay's identity key and address, and the device restarts into normal use.
// Nothing of this is logged beyond the steps: never the code, a share, a tag or the token.
#include "pairing.h"
#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <esp_random.h>
#include "config.h"
#include "i18n.h"
#include "net.h"
#include "pair_proto.h"
#include "trust.h"
#include "ui.h"

namespace {

enum class Step { SEARCH, CONNECTING, WAIT_NONCE, WAIT_SHARE, WAIT_KEYS, DONE };
Step step = Step::SEARCH;
WebSocketsClient sock;
bool begun = false;
uint32_t stepAt = 0, nextSearch = 0, codeAt = 0, searchRound = 0;
uint32_t retryMs = 3000;                   // after a lost connection; doubles up to a minute until a relay answers
String wsUrl;                              // ws://<ip>:<port><path>: stored once paired
char at[40], dn[33], code[7] = "", hw[13];
uint8_t relayId[32];                       // the identity key the relay sent with its nonce; bound into the run
pair_run run;
pair_guard guard = {0, 0, 0};
bool wrongBefore = false;
bool answered = false;                     // this run's share was answered and no matching keys came yet

uint32_t rnd() { return esp_random(); }

void nonce(char out[33]) {
  uint8_t b[16];
  for (int i = 0; i < 16; i += 4) {
    uint32_t r = esp_random();
    memcpy(b + i, &r, 4);
  }
  pair_hex(b, 16, out);
}

void show_code() {
  // "123 456" reads easier off a round screen. The device's own address goes under it: `npm run pair` prints the
  // address the paired device connected from, and a different one means another device took the code (SECURITY.md).
  char shown[8], text[128];
  snprintf(shown, sizeof shown, "%.3s %.3s", code, code + 3);
  snprintf(text, sizeof text, wrongBefore ? TXT_PAIR_WRONG_FMT : TXT_PAIR_CODE_FMT, shown, WiFi.localIP().toString().c_str());
  ui_pair_text(text);
}

void to(Step s) {
  step = s;
  stepAt = millis();
}

bool run_failed();

// State first: sock.disconnect() reports WStype_DISCONNECTED from inside, and on_event() ignores it in SEARCH.
void close_and_search(uint32_t afterMs) {
  if (answered && run_failed()) return;    // it closed and set the wait itself
  bool open = begun;
  begun = false;
  nextSearch = millis() + afterMs;
  to(Step::SEARCH);
  pair_run_clear(&run);
  if (open) sock.disconnect();
  if (!pair_guard_waiting(&guard, millis())) ui_pair_text(TXT_PAIR_SEARCH);
}

// A run the device answered that did not end in matching keys: one guess at the code spent. true when the guard now
// makes the device wait (the connection is closed then, and the next code will be a new one).
bool run_failed() {
  answered = false;
  wrongBefore = true;
  Serial.println("[pair] that run did not pair");
  uint32_t wait = pair_guard_failed(&guard, millis());
  if (!wait) return false;
  Serial.printf("[pair] too many failed runs: waiting %lu s, then a new code\n", (unsigned long)(wait / 1000));
  code[0] = 0;
  wrongBefore = false;
  ui_pair_text(TXT_PAIR_WAIT);
  close_and_search(wait);
  return true;
}

void send(JsonDocument& d) {
  String text;
  serializeJson(d, text);
  sock.sendTXT(text);
}

void on_share(const char* Y) {
  if (answered && run_failed()) return;    // a second share without keys in between: the first run failed
  uint8_t y[32];
  esp_fill_random(y, sizeof y);
  char Yb[65], tag[129];
  if (!pair_answer(&run, code, Y, y, Yb, tag)) {   // not a valid share: counts like a wrong code
    answered = true;
    if (!run_failed()) close_and_search(3000);
    return;
  }
  JsonDocument d;
  d["t"] = "pair_proof";
  d["Y"] = Yb;
  d["mac"] = tag;
  send(d);
  answered = true;
  Serial.println("[pair] answered the relay's share");
  to(Step::WAIT_KEYS);
}

void on_keys(JsonObjectConst k) {
  const char *token = k["token"] | "", *ota = k["ota"] | "", *tag = k["mac"] | "";
  uint8_t otaKey[32];
  size_t tl = strlen(token);
  if (tl < 16 || tl > 200 || !pair_unhex(ota, otaKey, 32) || !pair_keys_ok(&run, token, ota, tag)) {
    Serial.println("[pair] keys refused (tag or format)");
    close_and_search(3000);                // counts the run as failed
    return;
  }
  answered = false;
  if (!trust_store(wsUrl, token, relayId, otaKey)) {
    Serial.println("[pair] could not store the pairing");
    close_and_search(3000);
    return;
  }
  to(Step::DONE);
  pair_run_clear(&run);
  sock.disconnect();
  begun = false;
  ui_pair_text(TXT_PAIR_DONE);
  Serial.println("[pair] paired, restarting");
}

void on_text(const uint8_t* payload, size_t len) {
  JsonDocument d;
  if (deserializeJson(d, payload, len) || !d.is<JsonObjectConst>()) return;
  JsonObjectConst m = d.as<JsonObjectConst>();
  if (m["pair_error"].is<const char*>()) {
    Serial.printf("[pair] relay says %s\n", m["pair_error"].as<const char*>());
    close_and_search(10000);
  } else if (step == Step::WAIT_NONCE && m["pair"]["rn"].is<const char*>()) {
    const char* rn = m["pair"]["rn"];
    if (!pair_unhex(m["pair"]["id"] | "", relayId, 32) || !pair_context(&run, dn, rn, hw, at, relayId)) return close_and_search(3000);
    retryMs = 3000;
    if (!code[0] || millis() - codeAt > PAIR_CODE_TTL_MS) {
      pair_code(code, rnd);
      codeAt = millis();
      wrongBefore = false;
    }
    show_code();
    Serial.println("[pair] code on the screen, waiting for the owner");
    to(Step::WAIT_SHARE);
  } else if ((step == Step::WAIT_SHARE || step == Step::WAIT_KEYS) && m["pair"]["Y"].is<const char*>()) {
    on_share(m["pair"]["Y"]);
  } else if (step == Step::WAIT_KEYS && m["pair"]["fail"].is<const char*>()) {
    Serial.println("[pair] the relay says the code was another one");
    if (run_failed()) return;
    show_code();                           // the same code: the owner may have mistyped it
    to(Step::WAIT_SHARE);
  } else if (step == Step::WAIT_KEYS && m["paired"].is<JsonObjectConst>()) {
    on_keys(m["paired"]);
  }
}

void on_event(WStype_t type, uint8_t* payload, size_t len) {
  if (type == WStype_CONNECTED && step == Step::CONNECTING) {
    nonce(dn);
    JsonDocument d;
    d["t"] = "pair_hello";
    d["v"] = 2;
    d["board"] = BOARD_NAME;
    d["fw"] = FW_VERSION;
    d["hw"] = hw;
    d["dn"] = dn;
    send(d);
    to(Step::WAIT_NONCE);
  } else if (type == WStype_TEXT) {
    on_text(payload, len);
  } else if (type == WStype_DISCONNECTED && step != Step::DONE && step != Step::SEARCH) {
    Serial.println("[pair] connection closed");
    close_and_search(retryMs);
    retryMs = min<uint32_t>(retryMs * 2, 60000);
  }
}

// Where to pair: the setup page's address, else a relay announced on the LAN. false: none yet.
bool find_relay(IPAddress& ip, uint16_t& port, String& pairPath, String& wsPath) {
  String url = net_relay_url();
  RelayFound found[4];
  if (url.isEmpty()) {
    int n = trust_discover(found, 4, 3000);
    if (!n) return false;
    url = found[searchRound++ % n].url;
    pairPath = found[(searchRound - 1) % n].pairPath;
  } else pairPath = "/pair";
  char host[96], path[48];
  if (!pair_split_url(url.c_str(), host, sizeof host, &port, path, sizeof path)) return false;
  wsPath = path;
  return ip.fromString(host) || WiFi.hostByName(host, ip) == 1;
}

}  // namespace

void pairing_begin() {
  uint64_t mac = ESP.getEfuseMac();
  uint8_t raw[8], sum[32];
  memcpy(raw, &mac, 8);
  crypto_hash_sha256(sum, raw, 6);         // the relay sees a stable id for this board, not its MAC address
  for (int i = 0; i < 6; i++) snprintf(hw + 2 * i, 3, "%02X", sum[i]);
  ui_set_state(UI_PORTAL);
  ui_pair_text(TXT_PAIR_SEARCH);
  Serial.printf("[pair] not paired: looking for the relay (device %s)\n", hw);
  close_and_search(0);
}

void pairing_loop() {
  if (begun) sock.loop();
  uint32_t now = millis();
  if (step == Step::DONE) {
    if (now - stepAt > 1500) ESP.restart();
    return;
  }
  if (step == Step::SEARCH) {
    if ((int32_t)(now - nextSearch) < 0 || pair_guard_waiting(&guard, now) || !net_connected()) return;
    IPAddress ip;
    uint16_t port;
    String pairPath, wsPath;
    if (!find_relay(ip, port, pairPath, wsPath)) {
      ui_pair_text(TXT_PAIR_SEARCH);
      nextSearch = millis() + 5000;
      return;
    }
    snprintf(at, sizeof at, "%s:%u", ip.toString().c_str(), (unsigned)port);
    wsUrl = "ws://" + String(at) + wsPath;
    Serial.printf("[pair] asking the relay at %s\n", at);
    if (!code[0]) ui_pair_text(TXT_PAIR_SEARCH);
    to(Step::CONNECTING);
    begun = true;
    sock.begin(ip.toString().c_str(), port, pairPath.c_str());
    sock.onEvent(on_event);
    // One connection attempt per round, made here; the library never retries by itself (close_and_search() starts
    // the next round, and a step that hangs times out below).
    sock.setReconnectInterval(0);
    sock.loop();
    sock.setReconnectInterval(0xFFFFFFFFUL);
    return;
  }
  // A step that hangs (no answer, a relay that went away without closing): start over. WAIT_SHARE is the owner
  // typing; the relay closes it after PAIR_TTL_MS itself.
  uint32_t limit = step == Step::WAIT_SHARE ? PAIR_CODE_TTL_MS + 10000 : 15000;
  if (now - stepAt > limit) {
    Serial.println("[pair] no answer, starting over");
    close_and_search(1000);
  }
}
