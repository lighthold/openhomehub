// TLV8 as used by the pairing messages (SPEC 3.2): type, length, value; values over 255 bytes are split into
// consecutive items of the same type and joined again when read.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace ap {

enum TlvType : uint8_t {
  kTlvMethod = 0x00, kTlvIdentifier = 0x01, kTlvSalt = 0x02, kTlvPublicKey = 0x03, kTlvProof = 0x04,
  kTlvEncryptedData = 0x05, kTlvState = 0x06, kTlvError = 0x07, kTlvRetryDelay = 0x08, kTlvCertificate = 0x09,
  kTlvSignature = 0x0A, kTlvPermissions = 0x0B, kTlvFragmentData = 0x0C, kTlvFragmentLast = 0x0D,
  kTlvFlags = 0x13, kTlvSeparator = 0xFF,
};
enum TlvError : uint8_t { kTlvErrUnknown = 1, kTlvErrAuthentication = 2, kTlvErrBackoff = 3, kTlvErrMaxPeers = 4,
                          kTlvErrMaxTries = 5, kTlvErrUnavailable = 6, kTlvErrBusy = 7 };

class Tlv8Writer {
 public:
  void add(uint8_t type, const uint8_t* data, size_t len);
  void add(uint8_t type, const std::vector<uint8_t>& v) { add(type, v.data(), v.size()); }
  void add(uint8_t type, const std::string& s) { add(type, (const uint8_t*)s.data(), s.size()); }
  void add_u8(uint8_t type, uint8_t v) { add(type, &v, 1); }
  void separator() { out_.push_back(kTlvSeparator); out_.push_back(0); }
  const std::vector<uint8_t>& bytes() const { return out_; }
  std::vector<uint8_t>& bytes() { return out_; }

 private:
  std::vector<uint8_t> out_;
};

struct Tlv8Item {
  uint8_t type;
  std::vector<uint8_t> value;
};

// Parses a whole TLV8 body. Consecutive fragments of one type are joined; a separator ends an item. Returns false
// on a truncated item.
bool tlv8_parse(const uint8_t* data, size_t len, std::vector<Tlv8Item>& out);
// First item of a type, or nullptr.
const std::vector<uint8_t>* tlv8_find(const std::vector<Tlv8Item>& items, uint8_t type);
// Little-endian integer value of the first item of a type (state, method, flags, error); -1 if absent or > 8 bytes.
int64_t tlv8_int(const std::vector<Tlv8Item>& items, uint8_t type);

}  // namespace ap
