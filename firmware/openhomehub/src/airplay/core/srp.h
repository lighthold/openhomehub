// SRP-6a server side for transient pair-setup (SPEC 3.3): RFC 5054 3072-bit group, g = 5, SHA-512, user
// "Pair-Setup", password "3939". Bignum arithmetic on mbedTLS (hardware MPI on the ESP32-S3/P4).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <vector>

namespace ap {

class SrpServer {
 public:
  static const size_t kNLen = 384;
  SrpServer();
  ~SrpServer();
  // salt: 16 bytes; b: the receiver's private value (32 bytes in practice). Computes v, k and B.
  bool begin(const char* user, const char* pass, const uint8_t* salt, size_t saltLen, const uint8_t* b, size_t bLen);
  const std::vector<uint8_t>& B_padded() const { return B_; }   // 384 bytes
  // A from the controller (any length up to 384 bytes). Computes u, S, K and the expected client proof M1.
  bool set_A(const uint8_t* A, size_t len);
  bool verify_M1(const uint8_t* m1, size_t len) const;   // constant-time compare
  const uint8_t* K() const { return K_; }                // 64 bytes, session secret
  const uint8_t* M1() const { return M1_; }
  const uint8_t* M2() const { return M2_; }
  // For tests: intermediate values as 64-byte hashes or padded integers.
  const uint8_t* x_hash() const { return x_; }
  const uint8_t* k_hash() const { return k_; }
  const uint8_t* u_hash() const { return u_; }
  std::vector<uint8_t> v_padded() const;
  std::vector<uint8_t> S_bytes() const;   // BYTES(S), no leading zeros

 private:
  void* st_;   // mbedTLS state (N, g, v, b, B, S)
  std::vector<uint8_t> B_, salt_, user_;
  uint8_t x_[64], k_[64], u_[64], K_[64], M1_[64], M2_[64];
};

// Controller side, only for host tests and the loopback test sender.
class SrpClient {
 public:
  SrpClient();
  ~SrpClient();
  bool begin(const char* user, const char* pass, const uint8_t* a, size_t aLen);   // computes A
  const std::vector<uint8_t>& A_padded() const { return A_; }
  bool set_salt_B(const uint8_t* salt, size_t saltLen, const uint8_t* B, size_t BLen);   // computes K, M1, M2
  const uint8_t* K() const { return K_; }
  const uint8_t* M1() const { return M1_; }
  const uint8_t* M2() const { return M2_; }

 private:
  void* st_;
  std::vector<uint8_t> A_, user_, pass_;
  uint8_t K_[64], M1_[64], M2_[64];
};

}  // namespace ap
