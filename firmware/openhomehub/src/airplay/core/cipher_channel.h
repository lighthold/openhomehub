// Encrypted framing of the control and event TCP connections (SPEC 3.6): frames of
// [2-byte LE plaintext length n (1..1024)] [n bytes ChaCha20 ciphertext] [16-byte Poly1305 tag], AAD = the length
// bytes, nonce = 4 zero bytes + 64-bit LE counter per direction.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <vector>

namespace ap {

enum class ChannelKind { Control, Events };

struct ChannelKeys {
  uint8_t decrypt[32];   // what the receiver reads with
  uint8_t encrypt[32];   // what the receiver writes with
};
// From the 64-byte pair-setup K. asReceiver=false gives the sender's view (for tests and the loopback sender).
bool derive_channel_keys(const uint8_t K[64], ChannelKind kind, ChannelKeys& out, bool asReceiver = true);

class FrameEncryptor {
 public:
  void set_key(const uint8_t key[32]) { for (int i = 0; i < 32; i++) key_[i] = key[i]; counter_ = 0; }
  void encrypt(const uint8_t* data, size_t len, std::vector<uint8_t>& out);   // appends frames to out
  uint64_t counter() const { return counter_; }

 private:
  uint8_t key_[32];
  uint64_t counter_ = 0;
};

class FrameDecryptor {
 public:
  void set_key(const uint8_t key[32]) { for (int i = 0; i < 32; i++) key_[i] = key[i]; counter_ = 0; buf_.clear(); }
  // Feeds received bytes; appends decrypted plaintext to out. False on a bad frame (bad tag or length): the
  // connection must be closed.
  bool feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out);

 private:
  uint8_t key_[32];
  uint64_t counter_ = 0;
  std::vector<uint8_t> buf_;
};

}  // namespace ap
