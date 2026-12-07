// Apple binary property list ("bplist00") reader and writer (SPEC 2.9), enough for the AirPlay control messages:
// bool, int (up to 64-bit unsigned), real, date, string (ASCII and UTF-16), data, array, dict, UID.
// The reader takes network input: it checks every offset, limits nesting depth and the number of decoded objects
// (which also stops reference cycles and shared-reference blow-ups).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace ap {

class Plist {
 public:
  enum Type : uint8_t { Null, Bool, Int, Real, Date, String, Data, Array, Dict, Uid };

  Plist() : type_(Null) {}
  static Plist boolean(bool b) { Plist p(Bool); p.u_ = b; return p; }
  static Plist integer(int64_t v) { Plist p(Int); p.u_ = (uint64_t)v; p.unsigned_ = v >= 0; return p; }
  static Plist uinteger(uint64_t v) { Plist p(Int); p.u_ = v; p.unsigned_ = true; return p; }
  static Plist real(double v) { Plist p(Real); p.r_ = v; return p; }
  static Plist date(double secondsSince2001) { Plist p(Date); p.r_ = secondsSince2001; return p; }
  static Plist string(const std::string& s) { Plist p(String); p.s_ = s; return p; }
  static Plist data(const uint8_t* d, size_t n) { Plist p(Data); p.s_.assign((const char*)d, n); return p; }
  static Plist data(const std::vector<uint8_t>& v) { return data(v.data(), v.size()); }
  static Plist array() { return Plist(Array); }
  static Plist dict() { return Plist(Dict); }
  static Plist uid(uint64_t v) { Plist p(Uid); p.u_ = v; return p; }

  Type type() const { return type_; }
  bool is(Type t) const { return type_ == t; }
  bool as_bool(bool def = false) const { return type_ == Bool ? u_ != 0 : (type_ == Int ? u_ != 0 : def); }
  int64_t as_int(int64_t def = 0) const;    // Int, or a Real truncated
  uint64_t as_uint(uint64_t def = 0) const; // the raw 64 bits of an Int (for 64-bit IDs and binary fractions)
  double as_real(double def = 0) const;     // Real, Date, or Int converted
  const std::string& str() const { return s_; }   // String (UTF-8) or Data (raw bytes)
  std::vector<uint8_t> bytes() const { return std::vector<uint8_t>(s_.begin(), s_.end()); }

  // Array
  size_t size() const { return kids_.size(); }
  const Plist& at(size_t i) const { return i < kids_.size() ? kids_[i] : none(); }
  Plist& push(const Plist& v) { kids_.push_back(v); return kids_.back(); }
  // Dict (insertion order kept)
  const Plist& get(const char* key) const;
  bool has(const char* key) const { return &get(key) != &none(); }
  Plist& set(const std::string& key, const Plist& v);
  const std::string& key_at(size_t i) const { return keys_[i]; }
  const Plist& value_at(size_t i) const { return kids_[i]; }

  // Readable one-line dump for logs (data shown as length, long strings cut).
  std::string debug(int depth = 0) const;

  static const Plist& none();

 private:
  explicit Plist(Type t) : type_(t) {}
  Type type_;
  bool unsigned_ = true;
  uint64_t u_ = 0;
  double r_ = 0;
  std::string s_;
  std::vector<std::string> keys_;   // Dict
  std::vector<Plist> kids_;         // Array elements or Dict values
  friend class BplistReader;
};

bool bplist_parse(const uint8_t* data, size_t len, Plist& out);
std::vector<uint8_t> bplist_write(const Plist& root);

}  // namespace ap
