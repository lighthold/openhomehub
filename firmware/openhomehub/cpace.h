#pragma once
// CPace (draft-irtf-cfrg-cpace-21) with ristretto255 and SHA-512, initiator-responder mode: the device's side of the
// PAKE pairing runs (relay/src/cpace.ts has the relay's side and the reasons). libsodium in the Arduino-ESP32 core
// (1.0.21, full build) has every piece: crypto_core_ristretto255_from_hash() is RFC 9496's element derivation the
// draft asks for, crypto_scalarmult_ristretto255() refuses non-canonical encodings and the identity (the draft's
// scalar_mult_vfy abort). Header-only so pair_host/build.sh runs this same code against the draft's test vectors and
// the relay's.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sodium.h>

#define CPACE_DSI "CPaceRistretto255"
#define CPACE_S_IN_BYTES 128         // SHA-512's input block

// prepend_len's LEB128 length. out: at least 5 bytes; returns its length.
static inline size_t cpace_leb128(size_t n, uint8_t* out) {
  size_t i = 0;
  do { out[i++] = (uint8_t)(n < 128 ? n : ((n & 0x7f) | 0x80)); n >>= 7; } while (n);
  return i;
}
static inline void cpace_lv_sha(crypto_hash_sha512_state* st, const void* data, size_t len) {
  uint8_t l[5];
  crypto_hash_sha512_update(st, l, cpace_leb128(len, l));
  crypto_hash_sha512_update(st, (const unsigned char*)data, len);
}
static inline void cpace_lv_hmac(crypto_auth_hmacsha512_state* st, const void* data, size_t len) {
  uint8_t l[5];
  crypto_auth_hmacsha512_update(st, l, cpace_leb128(len, l));
  crypto_auth_hmacsha512_update(st, (const unsigned char*)data, len);
}

// g = element_derivation(SHA-512(generator_string(DSI, PRS, CI, sid))): the encoded generator. Hashed as a stream, so
// the generator string never sits in memory (the zero padding fills the first block after DSI and PRS).
static inline void cpace_generator(const void* prs, size_t prsLen, const void* ci, size_t ciLen, const void* sid, size_t sidLen,
                                   uint8_t g[32]) {
  static const uint8_t zeros[CPACE_S_IN_BYTES] = {0};
  uint8_t l[5];
  size_t dsiLen = sizeof(CPACE_DSI) - 1;
  size_t used = cpace_leb128(prsLen, l) + prsLen + cpace_leb128(dsiLen, l) + dsiLen + 1;
  size_t zpad = used < CPACE_S_IN_BYTES ? CPACE_S_IN_BYTES - used : 0;
  crypto_hash_sha512_state st;
  uint8_t h[64];
  crypto_hash_sha512_init(&st);
  cpace_lv_sha(&st, CPACE_DSI, dsiLen);
  cpace_lv_sha(&st, prs, prsLen);
  cpace_lv_sha(&st, zeros, zpad);
  cpace_lv_sha(&st, ci, ciLen);
  cpace_lv_sha(&st, sid, sidLen);
  crypto_hash_sha512_final(&st, h);
  crypto_core_ristretto255_from_hash(g, h);
  sodium_memzero(h, sizeof h);
}

// sample_scalar() as the draft recommends: 32 random bytes (the caller fills y: esp_fill_random() on the device) with
// the bits above 252 cleared. 0 when the result is zero (a chance of 2^-252): draw again.
static inline int cpace_scalar(uint8_t y[32]) {
  y[31] &= 0x0f;
  uint8_t any = 0;
  for (int i = 0; i < 32; i++) any |= y[i];
  return any != 0;
}

// Y = y * g. 0 only if the result is the identity, which a scalar below the group order and a generator never give.
static inline int cpace_share(const uint8_t y[32], const uint8_t g[32], uint8_t Y[32]) {
  return crypto_scalarmult_ristretto255(Y, y, g) == 0;
}
// K = scalar_mult_vfy(y, X): 0 when X is not a canonical ristretto255 encoding or K is the identity (abort).
static inline int cpace_k(const uint8_t y[32], const uint8_t X[32], uint8_t K[32]) {
  return crypto_scalarmult_ristretto255(K, y, X) == 0;
}

// ISK = SHA-512(lv_cat(DSI || "_ISK", sid, K) || lv_cat(Ya, ADa) || lv_cat(Yb, ADb)).
static inline void cpace_isk(const void* sid, size_t sidLen, const uint8_t K[32], const uint8_t Ya[32], const char* ADa,
                             const uint8_t Yb[32], const char* ADb, uint8_t isk[64]) {
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  cpace_lv_sha(&st, CPACE_DSI "_ISK", sizeof(CPACE_DSI "_ISK") - 1);
  cpace_lv_sha(&st, sid, sidLen);
  cpace_lv_sha(&st, K, 32);
  cpace_lv_sha(&st, Ya, 32);
  cpace_lv_sha(&st, ADa, strlen(ADa));
  cpace_lv_sha(&st, Yb, 32);
  cpace_lv_sha(&st, ADb, strlen(ADb));
  crypto_hash_sha512_final(&st, isk);
}

// mac_key = SHA-512("CPaceMac" || sid || ISK), the draft's section 10.4.
static inline void cpace_mac_key(const void* sid, size_t sidLen, const uint8_t isk[64], uint8_t mk[64]) {
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, (const unsigned char*)"CPaceMac", 8);
  crypto_hash_sha512_update(&st, (const unsigned char*)sid, sidLen);
  crypto_hash_sha512_update(&st, isk, 64);
  crypto_hash_sha512_final(&st, mk);
}

// HMAC-SHA-512(mac_key, lv_cat(parts...)). parts: pointer, length pairs; n of them.
typedef struct { const void* p; size_t n; } cpace_part;
static inline void cpace_tag(const uint8_t mk[64], const cpace_part* parts, int n, uint8_t tag[64]) {
  crypto_auth_hmacsha512_state st;
  crypto_auth_hmacsha512_init(&st, mk, 64);
  for (int i = 0; i < n; i++) cpace_lv_hmac(&st, parts[i].p, parts[i].n);
  crypto_auth_hmacsha512_final(&st, tag);
}
