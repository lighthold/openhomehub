#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "pairing.h"
#include "crypto.h"
#include "tlv8.h"
#include <string.h>

namespace ap {

static void error_reply(std::vector<uint8_t>& reply, uint8_t state, uint8_t err) {
  Tlv8Writer w;
  w.add_u8(kTlvState, state);
  w.add_u8(kTlvError, err);
  reply = w.bytes();
}

void PairSetup::set_fixed_values(const uint8_t salt[16], const uint8_t b[32]) {
  fixed_ = true;
  memcpy(fixedSalt_, salt, 16);
  memcpy(fixedB_, b, 32);
}

PairSetup::Result PairSetup::handle(const uint8_t* body, size_t len, std::vector<uint8_t>& reply) {
  std::vector<Tlv8Item> items;
  if (!tlv8_parse(body, len, items)) { error_reply(reply, (uint8_t)(state_ + 1), kTlvErrUnknown); return kFailed; }
  int64_t st = tlv8_int(items, kTlvState);
  if (st == 1) {                                     // M1 (a repeated M1 restarts the exchange)
    int64_t flags = tlv8_int(items, kTlvFlags);
    transient_ = flags >= 0 && (flags & 0x10);
    uint8_t salt[16], b[32];
    if (fixed_) { memcpy(salt, fixedSalt_, 16); memcpy(b, fixedB_, 32); }
    else {
      random_bytes(salt, 16);
      while (salt[0] == 0) random_bytes(salt, 1);   // first byte non-zero (SPEC 3.3)
      random_bytes(b, 32);
    }
    delete srp_;
    srp_ = new SrpServer;
    if (!srp_->begin("Pair-Setup", "3939", salt, 16, b, 32)) { error_reply(reply, 2, kTlvErrUnknown); state_ = 0; return kFailed; }
    Tlv8Writer w;
    w.add_u8(kTlvState, 2);
    w.add(kTlvSalt, salt, 16);
    w.add(kTlvPublicKey, srp_->B_padded());
    reply = w.bytes();
    state_ = 2;
    return kContinue;
  }
  if (st == 3 && state_ == 2 && srp_) {              // M3
    const std::vector<uint8_t>* A = tlv8_find(items, kTlvPublicKey);
    const std::vector<uint8_t>* proof = tlv8_find(items, kTlvProof);
    state_ = 0;
    // Normal (non-transient) pair-setup is not supported: SPEC 3.3 says to fail at M3.
    if (!transient_ || !A || !proof || !srp_->set_A(A->data(), A->size()) || !srp_->verify_M1(proof->data(), proof->size())) {
      error_reply(reply, 4, kTlvErrAuthentication);
      return kFailed;
    }
    memcpy(K_, srp_->K(), 64);
    Tlv8Writer w;
    w.add_u8(kTlvState, 4);
    w.add(kTlvProof, srp_->M2(), 64);
    reply = w.bytes();
    state_ = 4;
    delete srp_;
    srp_ = nullptr;
    return kDone;
  }
  error_reply(reply, (uint8_t)(st > 0 ? st + 1 : 2), kTlvErrUnknown);
  state_ = 0;
  return kFailed;
}

void PairVerify::set_fixed_ephemeral(const uint8_t priv[32]) { fixed_ = true; memcpy(fixedPriv_, priv, 32); }

PairVerify::Result PairVerify::handle(const uint8_t* body, size_t len, std::vector<uint8_t>& reply) {
  std::vector<Tlv8Item> items;
  if (!tlv8_parse(body, len, items)) { error_reply(reply, 2, kTlvErrUnknown); return kFailed; }
  int64_t st = tlv8_int(items, kTlvState);
  if (st == 1) {
    const std::vector<uint8_t>* pk = tlv8_find(items, kTlvPublicKey);
    if (!pk || pk->size() != 32) { error_reply(reply, 2, kTlvErrUnknown); state_ = 0; return kFailed; }
    memcpy(theirPub_, pk->data(), 32);
    if (fixed_) memcpy(ourPriv_, fixedPriv_, 32); else random_bytes(ourPriv_, 32);
    x25519_public(ourPub_, ourPriv_);
    if (!x25519_shared(shared_, ourPriv_, theirPub_)) { error_reply(reply, 2, kTlvErrAuthentication); state_ = 0; return kFailed; }
    // signature over our ephemeral public || deviceid || controller ephemeral public
    std::vector<uint8_t> info(ourPub_, ourPub_ + 32);
    info.insert(info.end(), id_.deviceId.begin(), id_.deviceId.end());
    info.insert(info.end(), theirPub_, theirPub_ + 32);
    uint8_t sig[64];
    ed25519_sign(sig, info.data(), info.size(), id_.edSecret);
    Tlv8Writer sub;
    sub.add(kTlvIdentifier, id_.deviceId);
    sub.add(kTlvSignature, sig, 64);
    hkdf_sha512(shared_, 32, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", key_, 32);
    std::vector<uint8_t> enc(sub.bytes().size() + 16);
    uint8_t nonce[12];
    nonce_label(nonce, "PV-Msg02");
    aead_seal(key_, nonce, nullptr, 0, sub.bytes().data(), sub.bytes().size(), enc.data());
    Tlv8Writer w;
    w.add_u8(kTlvState, 2);
    w.add(kTlvPublicKey, ourPub_, 32);
    w.add(kTlvEncryptedData, enc);
    reply = w.bytes();
    state_ = 2;
    return kContinue;
  }
  if (st == 3 && state_ == 2) {
    state_ = 0;
    const std::vector<uint8_t>* enc = tlv8_find(items, kTlvEncryptedData);
    if (!enc || enc->size() < 16) { error_reply(reply, 4, kTlvErrAuthentication); return kFailed; }
    std::vector<uint8_t> pt(enc->size() - 16);
    uint8_t nonce[12];
    nonce_label(nonce, "PV-Msg03");
    if (!aead_open(key_, nonce, nullptr, 0, enc->data(), pt.size(), enc->data() + pt.size(), pt.data())) {
      error_reply(reply, 4, kTlvErrAuthentication);
      return kFailed;
    }
    // The controller's signature would need its stored long-term key; we keep none (transient pairing only), so it
    // is not checked. See QUESTIONS.md Q3.
    Tlv8Writer w;
    w.add_u8(kTlvState, 4);
    reply = w.bytes();
    return kDone;
  }
  error_reply(reply, (uint8_t)(st > 0 ? st + 1 : 2), kTlvErrUnknown);
  state_ = 0;
  return kFailed;
}

}  // namespace ap
#endif
