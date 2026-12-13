#pragma once
// Checks a firmware image's ed25519 signature (relay/src/otasign.ts has the scheme) while it streams into flash, so
// ota.cpp can refuse it before Update.end() makes it bootable. The signature covers a manifest
// naming the board, the version, the size and the SHA-256 of the whole image:
//   openhomehub-ota-v1\nboard=<board>\nversion=<version>\nsize=<bytes>\nsha256=<hex>\n
// The same manifest under its first line from before the project was renamed (desk-orb-ota-v1) passes too: firmware
// 0.7 and older checks only that one, so the image that updates such a device is signed that way (ota_push.sh
// LEGACY_SIG=1), and a device on this firmware must still take it.
// libsodium (ESP-IDF's espressif__libsodium, which the esp32 core links into every image) hashes and verifies; the
// host test (ota_sig_host/build.sh) runs this same header against Homebrew's libsodium. Header-only, so that test
// compiles the very code the firmware runs.
//   ota_sig_ctx c; ota_sig_begin(&c); ota_sig_update(&c, buf, n) for every chunk ...;
//   int r = ota_sig_finish(&c, sigHex, OTA_PUBKEY, board, version);   // OTA_SIG_OK or why not (ota_sig_error)
// A generic (installer) image trusts two keys, the owner's pinned at pairing and the project's (release images):
//   int which; ota_sig_finish_keys(&c, sigHex, keys, 2, board, version, &which);   // which: the key that matched
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sodium.h>

enum { OTA_SIG_OK = 0, OTA_SIG_MISSING = 1, OTA_SIG_MALFORMED = 2, OTA_SIG_BAD = 3, OTA_SIG_NO_CRYPTO = 4 };
typedef struct { crypto_hash_sha256_state sha; uint32_t size; int ready; } ota_sig_ctx;

static inline const char* ota_sig_error(int r) {
  switch (r) {
    case OTA_SIG_OK: return "ok";
    case OTA_SIG_MISSING: return "unsigned image";
    case OTA_SIG_MALFORMED: return "malformed signature";
    case OTA_SIG_BAD: return "signature does not match (another key, board, version or a changed image)";
    default: return "no crypto";
  }
}
// No sodium_init(): SHA-256 and Ed25519 verification have no runtime-selected implementations and need no random
// numbers, and sodium_init() would link every other libsodium primitive (Argon2, BLAKE2b, ChaCha20, ...) into the
// image, about 100 KB.
static inline void ota_sig_begin(ota_sig_ctx* c) {
  c->size = 0;
  c->ready = crypto_hash_sha256_init(&c->sha) == 0;
}
static inline void ota_sig_update(ota_sig_ctx* c, const uint8_t* p, size_t n) {
  if (c->ready) crypto_hash_sha256_update(&c->sha, p, n);
  c->size += (uint32_t)n;
}
static inline int ota_sig_hexval(char ch) {
  return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
}
// sigHex: the 128 hex digits from the download's x-fw-sig header (NULL or "" = unsigned). keys: n public keys (NULL
// entries are skipped); *which gets the index of the one that signed (-1: none).
static inline int ota_sig_finish_keys(ota_sig_ctx* c, const char* sigHex, const uint8_t* const* keys, int n, const char* board,
                                      const char* version, int* which) {
  *which = -1;
  if (!c->ready) return OTA_SIG_NO_CRYPTO;
  if (!sigHex || !*sigHex) return OTA_SIG_MISSING;
  uint8_t sig[64];
  if (strlen(sigHex) != 128) return OTA_SIG_MALFORMED;
  for (int i = 0; i < 64; i++) {
    int hi = ota_sig_hexval(sigHex[2 * i]), lo = ota_sig_hexval(sigHex[2 * i + 1]);
    if (hi < 0 || lo < 0) return OTA_SIG_MALFORMED;
    sig[i] = (uint8_t)(hi << 4 | lo);
  }
  if (!board || !version || strchr(board, '\n') || strchr(version, '\n')) return OTA_SIG_BAD;
  uint8_t sha[32];
  crypto_hash_sha256_final(&c->sha, sha);
  c->ready = 0;
  char hex[65];
  for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", sha[i]);
  static const char* const first[] = {"openhomehub-ota-v1", "desk-orb-ota-v1"};
  for (size_t i = 0; i < sizeof first / sizeof first[0]; i++) {
    char m[256];
    int len = snprintf(m, sizeof m, "%s\nboard=%s\nversion=%s\nsize=%lu\nsha256=%s\n", first[i], board, version, (unsigned long)c->size, hex);
    if (len <= 0 || len >= (int)sizeof m) return OTA_SIG_BAD;
    for (int k = 0; k < n; k++)
      if (keys[k] && crypto_sign_verify_detached(sig, (const unsigned char*)m, (unsigned long long)len, keys[k]) == 0) {
        *which = k;
        return OTA_SIG_OK;
      }
  }
  return OTA_SIG_BAD;
}
static inline int ota_sig_finish(ota_sig_ctx* c, const char* sigHex, const uint8_t pub[32], const char* board, const char* version) {
  const uint8_t* keys[1] = {pub};
  int which;
  return ota_sig_finish_keys(c, sigHex, keys, 1, board, version, &which);
}

// Return the suffix after the dotted number, or NULL for a bad number. Nine digits fit even on a 32-bit chip.
static inline const char* ota_version_parts(const char* v, uint32_t parts[4]) {
  if (!v) return NULL;
  for (int i = 0; i < 4; i++) {
    size_t n = strspn(v, "0123456789");
    if (!n || n > 9) return NULL;
    for (size_t j = 0; j < n; j++) parts[i] = parts[i] * 10 + (uint32_t)(*v++ - '0');
    if (*v != '.') return v;
    v++;
  }
  return NULL;
}
// As in logic.ts newer(), only the running image may be a preview. A stable release replaces its own previews.
static inline int ota_version_newer(const char* a, const char* b) {
  uint32_t x[4] = {0}, y[4] = {0};
  const char* offered = ota_version_parts(a, x);
  const char* running = ota_version_parts(b, y);
  if (!offered || *offered || !running) return 0;
  if (*running && (strncmp(running, "-dev.", 5) || strlen(running + 5) != 7 ||
                   strspn(running + 5, "0123456789abcdef") != 7)) return 0;
  for (int i = 0; i < 4; i++) if (x[i] != y[i]) return x[i] > y[i];
  return *running != '\0';
}
