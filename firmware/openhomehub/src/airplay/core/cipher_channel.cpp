#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "cipher_channel.h"
#include "crypto.h"

namespace ap {

static const size_t kMaxFrame = 1024;

bool derive_channel_keys(const uint8_t K[64], ChannelKind kind, ChannelKeys& out, bool asReceiver) {
  // Receiver view (SPEC 3.6 table): control decrypts with Control-Write, encrypts with Control-Read; events decrypt
  // with Events-Read, encrypt with Events-Write.
  const char *salt, *dec, *enc;
  if (kind == ChannelKind::Control) { salt = "Control-Salt"; dec = "Control-Write-Encryption-Key"; enc = "Control-Read-Encryption-Key"; }
  else { salt = "Events-Salt"; dec = "Events-Read-Encryption-Key"; enc = "Events-Write-Encryption-Key"; }
  if (!asReceiver) { const char* t = dec; dec = enc; enc = t; }
  return hkdf_sha512(K, 64, salt, dec, out.decrypt, 32) && hkdf_sha512(K, 64, salt, enc, out.encrypt, 32);
}

void FrameEncryptor::encrypt(const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
  while (len > 0) {
    size_t n = len > kMaxFrame ? kMaxFrame : len;
    size_t at = out.size();
    out.resize(at + 2 + n + 16);
    out[at] = (uint8_t)(n & 0xFF);
    out[at + 1] = (uint8_t)(n >> 8);
    uint8_t nonce[12];
    nonce_counter_le(nonce, counter_++);
    aead_seal(key_, nonce, &out[at], 2, data, n, &out[at + 2]);
    data += n; len -= n;
  }
}

bool FrameDecryptor::feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
  buf_.insert(buf_.end(), data, data + len);
  size_t pos = 0;
  bool ok = true;
  while (buf_.size() - pos >= 2) {
    size_t n = buf_[pos] | (size_t)buf_[pos + 1] << 8;
    if (n == 0 || n > kMaxFrame) { ok = false; break; }
    if (buf_.size() - pos < 2 + n + 16) break;
    uint8_t nonce[12];
    nonce_counter_le(nonce, counter_);
    size_t at = out.size();
    out.resize(at + n);
    if (!aead_open(key_, nonce, &buf_[pos], 2, &buf_[pos + 2], n, &buf_[pos + 2 + n], &out[at])) { out.resize(at); ok = false; break; }
    counter_++;
    pos += 2 + n + 16;
  }
  buf_.erase(buf_.begin(), buf_.begin() + pos);
  return ok;
}

}  // namespace ap
#endif
