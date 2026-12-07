#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "tlv8.h"

namespace ap {

void Tlv8Writer::add(uint8_t type, const uint8_t* data, size_t len) {
  if (len == 0) { out_.push_back(type); out_.push_back(0); return; }
  while (len > 0) {
    size_t n = len > 255 ? 255 : len;
    out_.push_back(type);
    out_.push_back((uint8_t)n);
    out_.insert(out_.end(), data, data + n);
    data += n; len -= n;
  }
}

bool tlv8_parse(const uint8_t* data, size_t len, std::vector<Tlv8Item>& out) {
  out.clear();
  size_t i = 0;
  bool joinable = false;  // consecutive items of one type form one value; a separator item breaks the chain
  while (i < len) {
    if (len - i < 2) return false;
    uint8_t type = data[i], n = data[i + 1];
    if (len - i - 2 < n) return false;
    const uint8_t* v = data + i + 2;
    if (type == kTlvSeparator) { joinable = false; i += 2 + n; continue; }
    if (joinable && !out.empty() && out.back().type == type) out.back().value.insert(out.back().value.end(), v, v + n);
    else out.push_back({type, std::vector<uint8_t>(v, v + n)});
    joinable = true;
    i += 2 + n;
  }
  return true;
}

const std::vector<uint8_t>* tlv8_find(const std::vector<Tlv8Item>& items, uint8_t type) {
  for (auto& it : items) if (it.type == type) return &it.value;
  return nullptr;
}

int64_t tlv8_int(const std::vector<Tlv8Item>& items, uint8_t type) {
  const std::vector<uint8_t>* v = tlv8_find(items, type);
  if (!v || v->size() > 8) return -1;
  uint64_t r = 0;
  for (size_t i = 0; i < v->size(); i++) r |= (uint64_t)(*v)[i] << (8 * i);
  return (int64_t)r;
}

}  // namespace ap
#endif
