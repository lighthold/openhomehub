#pragma once
// The device's half of pairing and of the relay identity check (relay/src/pairing.ts has the protocol and the
// reasons), as plain functions over C strings so the host test (pair_host/build.sh) runs this same header against
// shares, tags and signatures made by the relay's code.
//   pairing  = CPace (cpace.h) with the six-digit code as password, sid = dn || rn and
//              CI = lv_cat(PAIR_PROTOCOL, the relay's identity key, the device's hw id, at)
//   identity = ed25519 signature over "openhomehub-relay-id-v1\nn=<nonce>\nat=<host:port>\n"
// "at" is the relay's address as the device dialled it, "192.0.2.10:8787": a host that forwards the connection to the
// relay has another one, so its keys and signatures do not match.
// libsodium (in every image, like ota_sig.h): ristretto255, SHA-2, HMAC and ed25519 verification need no
// sodium_init(); the random scalar comes from the caller.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sodium.h>
#include "cpace.h"

#define PAIR_PROTOCOL "openhomehub-pair-v2"
#define PAIR_AD_RELAY "relay"        // the CPace associated data of each role (relay/src/pairing.ts AD_RELAY, AD_DEVICE)
#define PAIR_AD_DEVICE "device"
#define PAIR_ID_PROTOCOL "openhomehub-relay-id-v1"
#define PAIR_DEFAULT_PORT 8787
#define PAIR_MAX_FAILS 3             // failed runs before the device waits (pair_guard) and makes a new code
#define PAIR_FAIL_WAIT_MS 60000
#define PAIR_CODE_TTL_MS 300000      // relay/src/pairing.ts PAIR_TTL_MS: a code lives five minutes

static inline int pair_hexval(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
static inline void pair_hex(const uint8_t* in, size_t n, char* out) {     // out: 2n + 1 bytes, lower case
  static const char d[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[2 * i] = d[in[i] >> 4]; out[2 * i + 1] = d[in[i] & 15]; }
  out[2 * n] = 0;
}
static inline int pair_unhex(const char* hex, uint8_t* out, size_t n) {   // exactly 2n hex digits
  if (!hex || strlen(hex) != 2 * n) return 0;
  for (size_t i = 0; i < n; i++) {
    int hi = pair_hexval(hex[2 * i]), lo = pair_hexval(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return 0;
    out[i] = (uint8_t)(hi << 4 | lo);
  }
  return 1;
}

// Six digits, every value equally likely: rnd() is esp_random() on the device. out: 7 bytes.
static inline void pair_code(char out[7], uint32_t (*rnd)(void)) {
  uint32_t r;
  do r = rnd(); while (r >= 4294000000u);              // 4294000000 = 4294 * 1000000: no bias
  snprintf(out, 7, "%06lu", (unsigned long)(r % 1000000u));
}

// One pairing run as the device sees it: the CPace inputs and, once it answered the relay's share, the key
// confirmation key. Wiped with pair_run_clear().
typedef struct { uint8_t sid[32]; uint8_t ci[128]; size_t ciLen; uint8_t Ya[32]; uint8_t mk[64]; } pair_run;
static inline void pair_run_clear(pair_run* r) { sodium_memzero(r, sizeof *r); }

// sid = dn || rn; CI = lv_cat(PAIR_PROTOCOL, id, hw, at). 0 when a value is malformed or CI does not fit.
static inline int pair_context(pair_run* r, const char* dn, const char* rn, const char* hw, const char* at, const uint8_t id[32]) {
  if (!pair_unhex(dn, r->sid, 16) || !pair_unhex(rn, r->sid + 16, 16)) return 0;
  const void* parts[4] = { PAIR_PROTOCOL, id, hw, at };
  size_t lens[4] = { sizeof(PAIR_PROTOCOL) - 1, 32, strlen(hw), strlen(at) }, n = 0;
  for (int i = 0; i < 4; i++) {
    uint8_t l[5];
    size_t ll = cpace_leb128(lens[i], l);
    if (n + ll + lens[i] > sizeof r->ci) return 0;
    memcpy(r->ci + n, l, ll);
    memcpy(r->ci + n + ll, parts[i], lens[i]);
    n += ll + lens[i];
  }
  r->ciLen = n;
  return 1;
}

// The device's answer to the relay's share Ya (64 hex): its own share Yb and its tag over lv_cat(Yb, "device"), as
// hex. y: 32 random bytes, used as the scalar and wiped. 0 when Ya is not a valid share (or y was all zero): the run
// failed.
static inline int pair_answer(pair_run* r, const char* code, const char* YaHex, uint8_t y[32], char YbHex[65], char tagHex[129]) {
  uint8_t g[32], Yb[32], K[32], isk[64], tag[64];
  int ok = pair_unhex(YaHex, r->Ya, 32) && cpace_scalar(y);
  if (ok) {
    cpace_generator(code, strlen(code), r->ci, r->ciLen, r->sid, 32, g);
    ok = cpace_share(y, g, Yb) && cpace_k(y, r->Ya, K);
  }
  if (ok) {
    cpace_isk(r->sid, 32, K, r->Ya, PAIR_AD_RELAY, Yb, PAIR_AD_DEVICE, isk);
    cpace_mac_key(r->sid, 32, isk, r->mk);
    cpace_part parts[2] = { { Yb, 32 }, { PAIR_AD_DEVICE, sizeof(PAIR_AD_DEVICE) - 1 } };
    cpace_tag(r->mk, parts, 2, tag);
    pair_hex(Yb, 32, YbHex);
    pair_hex(tag, 64, tagHex);
  }
  sodium_memzero(y, 32);
  sodium_memzero(K, sizeof K);
  sodium_memzero(isk, sizeof isk);
  return ok;
}

// The relay's tag over lv_cat(Ya, "relay", token, ota) with this run's key: only a relay that used the same code,
// session, identity and address can make it. Compared in constant time.
static inline int pair_keys_ok(const pair_run* r, const char* token, const char* ota, const char* tagHex) {
  uint8_t want[64], got[64];
  if (!pair_unhex(tagHex, got, 64)) return 0;
  cpace_part parts[4] = { { r->Ya, 32 }, { PAIR_AD_RELAY, sizeof(PAIR_AD_RELAY) - 1 }, { token, strlen(token) }, { ota, strlen(ota) } };
  cpace_tag(r->mk, parts, 4, want);
  return crypto_verify_64(want, got) == 0;
}

// The relay's answer to GET /id?n=<nonce>&at=<at>, checked with the key pinned at pairing.
static inline int pair_id_ok(const uint8_t pub[32], const char* nonce, const char* at, const char* sigHex) {
  char m[200];
  uint8_t sig[64];
  int n = snprintf(m, sizeof m, PAIR_ID_PROTOCOL "\nn=%s\nat=%s\n", nonce, at);
  if (n <= 0 || n >= (int)sizeof m || !pair_unhex(sigHex, sig, 64)) return 0;
  return crypto_sign_verify_detached(sig, (const unsigned char*)m, (unsigned long long)n, pub) == 0;
}

// The first 16 hex digits of SHA-256(identity key): the "id" the relay's mDNS advert carries (pairing.ts fingerprint).
static inline void pair_fingerprint(const uint8_t pub[32], char out[17]) {
  uint8_t h[32];
  char all[65];
  crypto_hash_sha256(h, pub, 32);
  pair_hex(h, 32, all);
  memcpy(out, all, 16);
  out[16] = 0;
}

// The relay address typed into the setup page, as a WebSocket URL. Takes "192.0.2.10", "192.0.2.10:9000",
// "ws://192.0.2.10:8787/ws" or "ws://192.0.2.10:8787" (path /ws); a host name works too. Pairing and the identity
// check bind to the address the device dials, so a wss:// relay (behind a TLS proxy) is set with make_secrets.sh
// instead (README_BUILD.md). 0 for anything else.
static inline int pair_relay_url(const char* in, char* out, size_t cap) {
  while (*in == ' ') in++;
  size_t len = strlen(in);
  while (len && in[len - 1] == ' ') len--;
  if (!len || len > 120) return 0;
  char s[128];
  memcpy(s, in, len);
  s[len] = 0;
  const char* host = s;
  if (!strncmp(s, "ws://", 5)) host = s + 5;
  else if (strstr(s, "://")) return 0;
  char* slash = strchr((char*)host, '/');
  const char* path = "/ws";
  if (slash) {
    if (strcmp(slash, "/ws") && strcmp(slash, "/")) return 0;
    *slash = 0;
  }
  char* colon = strchr((char*)host, ':');
  long port = PAIR_DEFAULT_PORT;
  if (colon) {
    char* end;
    port = strtol(colon + 1, &end, 10);
    if (*end || port <= 0 || port > 65535 || end == colon + 1) return 0;
    *colon = 0;
  }
  if (!*host) return 0;
  for (const char* c = host; *c; c++)
    if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-')) return 0;
  int n = snprintf(out, cap, "ws://%s:%ld%s", host, port, path);
  return n > 0 && (size_t)n < cap;
}

// A ws:// URL's host and port ("ws://192.0.2.10:8787/ws" -> "192.0.2.10", 8787) and its path. 0 for wss:// or junk.
static inline int pair_split_url(const char* url, char* host, size_t hostCap, uint16_t* port, char* path, size_t pathCap) {
  if (strncmp(url, "ws://", 5)) return 0;
  const char* h = url + 5;
  const char* slash = strchr(h, '/');
  const char* colon = strchr(h, ':');
  if (colon && slash && colon > slash) colon = NULL;
  size_t hl = (size_t)((colon ? colon : slash ? slash : h + strlen(h)) - h);
  if (!hl || hl >= hostCap) return 0;
  memcpy(host, h, hl);
  host[hl] = 0;
  long p = colon ? strtol(colon + 1, NULL, 10) : 80;
  if (p <= 0 || p > 65535) return 0;
  *port = (uint16_t)p;
  snprintf(path, pathCap, "%s", slash ? slash : "/");
  return 1;
}

// Failed runs (the device answered a share and got no keys with a matching tag): after PAIR_MAX_FAILS the device stops
// and starts again with a new code, first after PAIR_FAIL_WAIT_MS, then twice as long each round up to 64 times that
// (about an hour). Each run is one guess at the code for whoever made the share, so a relay that only guesses gets a
// few tries an hour (each one in a million). The time is the caller's millis().
typedef struct { int fails; int rounds; uint32_t waitUntil; } pair_guard;
static inline uint32_t pair_guard_failed(pair_guard* g, uint32_t now) {
  if (++g->fails < PAIR_MAX_FAILS) return 0;
  uint32_t wait = (uint32_t)PAIR_FAIL_WAIT_MS << (g->rounds < 6 ? g->rounds : 6);
  g->fails = 0;
  g->rounds++;
  g->waitUntil = now + wait;
  if (!g->waitUntil) g->waitUntil = 1;
  return wait;
}
static inline int pair_guard_waiting(pair_guard* g, uint32_t now) {
  if (!g->waitUntil) return 0;
  if ((int32_t)(now - g->waitUntil) >= 0) { g->waitUntil = 0; return 0; }
  return 1;
}
