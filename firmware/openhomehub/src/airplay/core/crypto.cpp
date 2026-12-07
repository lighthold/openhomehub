#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "crypto.h"
#include <string.h>
#include <mbedtls/sha512.h>
#include <mbedtls/md.h>
#include <mbedtls/hkdf.h>
#include <sodium.h>

namespace ap {

bool crypto_init() {
  static bool ok = false;
  if (!ok) ok = sodium_init() >= 0;
  return ok;
}
void random_bytes(uint8_t* out, size_t n) { randombytes_buf(out, n); }

void sha512(const uint8_t* data, size_t len, uint8_t out[64]) { mbedtls_sha512(data, len, out, 0); }

Sha512::Sha512() {
  auto* c = new mbedtls_sha512_context;
  mbedtls_sha512_init(c);
  mbedtls_sha512_starts(c, 0);
  ctx_ = c;
}
Sha512::~Sha512() { mbedtls_sha512_free((mbedtls_sha512_context*)ctx_); delete (mbedtls_sha512_context*)ctx_; }
void Sha512::update(const uint8_t* d, size_t n) { mbedtls_sha512_update((mbedtls_sha512_context*)ctx_, d, n); }
void Sha512::update(const char* s) { update((const uint8_t*)s, strlen(s)); }
void Sha512::final(uint8_t out[64]) { mbedtls_sha512_finish((mbedtls_sha512_context*)ctx_, out); }

bool hkdf_sha512(const uint8_t* ikm, size_t ikmLen, const uint8_t* salt, size_t saltLen, const uint8_t* info,
                 size_t infoLen, uint8_t* out, size_t outLen) {
  const mbedtls_md_info_t* md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA512);
  return md && mbedtls_hkdf(md, salt, saltLen, ikm, ikmLen, info, infoLen, out, outLen) == 0;
}
bool hkdf_sha512(const uint8_t* ikm, size_t ikmLen, const char* salt, const char* info, uint8_t* out, size_t outLen) {
  return hkdf_sha512(ikm, ikmLen, (const uint8_t*)salt, strlen(salt), (const uint8_t*)info, strlen(info), out, outLen);
}

void aead_seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadLen,
               const uint8_t* pt, size_t ptLen, uint8_t* out) {
  unsigned long long macLen = 16;
  crypto_aead_chacha20poly1305_ietf_encrypt_detached(out, out + ptLen, &macLen, pt, ptLen, aad, aadLen, nullptr,
                                                     nonce, key);
}
bool aead_open(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadLen,
               const uint8_t* ct, size_t ctLen, const uint8_t tag[16], uint8_t* out) {
  return crypto_aead_chacha20poly1305_ietf_decrypt_detached(out, nullptr, ct, ctLen, tag, aad, aadLen, nonce, key) == 0;
}
void nonce_label(uint8_t nonce[12], const char* label8) { memset(nonce, 0, 4); memcpy(nonce + 4, label8, 8); }
void nonce_counter_le(uint8_t nonce[12], uint64_t c) {
  memset(nonce, 0, 4);
  for (int i = 0; i < 8; i++) nonce[4 + i] = (uint8_t)(c >> (8 * i));
}

void x25519_public(uint8_t pub[32], const uint8_t priv[32]) { crypto_scalarmult_curve25519_base(pub, priv); }
bool x25519_shared(uint8_t shared[32], const uint8_t priv[32], const uint8_t peer[32]) {
  return crypto_scalarmult_curve25519(shared, priv, peer) == 0;
}
void ed25519_from_seed(const uint8_t seed[32], uint8_t pub[32], uint8_t secret64[64]) {
  crypto_sign_ed25519_seed_keypair(pub, secret64, seed);
}
void ed25519_sign(uint8_t sig[64], const uint8_t* msg, size_t len, const uint8_t secret64[64]) {
  crypto_sign_ed25519_detached(sig, nullptr, msg, len, secret64);
}
bool ed25519_verify(const uint8_t sig[64], const uint8_t* msg, size_t len, const uint8_t pub[32]) {
  return crypto_sign_ed25519_verify_detached(sig, msg, len, pub) == 0;
}

std::string to_hex(const uint8_t* d, size_t n) {
  static const char* h = "0123456789abcdef";
  std::string s;
  s.reserve(2 * n);
  for (size_t i = 0; i < n; i++) { s += h[d[i] >> 4]; s += h[d[i] & 15]; }
  return s;
}
std::vector<uint8_t> from_hex(const char* hex) {
  std::vector<uint8_t> v;
  int hi = -1;
  for (const char* p = hex; *p; p++) {
    char c = *p;
    if (c == ' ' || c == '\n' || c == '\t') continue;
    int x = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
    if (x < 0) return {};
    if (hi < 0) hi = x; else { v.push_back((uint8_t)(hi << 4 | x)); hi = -1; }
  }
  if (hi >= 0) return {};
  return v;
}

}  // namespace ap
#endif
