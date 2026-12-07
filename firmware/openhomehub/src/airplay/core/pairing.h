// Pairing state machines for one control connection (SPEC 3.3 transient pair-setup, 3.5 pair-verify).
// Each takes a TLV8 request body and produces the TLV8 reply body.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "srp.h"

namespace ap {

struct Identity {             // the receiver's long-term identity (generated once, stored)
  std::string deviceId;       // "AA:BB:CC:DD:EE:FF"
  uint8_t edPublic[32];
  uint8_t edSecret[64];       // libsodium layout: seed || public
};

class PairSetup {
 public:
  enum Result { kContinue, kDone, kFailed };
  // Test hook: fixed salt / private value instead of random ones.
  void set_fixed_values(const uint8_t salt[16], const uint8_t b[32]);
  Result handle(const uint8_t* body, size_t len, std::vector<uint8_t>& reply);
  // Valid after kDone: the 64-byte SRP session key K (keys the control and event channels).
  const uint8_t* session_key() const { return K_; }
  bool transient() const { return transient_; }
  int state() const { return state_; }

 private:
  SrpServer* srp_ = nullptr;
  int state_ = 0;
  bool transient_ = false;
  bool fixed_ = false;
  uint8_t fixedSalt_[16], fixedB_[32];
  uint8_t K_[64];
 public:
  ~PairSetup() { delete srp_; }
};

class PairVerify {
 public:
  enum Result { kContinue, kDone, kFailed };
  explicit PairVerify(const Identity& id) : id_(id) {}
  void set_fixed_ephemeral(const uint8_t priv[32]);   // test hook
  // M3 policy (SPEC 3.5, QUESTIONS.md Q3): accept the controller's M3 without checking its signature (we store no
  // controllers), reply State=4 without error.
  Result handle(const uint8_t* body, size_t len, std::vector<uint8_t>& reply);
  const uint8_t* shared_secret() const { return shared_; }

 private:
  const Identity& id_;
  int state_ = 0;
  bool fixed_ = false;
  uint8_t fixedPriv_[32];
  uint8_t ourPriv_[32], ourPub_[32], theirPub_[32], shared_[32], key_[32];
};

}  // namespace ap
