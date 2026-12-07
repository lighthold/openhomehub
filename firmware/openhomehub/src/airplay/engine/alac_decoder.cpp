// Our own ALAC decoder; see alac_decoder.h for the sources it was written from and its scope.
#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "alac_decoder.h"
#include "alac_cookie.h"
#include "platform.h"
#include <string.h>

namespace ap {

namespace {

const uint32_t kMaxFrameLength = 16384;   // AirPlay uses 352; 4096 is the usual file frame size
const int kMaxPrefix = 9;                 // unary prefix length at which a value is sent as plain bits instead

inline uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// Two's-complement helpers. Encoders do this arithmetic in 32-bit ints; unsigned maths gives the same wrap-around
// without undefined behaviour on hostile input.
inline int32_t sext(uint32_t v, int bits) {   // sign-extend the low `bits` (1..32) bits
  int sh = 32 - bits;
  return (int32_t)(v << sh) >> sh;
}
inline int32_t add32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
inline int32_t sub32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
inline int sign(int32_t v) { return (v > 0) - (v < 0); }
inline int floor_log2(uint32_t v) { return 31 - __builtin_clz(v); }   // v > 0

}  // namespace

const char* alac_status_text(AlacStatus s) {
  switch (s) {
    case AlacStatus::Ok: return "ok";
    case AlacStatus::BadConfig: return "ALAC: bad decoder configuration";
    case AlacStatus::Unsupported: return "ALAC: unsupported stream variant";
    case AlacStatus::Truncated: return "ALAC: truncated frame";
    case AlacStatus::Corrupt: return "ALAC: corrupt frame";
    case AlacStatus::OutputTooSmall: return "ALAC: output buffer too small";
  }
  return "ALAC: ?";
}

bool alac_parse_cookie(const uint8_t* c, size_t len, AlacConfig& o) {
  if (len < 24) return false;
  o.frameLength = be32(c);
  o.compatibleVersion = c[4];
  o.bitDepth = c[5];
  o.pb = c[6];
  o.mb = c[7];
  o.kb = c[8];
  o.numChannels = c[9];
  o.maxRun = (uint16_t)(c[10] << 8 | c[11]);
  o.maxFrameBytes = be32(c + 12);
  o.avgBitRate = be32(c + 16);
  o.sampleRate = be32(c + 20);
  return true;
}

// MSB-first bit reader. Reading past the end yields zeros and sets `over`; nothing outside the buffer is touched.
struct AlacDecoder::Bits {
  const uint8_t* p;
  size_t len, pos = 0, end;   // positions in bits
  bool over = false;
  Bits(const uint8_t* d, size_t n) : p(d), len(n), end(n * 8) {}
  uint32_t peek(int n) const {   // n in 0..32
    if (!n) return 0;
    size_t byte = pos >> 3;
    uint64_t acc = 0;
    for (int i = 0; i < 5; i++) acc = acc << 8 | (byte + i < len ? p[byte + i] : 0);
    return (uint32_t)(acc >> (40 - (int)(pos & 7) - n)) & (uint32_t)((1ull << n) - 1);
  }
  void skip(size_t n) {
    if (n > end - pos) { pos = end; over = true; }
    else pos += n;
  }
  uint32_t get(int n) {
    uint32_t v = peek(n);
    skip((size_t)n);
    return over ? 0 : v;
  }
  // Adaptive Golomb-Rice value with parameter k: a unary prefix q (ones, ended by a zero), then the remainder
  // modulo 2^k - 1 in k bits, or in k - 1 bits when it is 0 (the k-bit patterns 0 and 1 both mean remainder 0, so one
  // bit is saved). A prefix of kMaxPrefix ones is followed by the value itself in `escBits` plain bits.
  uint32_t golomb(int k, int escBits) {
    uint32_t w = (~peek(kMaxPrefix)) & ((1u << kMaxPrefix) - 1);   // ones -> zeros
    if (!w) {
      skip(kMaxPrefix);
      return get(escBits);
    }
    uint32_t q = (uint32_t)(kMaxPrefix - 1 - floor_log2(w));   // leading ones
    skip(q + 1);
    uint32_t v = q * ((1u << k) - 1);
    uint32_t r = peek(k);
    if (r > 1) {
      v += r - 1;
      skip((size_t)k);
    } else if (k) skip((size_t)k - 1);
    return v;
  }
};

AlacStatus AlacDecoder::init(const AlacConfig& c) {
  cfg_ = AlacConfig();
  if (!c.frameLength || !c.bitDepth || !c.numChannels || !c.kb) return AlacStatus::BadConfig;
  if (c.frameLength > kMaxFrameLength) return AlacStatus::Unsupported;
  if (c.bitDepth != 16 && c.bitDepth != 20 && c.bitDepth != 24) return AlacStatus::Unsupported;
  if (c.numChannels > 2) return AlacStatus::Unsupported;
  cfg_ = c;
  for (int i = 0; i < 2; i++) ch_[i].assign(i < c.numChannels ? c.frameLength : 0, 0);
  low_.assign((size_t)c.frameLength * c.numChannels, 0);
  return AlacStatus::Ok;
}

AlacStatus AlacDecoder::decode(const uint8_t* in, size_t len, int32_t* out, size_t maxFrames, uint32_t& frames,
                               int& channels) {
  frames = 0;
  channels = 0;
  if (!cfg_.frameLength) return AlacStatus::BadConfig;
  Bits b(in, len);
  int nch = 0;
  uint32_t n = 0;
  for (;;) {
    uint32_t tag = b.get(3);
    if (b.over) return AlacStatus::Truncated;
    if (tag == 7) break;                        // end of frame
    int k;
    if (tag == 0 || tag == 3) k = 1;            // single channel element (or LFE, coded the same way)
    else if (tag == 1) k = 2;                   // channel pair element
    else return AlacStatus::Unsupported;        // coupling, data stream, program config, fill
    if (nch + k > cfg_.numChannels) return AlacStatus::Unsupported;
    int32_t* dst[2] = {ch_[nch].data(), k == 2 ? ch_[nch + 1].data() : nullptr};
    uint32_t en = 0;
    AlacStatus s = element(b, k, dst, en);
    if (s != AlacStatus::Ok) return s;
    if (nch && en != n) return AlacStatus::Corrupt;   // elements of one frame disagree on its length
    n = en;
    nch += k;
  }
  if (!nch) return AlacStatus::Corrupt;
  if (n > maxFrames) return AlacStatus::OutputTooSmall;
  for (uint32_t i = 0; i < n; i++)
    for (int c = 0; c < nch; c++) out[(size_t)i * nch + c] = ch_[c][i];
  frames = n;
  channels = nch;
  return AlacStatus::Ok;
}

namespace {

// Adaptive Golomb-Rice residuals. `hist` tracks the recent magnitude (scaled by 2^9); the Rice parameter follows it,
// capped at kb. While it is small, a run of zero residuals is sent as one count.
bool residuals(AlacDecoder::Bits& b, int32_t* out, uint32_t n, uint32_t pb, uint32_t mb, int kb, int bits,
               bool& corrupt) {
  uint32_t hist = mb, zmode = 0;
  for (uint32_t c = 0; c < n;) {
    int k = floor_log2((hist >> 9) + 3);
    if (k > kb) k = kb;
    uint32_t v = b.golomb(k, bits) + zmode;
    if (b.over) return false;
    out[c++] = (int32_t)((v >> 1) ^ (0u - (v & 1)));   // 0, -1, 1, -2, 2, ...
    if (v > 0xFFFF) hist = 0xFFFF;
    else hist = hist + v * pb - ((hist * pb) >> 9);
    zmode = 0;
    if (hist < 128 && c < n) {
      int kz = (hist ? __builtin_clz(hist) : 32) - 24 + (int)((hist + 16) >> 6);
      uint32_t run = b.golomb(kz, 16);
      if (b.over) return false;
      if (run > n - c) { corrupt = true; return false; }
      memset(out + c, 0, run * sizeof(int32_t));
      c += run;
      zmode = run < 0xFFFF ? 1 : 0;
      hist = 0;
    }
  }
  return true;
}

// Adaptive FIR predictor: the first sample is sent as is, the next `num` as differences to their predecessor, then
// each sample is predicted from the `num` before it, relative to the one just before those ("top"). After each
// sample the coefficients move one step against the sign of the error, oldest tap first, until the taps passed
// account for the error.
void predict(int32_t* x, uint32_t n, int16_t* coef, int num, int den, int bits) {
  if (n < 2 || !num) return;
  if (num == 31) {   // plain first-order difference
    for (uint32_t i = 1; i < n; i++) x[i] = sext((uint32_t)add32(x[i], x[i - 1]), bits);
    return;
  }
  uint32_t i = 1;
  for (; i <= (uint32_t)num && i < n; i++) x[i] = sext((uint32_t)add32(x[i], x[i - 1]), bits);
  uint32_t half = den ? 1u << (den - 1) : 0;
  for (; i < n; i++) {
    int32_t top = x[i - num - 1];
    uint32_t acc = 0;
    for (int j = 0; j < num; j++) acc += (uint32_t)(int32_t)coef[j] * (uint32_t)sub32(x[i - 1 - j], top);
    int32_t pred = (int32_t)(acc + half) >> den;
    int64_t err = x[i];
    x[i] = sext((uint32_t)err + (uint32_t)top + (uint32_t)pred, bits);
    int es = (err > 0) - (err < 0);
    if (!es) continue;
    for (int j = num - 1; j >= 0; j--) {
      int32_t d = sub32(top, x[i - 1 - j]);
      int s = sign(d) * es;
      coef[j] = (int16_t)(coef[j] - s);
      err -= (int64_t)(num - j) * (((int64_t)s * d) >> den);
      if (err * es <= 0) break;
    }
  }
}

}  // namespace

AlacStatus AlacDecoder::element(Bits& b, int nch, int32_t* const* dst, uint32_t& n) {
  b.get(4);    // element instance tag
  b.get(12);   // unused
  bool partial = b.get(1);
  int shift = (int)b.get(2) * 8;   // low bits sent separately, uncompressed
  bool verbatim = b.get(1);
  n = partial ? b.get(32) : cfg_.frameLength;
  if (b.over) return AlacStatus::Truncated;
  if (!n || n > cfg_.frameLength) return AlacStatus::Corrupt;
  const int depth = cfg_.bitDepth;

  if (verbatim) {   // escape frame: plain samples, interleaved
    for (uint32_t i = 0; i < n; i++)
      for (int c = 0; c < nch; c++) dst[c][i] = sext(b.get(depth), depth);
    return b.over ? AlacStatus::Truncated : AlacStatus::Ok;
  }

  if (shift >= depth) return AlacStatus::Corrupt;
  const int bits = depth - shift + nch - 1;   // the side channel of a pair needs one more bit
  uint32_t mixBits = b.get(8);
  int32_t mixRes = (int8_t)b.get(8);
  struct { int mode, den, pbf, num; int16_t coef[32]; } p[2];
  for (int c = 0; c < nch; c++) {
    p[c].mode = (int)b.get(4);
    p[c].den = (int)b.get(4);
    p[c].pbf = (int)b.get(3);
    p[c].num = (int)b.get(5);
    for (int j = 0; j < p[c].num; j++) p[c].coef[j] = (int16_t)b.get(16);
    if (b.over) return AlacStatus::Truncated;
    if (p[c].mode != 0) return AlacStatus::Unsupported;
  }
  if (shift)
    for (uint32_t i = 0; i < n * (uint32_t)nch; i++) low_[i] = b.get(shift);
  if (b.over) return AlacStatus::Truncated;

  for (int c = 0; c < nch; c++) {
    bool corrupt = false;
    if (!residuals(b, dst[c], n, (cfg_.pb * (uint32_t)p[c].pbf) >> 2, cfg_.mb, cfg_.kb, bits, corrupt))
      return corrupt ? AlacStatus::Corrupt : AlacStatus::Truncated;
    predict(dst[c], n, p[c].coef, p[c].num, p[c].den, bits);
  }

  if (nch == 2 && mixRes) {   // un-mix: channel 0 carries the weighted mid, channel 1 the difference
    if (mixBits > 31) return AlacStatus::Corrupt;
    int32_t* u = dst[0];
    int32_t* v = dst[1];
    for (uint32_t i = 0; i < n; i++) {
      int32_t l = sub32(add32(u[i], v[i]), (int32_t)(((int64_t)mixRes * v[i]) >> mixBits));
      u[i] = l;
      v[i] = sub32(l, v[i]);
    }
  }
  if (shift)
    for (int c = 0; c < nch; c++)
      for (uint32_t i = 0; i < n; i++) dst[c][i] = (int32_t)((uint32_t)dst[c][i] << shift | low_[(size_t)i * nch + c]);
  return AlacStatus::Ok;
}

namespace {

class AlacAudioDecoder : public AudioDecoder {
 public:
  bool init(const AlacConfig& c) {
    if (d_.init(c) != AlacStatus::Ok) return false;
    buf_.resize((size_t)c.frameLength * c.numChannels);
    return true;
  }
  int decode(const uint8_t* in, size_t len, int16_t* out, size_t maxFrames) override {
    if (!len) return 0;
    uint32_t n = 0;
    int ch = 0;
    last_ = d_.decode(in, len, buf_.data(), d_.config().frameLength, n, ch);
    if (last_ != AlacStatus::Ok) return -1;
    if (n > maxFrames) n = (uint32_t)maxFrames;
    const int sh = d_.config().bitDepth - 16;
    for (uint32_t i = 0; i < n; i++) {
      out[2 * i] = (int16_t)(buf_[(size_t)i * ch] >> sh);
      out[2 * i + 1] = (int16_t)(buf_[(size_t)i * ch + ch - 1] >> sh);   // mono: both sides
    }
    return (int)n;
  }
  const char* error() const override { return alac_status_text(last_); }

 private:
  AlacDecoder d_;
  std::vector<int32_t> buf_;
  AlacStatus last_ = AlacStatus::Ok;
};

}  // namespace

AudioDecoder* make_alac_decoder(uint32_t frameLength, int bitDepth, int sampleRate) {
  if (bitDepth < 16 || bitDepth > 255) return nullptr;
  uint8_t cookie[24];
  alac_cookie(cookie, frameLength, (uint8_t)bitDepth, 2, (uint32_t)sampleRate);
  AlacConfig c;
  alac_parse_cookie(cookie, sizeof cookie, c);
  AlacAudioDecoder* d = new AlacAudioDecoder;
  if (!d->init(c)) { delete d; return nullptr; }
  return d;
}

}  // namespace ap
#endif
