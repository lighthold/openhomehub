#pragma once
// The device's half of pairing and of the relay identity check (relay/src/pairing.ts has the protocol and the
// reasons), as plain functions over C strings so the host test (pair_host/build.sh) runs this same header against tags
// and signatures made by the relay's code.
//   tag(role) = HMAC-SHA256(key = the six-digit code, pair_message(role, dn, rn, at, extras))
//   identity  = ed25519 signature over "openhomehub-relay-id-v1\nn=<nonce>\nat=<host:port>\n"
// "at" is the relay's address as the device dialled it, "192.0.2.10:8787": a host that forwards the connection to the
// relay has another one, so its tags and signatures do not match.
// libsodium (in every image, like ota_sig.h): HMAC-SHA256, SHA-256 and ed25519 verification need no sodium_init().
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sodium.h>

#define PAIR_PROTOCOL "openhomehub-pair-v1"
#define PAIR_ID_PROTOCOL "openhomehub-relay-id-v1"
#define PAIR_DEFAULT_PORT 8787
#define PAIR_MAX_FAILS 3             // wrong tags before the device waits (pair_guard) and makes a new code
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

// role: "relay", "device" or "keys"; extra: NULL or "k1", "v1", "k2", "v2", ..., NULL. 0 when it does not fit.
static inline int pair_message(char* out, size_t cap, const char* role, const char* dn, const char* rn, const char* at,
                               const char* const* extra) {
  int n = snprintf(out, cap, PAIR_PROTOCOL "\n%s\ndn=%s\nrn=%s\nat=%s\n", role, dn, rn, at);
  if (n <= 0 || (size_t)n >= cap) return 0;
  for (; extra && extra[0] && extra[1]; extra += 2) {
    int m = snprintf(out + n, cap - n, "%s=%s\n", extra[0], extra[1]);
    if (m <= 0 || (size_t)(n + m) >= cap) return 0;
    n += m;
  }
  return n;
}

static inline void pair_tag(const char* code, const char* msg, char hexOut[65]) {
  uint8_t mac[crypto_auth_hmacsha256_BYTES];
  crypto_auth_hmacsha256_state st;
  crypto_auth_hmacsha256_init(&st, (const unsigned char*)code, strlen(code));
  crypto_auth_hmacsha256_update(&st, (const unsigned char*)msg, strlen(msg));
  crypto_auth_hmacsha256_final(&st, mac);
  pair_hex(mac, sizeof mac, hexOut);
}
// The tag the other side sent matches: compared in constant time.
static inline int pair_tag_ok(const char* code, const char* msg, const char* hex) {
  uint8_t want[32], got[32];
  char mine[65];
  if (!pair_unhex(hex, got, 32)) return 0;
  pair_tag(code, msg, mine);
  pair_unhex(mine, want, 32);
  return crypto_verify_32(want, got) == 0;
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

// Wrong relay tags: after PAIR_MAX_FAILS the device stops and starts again with a new code, first after
// PAIR_FAIL_WAIT_MS, then twice as long each round up to 64 times that (about an hour), so a relay that only guesses
// gets a few tries an hour (each one in a million). The time is the caller's millis().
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
