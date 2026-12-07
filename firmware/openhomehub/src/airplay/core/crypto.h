// Crypto primitives for pairing and the encrypted channels: SHA-512 and HKDF-SHA512 on mbedTLS (hardware SHA on
// the ESP32s), ChaCha20-Poly1305 (IETF, RFC 8439), X25519 and Ed25519 on libsodium. Both libraries ship with the
// Arduino-ESP32 core; the host build links the same versions (airplay_host/build.sh).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace ap {

bool crypto_init();   // libsodium init; call once before anything else (idempotent)
void random_bytes(uint8_t* out, size_t n);

void sha512(const uint8_t* data, size_t len, uint8_t out[64]);
class Sha512 {
 public:
  Sha512();
  ~Sha512();
  void update(const uint8_t* d, size_t n);
  void update(const std::vector<uint8_t>& v) { update(v.data(), v.size()); }
  void update(const char* s);
  void final(uint8_t out[64]);

 private:
  void* ctx_;
};

// HKDF-SHA512 (RFC 5869) with ASCII salt and info.
bool hkdf_sha512(const uint8_t* ikm, size_t ikmLen, const char* salt, const char* info, uint8_t* out, size_t outLen);
bool hkdf_sha512(const uint8_t* ikm, size_t ikmLen, const uint8_t* salt, size_t saltLen, const uint8_t* info,
                 size_t infoLen, uint8_t* out, size_t outLen);

// ChaCha20-Poly1305 IETF. seal writes ptLen bytes of ciphertext followed by the 16-byte tag to out.
void aead_seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadLen,
               const uint8_t* pt, size_t ptLen, uint8_t* out);
// open: ct is ctLen bytes of ciphertext, tag the 16-byte tag; writes ctLen bytes of plaintext. False on a bad tag.
bool aead_open(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadLen,
               const uint8_t* ct, size_t ctLen, const uint8_t tag[16], uint8_t* out);
// Nonce helpers: 4 zero bytes + 8 bytes (an ASCII label such as "PV-Msg02", or a counter little-endian).
void nonce_label(uint8_t nonce[12], const char* label8);
void nonce_counter_le(uint8_t nonce[12], uint64_t counter);

void x25519_public(uint8_t pub[32], const uint8_t priv[32]);
bool x25519_shared(uint8_t shared[32], const uint8_t priv[32], const uint8_t peerPub[32]);
void ed25519_from_seed(const uint8_t seed[32], uint8_t pub[32], uint8_t secret64[64]);
void ed25519_sign(uint8_t sig[64], const uint8_t* msg, size_t len, const uint8_t secret64[64]);
bool ed25519_verify(const uint8_t sig[64], const uint8_t* msg, size_t len, const uint8_t pub[32]);

std::string to_hex(const uint8_t* d, size_t n);
inline std::string to_hex(const std::vector<uint8_t>& v) { return to_hex(v.data(), v.size()); }
std::vector<uint8_t> from_hex(const char* hex);   // ignores spaces; empty on bad input

}  // namespace ap
