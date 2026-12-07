#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "bplist.h"
#include <string.h>
#include <stdio.h>

namespace ap {

static const int kMaxDepth = 24;
static const size_t kMaxObjects = 50000;   // decoded nodes per parse (references can share objects)

const Plist& Plist::none() { static const Plist n; return n; }

int64_t Plist::as_int(int64_t def) const {
  if (type_ == Int) return (int64_t)u_;
  if (type_ == Real) return (int64_t)r_;
  if (type_ == Bool) return (int64_t)u_;
  return def;
}
uint64_t Plist::as_uint(uint64_t def) const {
  if (type_ == Int || type_ == Uid || type_ == Bool) return u_;
  if (type_ == Real && r_ >= 0) return (uint64_t)r_;
  return def;
}
double Plist::as_real(double def) const {
  if (type_ == Real || type_ == Date) return r_;
  if (type_ == Int) return unsigned_ ? (double)u_ : (double)(int64_t)u_;
  return def;
}
const Plist& Plist::get(const char* key) const {
  if (type_ != Dict) return none();
  for (size_t i = 0; i < keys_.size(); i++) if (keys_[i] == key) return kids_[i];
  return none();
}
Plist& Plist::set(const std::string& key, const Plist& v) {
  for (size_t i = 0; i < keys_.size(); i++) if (keys_[i] == key) { kids_[i] = v; return kids_[i]; }
  keys_.push_back(key);
  kids_.push_back(v);
  return kids_.back();
}

std::string Plist::debug(int depth) const {
  char b[64];
  switch (type_) {
    case Null: return "null";
    case Bool: return u_ ? "true" : "false";
    case Int: snprintf(b, sizeof b, unsigned_ ? "%llu" : "%lld", (unsigned long long)u_); return b;
    case Real: case Date: snprintf(b, sizeof b, "%g", r_); return b;
    case Uid: snprintf(b, sizeof b, "uid:%llu", (unsigned long long)u_); return b;
    case String: return "\"" + (s_.size() > 80 ? s_.substr(0, 80) + "..." : s_) + "\"";
    case Data: {
      std::string r = "<" + std::to_string(s_.size()) + " bytes";
      if (s_.size() <= 16) { r += ":"; for (unsigned char c : s_) { snprintf(b, sizeof b, "%02x", c); r += b; } }
      return r + ">";
    }
    case Array: {
      if (depth > 6) return "[...]";
      std::string r = "[";
      for (size_t i = 0; i < kids_.size(); i++) { if (i) r += ", "; r += kids_[i].debug(depth + 1); }
      return r + "]";
    }
    case Dict: {
      if (depth > 6) return "{...}";
      std::string r = "{";
      for (size_t i = 0; i < kids_.size(); i++) { if (i) r += ", "; r += keys_[i] + ": " + kids_[i].debug(depth + 1); }
      return r + "}";
    }
  }
  return "?";
}

// ---------------- reader ----------------
static uint64_t be(const uint8_t* p, size_t n) { uint64_t v = 0; for (size_t i = 0; i < n; i++) v = (v << 8) | p[i]; return v; }

static void utf8_append(std::string& s, uint32_t cp) {
  if (cp < 0x80) s += (char)cp;
  else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
  else if (cp < 0x10000) { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
  else { s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 0x3F)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
}

class BplistReader {
 public:
  BplistReader(const uint8_t* d, size_t n) : d_(d), n_(n) {}
  bool run(Plist& out) {
    if (n_ < 8 + 32 || memcmp(d_, "bplist00", 8) != 0) return false;
    const uint8_t* t = d_ + n_ - 32;
    offSize_ = t[6]; refSize_ = t[7];
    uint64_t count = be(t + 8, 8), top = be(t + 16, 8), table = be(t + 24, 8);
    if (offSize_ < 1 || offSize_ > 8 || refSize_ < 1 || refSize_ > 8) return false;
    if (count == 0 || count > n_ || top >= count) return false;
    if (table < 8 || table > n_ - 32 || (n_ - 32 - table) / offSize_ < count) return false;
    count_ = count; table_ = table;
    return obj(top, out, 0);
  }

 private:
  bool offset_of(uint64_t ref, uint64_t& off) {
    if (ref >= count_) return false;
    off = be(d_ + table_ + ref * offSize_, offSize_);
    return off >= 8 && off < table_;
  }
  bool length(uint64_t& pos, uint8_t low, uint64_t& len) {   // object length: low nibble or a following int
    if (low != 0xF) { len = low; return true; }
    if (pos >= table_) return false;
    uint8_t m = d_[pos];
    if ((m & 0xF0) != 0x10 || (m & 0x0F) > 3) return false;
    size_t sz = 1u << (m & 0x0F);
    if (pos + 1 + sz > table_) return false;
    len = be(d_ + pos + 1, sz);
    pos += 1 + sz;
    return true;
  }
  bool obj(uint64_t ref, Plist& out, int depth) {
    if (depth > kMaxDepth || ++nodes_ > kMaxObjects) return false;
    uint64_t pos;
    if (!offset_of(ref, pos)) return false;
    uint8_t m = d_[pos++], hi = m >> 4, lo = m & 0x0F;
    uint64_t len;
    switch (hi) {
      case 0x0:
        if (m == 0x08 || m == 0x09) { out = Plist::boolean(m == 0x09); return true; }
        if (m == 0x00) { out = Plist(); return true; }
        return false;
      case 0x1: {
        if (lo > 4) return false;
        size_t sz = 1u << lo;
        if (pos + sz > table_) return false;
        if (sz == 16) { out = Plist::uinteger(be(d_ + pos + 8, 8)); return true; }   // 128-bit: low 64 bits
        uint64_t v = be(d_ + pos, sz);
        out = sz == 8 ? Plist::integer((int64_t)v) : Plist::uinteger(v);
        if (sz == 8) out.unsigned_ = !(v >> 63);
        return true;
      }
      case 0x2: {
        if (lo == 2 && pos + 4 <= table_) { uint32_t u = (uint32_t)be(d_ + pos, 4); float f; memcpy(&f, &u, 4); out = Plist::real(f); return true; }
        if (lo == 3 && pos + 8 <= table_) { uint64_t u = be(d_ + pos, 8); double f; memcpy(&f, &u, 8); out = Plist::real(f); return true; }
        return false;
      }
      case 0x3: {
        if (m != 0x33 || pos + 8 > table_) return false;
        uint64_t u = be(d_ + pos, 8); double f; memcpy(&f, &u, 8); out = Plist::date(f); return true;
      }
      case 0x4:
        if (!length(pos, lo, len) || len > table_ - pos) return false;
        out = Plist::data(d_ + pos, (size_t)len); return true;
      case 0x5:
        if (!length(pos, lo, len) || len > table_ - pos) return false;
        out = Plist::string(std::string((const char*)d_ + pos, (size_t)len)); return true;
      case 0x6: {
        if (!length(pos, lo, len) || len > (table_ - pos) / 2) return false;
        std::string s;
        for (uint64_t i = 0; i < len; i++) {
          uint32_t c = (uint32_t)be(d_ + pos + 2 * i, 2);
          if (c >= 0xD800 && c < 0xDC00 && i + 1 < len) {
            uint32_t c2 = (uint32_t)be(d_ + pos + 2 * (i + 1), 2);
            if (c2 >= 0xDC00 && c2 < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); i++; }
          }
          utf8_append(s, c);
        }
        out = Plist::string(s); return true;
      }
      case 0x8:
        if (pos + lo + 1 > table_) return false;
        out = Plist::uid(be(d_ + pos, lo + 1)); return true;
      case 0xA: {
        if (!length(pos, lo, len) || len > (table_ - pos) / refSize_) return false;
        out = Plist::array();
        out.kids_.reserve((size_t)len);
        for (uint64_t i = 0; i < len; i++) {
          Plist c;
          if (!obj(be(d_ + pos + i * refSize_, refSize_), c, depth + 1)) return false;
          out.kids_.push_back(std::move(c));
        }
        return true;
      }
      case 0xD: {
        if (!length(pos, lo, len) || len > (table_ - pos) / refSize_ / 2) return false;
        out = Plist::dict();
        for (uint64_t i = 0; i < len; i++) {
          Plist k, v;
          if (!obj(be(d_ + pos + i * refSize_, refSize_), k, depth + 1) || !k.is(Plist::String)) return false;
          if (!obj(be(d_ + pos + (len + i) * refSize_, refSize_), v, depth + 1)) return false;
          out.keys_.push_back(k.s_);
          out.kids_.push_back(std::move(v));
        }
        return true;
      }
      default: return false;
    }
  }
  const uint8_t* d_;
  size_t n_;
  uint8_t offSize_ = 0, refSize_ = 0;
  uint64_t count_ = 0, table_ = 0;
  size_t nodes_ = 0;
};

bool bplist_parse(const uint8_t* data, size_t len, Plist& out) {
  BplistReader r(data, len);
  Plist p;
  if (!r.run(p)) return false;
  out = std::move(p);
  return true;
}

// ---------------- writer ----------------
// Objects are written depth-first without de-duplication (allowed by the format); keys are objects too.
namespace {
struct Writer {
  std::vector<uint8_t> body;          // object table, starting after the 8-byte header
  std::vector<uint64_t> offsets;
  size_t refSize = 2;

  void put_be(uint64_t v, size_t n) { for (size_t i = n; i-- > 0;) body.push_back((uint8_t)(v >> (8 * i))); }
  void marker_len(uint8_t hi, uint64_t len) {
    if (len < 15) { body.push_back((uint8_t)(hi << 4 | len)); return; }
    body.push_back((uint8_t)(hi << 4 | 0xF));
    int_obj(len);
  }
  void int_obj(uint64_t v, bool negative = false) {
    if (negative) { body.push_back(0x13); put_be(v, 8); }
    else if (v <= 0xFF) { body.push_back(0x10); put_be(v, 1); }
    else if (v <= 0xFFFF) { body.push_back(0x11); put_be(v, 2); }
    else if (v <= 0xFFFFFFFFull) { body.push_back(0x12); put_be(v, 4); }
    else if (v <= 0x7FFFFFFFFFFFFFFFull) { body.push_back(0x13); put_be(v, 8); }
    else { body.push_back(0x14); put_be(0, 8); put_be(v, 8); }   // 128-bit form for unsigned values >= 2^63
  }
  static size_t count(const Plist& p) {
    size_t n = 1;
    if (p.is(Plist::Array)) for (size_t i = 0; i < p.size(); i++) n += count(p.at(i));
    if (p.is(Plist::Dict)) for (size_t i = 0; i < p.size(); i++) n += 1 + count(p.value_at(i));
    return n;
  }
  void string_obj(const std::string& s) {
    bool ascii = true;
    for (unsigned char c : s) if (c >= 0x80) { ascii = false; break; }
    if (ascii) { marker_len(0x5, s.size()); body.insert(body.end(), s.begin(), s.end()); return; }
    std::vector<uint16_t> u;   // UTF-8 -> UTF-16BE
    for (size_t i = 0; i < s.size();) {
      uint32_t c = (unsigned char)s[i], cp; int extra;
      if (c < 0x80) { cp = c; extra = 0; } else if ((c >> 5) == 6) { cp = c & 0x1F; extra = 1; }
      else if ((c >> 4) == 14) { cp = c & 0x0F; extra = 2; } else if ((c >> 3) == 30) { cp = c & 0x07; extra = 3; }
      else { cp = 0xFFFD; extra = 0; }
      i++;
      for (int k = 0; k < extra && i < s.size(); k++, i++) cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
      if (cp >= 0x10000) { cp -= 0x10000; u.push_back((uint16_t)(0xD800 + (cp >> 10))); u.push_back((uint16_t)(0xDC00 + (cp & 0x3FF))); }
      else u.push_back((uint16_t)cp);
    }
    marker_len(0x6, u.size());
    for (uint16_t c : u) put_be(c, 2);
  }
  // Writes p (and its children) and returns p's object index.
  uint64_t write(const Plist& p) {
    uint64_t idx = offsets.size();
    offsets.push_back(0);
    if (p.is(Plist::Array) || p.is(Plist::Dict)) {
      // Children first would need their indexes up front: reserve the container's ref slots, then patch them.
      size_t n = p.size();
      bool dict = p.is(Plist::Dict);
      std::vector<uint64_t> refs;
      refs.reserve(dict ? 2 * n : n);
      if (dict) {
        for (size_t i = 0; i < n; i++) { uint64_t k = offsets.size(); offsets.push_back(body.size() + 8); string_obj(p.key_at(i)); refs.push_back(k); }
        for (size_t i = 0; i < n; i++) refs.push_back(write(p.value_at(i)));
      } else {
        for (size_t i = 0; i < n; i++) refs.push_back(write(p.at(i)));
      }
      offsets[idx] = body.size() + 8;
      marker_len(dict ? 0xD : 0xA, n);
      for (uint64_t r : refs) put_be(r, refSize);
      return idx;
    }
    offsets[idx] = body.size() + 8;
    switch (p.type()) {
      case Plist::Null: body.push_back(0x00); break;
      case Plist::Bool: body.push_back(p.as_bool() ? 0x09 : 0x08); break;
      case Plist::Int: { int64_t s = p.as_int(); bool neg = s < 0 && p.as_real() < 0; int_obj(p.as_uint(), neg); break; }
      case Plist::Real: { double d = p.as_real(); uint64_t u; memcpy(&u, &d, 8); body.push_back(0x23); put_be(u, 8); break; }
      case Plist::Date: { double d = p.as_real(); uint64_t u; memcpy(&u, &d, 8); body.push_back(0x33); put_be(u, 8); break; }
      case Plist::String: string_obj(p.str()); break;
      case Plist::Data: marker_len(0x4, p.str().size()); body.insert(body.end(), p.str().begin(), p.str().end()); break;
      case Plist::Uid: { uint64_t v = p.as_uint(); size_t n = v <= 0xFF ? 1 : v <= 0xFFFF ? 2 : v <= 0xFFFFFFFFull ? 4 : 8;
                         body.push_back((uint8_t)(0x80 | (n - 1))); put_be(v, n); break; }
      default: body.push_back(0x00); break;
    }
    return idx;
  }
};
}  // namespace

std::vector<uint8_t> bplist_write(const Plist& root) {
  Writer w;
  size_t n = Writer::count(root);
  w.refSize = n <= 0xFF ? 1 : n <= 0xFFFF ? 2 : 4;
  uint64_t top = w.write(root);
  std::vector<uint8_t> out(8);
  memcpy(out.data(), "bplist00", 8);
  out.insert(out.end(), w.body.begin(), w.body.end());
  uint64_t table = out.size();
  size_t offSize = table <= 0xFF ? 1 : table <= 0xFFFF ? 2 : table <= 0xFFFFFFFFull ? 4 : 8;
  for (uint64_t o : w.offsets) for (size_t i = offSize; i-- > 0;) out.push_back((uint8_t)(o >> (8 * i)));
  uint8_t trailer[32] = {0};
  trailer[6] = (uint8_t)offSize; trailer[7] = (uint8_t)w.refSize;
  uint64_t cnt = w.offsets.size();
  for (int i = 0; i < 8; i++) { trailer[8 + i] = (uint8_t)(cnt >> (56 - 8 * i)); trailer[16 + i] = (uint8_t)(top >> (56 - 8 * i));
                                trailer[24 + i] = (uint8_t)(table >> (56 - 8 * i)); }
  out.insert(out.end(), trailer, trailer + 32);
  return out;
}

}  // namespace ap
#endif
