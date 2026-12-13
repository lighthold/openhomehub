// The same firmware also runs without an H2. Only explicit USB setup can enable its UART or add a Matter target.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hub {
constexpr size_t kMaxTargets = 8;
constexpr size_t kName = 32;

inline bool valid_name(const char* name) {
  if (!name || !*name || *name == '-') return false;
  size_t n = 0;
  while (*name) {
    char c = *name++;
    if (++n > kName || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}

inline int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline size_t decode(const char* text, uint8_t* out, size_t capacity) {
  size_t len = strlen(text);
  if (!len || (len & 1) || len / 2 > capacity) return 0;
  for (size_t i = 0; i < len; i += 2) {
    int a = hex(text[i]), b = hex(text[i + 1]);
    if (a < 0 || b < 0) return 0;
    out[i / 2] = (uint8_t)(a * 16 + b);
  }
  return len / 2;
}

struct Target {
  uint64_t fabricId;
  uint64_t localNode;
  uint64_t node;
  uint16_t endpoint;
  uint8_t fabricIndex;
  char name[kName + 1];
};

inline bool number(const char*& p, unsigned base, uint64_t maxValue, uint64_t& value) {
  value = 0;
  while (*p && *p != ' ') {
    int digit = hex(*p++);
    if (digit < 0 || (unsigned)digit >= base || value > (maxValue - digit) / base) return false;
    value = value * base + digit;
  }
  return value != 0;
}

inline bool parse_target(const char* args, Target& target) {
  const char* end = strchr(args, ' ');
  if (!end || end - args > (int)kName) return false;
  target = {};
  memcpy(target.name, args, end - args);
  if (!valid_name(target.name)) return false;
  const char* p = end + 1;
  uint64_t index, endpoint;
  if (!number(p, 10, 254, index) || *p++ != ' ' ||
      !number(p, 16, 0xFFFFFFEFFFFFFFFFULL, target.node) || *p++ != ' ' ||
      !number(p, 10, 65534, endpoint) || *p) return false;
  target.fabricIndex = (uint8_t)index;
  target.endpoint = (uint16_t)endpoint;
  return true;
}

struct Targets {
  Target slots[kMaxTargets];
  Target* find(const char* name) {
    if (!valid_name(name)) return nullptr;
    for (auto& t : slots) if (!strcmp(t.name, name)) return &t;
    return nullptr;
  }
  bool add(const Target& target) {
    if (find(target.name)) return false;
    for (auto& t : slots) if (!*t.name) { t = target; return true; }
    return false;
  }
};
}
