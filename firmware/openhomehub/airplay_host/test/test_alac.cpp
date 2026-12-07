// Tests of our own ALAC decoder (engine/alac_decoder.cpp): FFmpeg's libavcodec encodes varied PCM, our decoder must
// give back the encoder's input bit for bit and agree with libavcodec's decoder; malformed input must fail cleanly.
// ALAC_FUZZ_ITERS sets the fuzz iterations (default 20000; build.sh sanitize runs many more under ASan/UBSan).
#include "test.h"
#include "engine/alac_decoder.h"
#include "engine/alac_cookie.h"
#include "engine/platform.h"
#include "ff_alac.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <memory>
#include <random>

using namespace ap;

namespace {

struct Signal { const char* name; std::vector<int32_t> pcm; };   // interleaved, sign-extended at the bit depth

int32_t clampi(double v, int bits) {
  double mx = (double)((1 << (bits - 1)) - 1), mn = -(double)(1 << (bits - 1));
  return (int32_t)lrint(v > mx ? mx : v < mn ? mn : v);
}

std::vector<Signal> make_signals(int frames, int ch, int bits, uint32_t seed) {
  std::mt19937 rng(seed);
  const double full = (double)(1 << (bits - 1));
  const int32_t mx = (1 << (bits - 1)) - 1, mn = -(1 << (bits - 1));
  std::uniform_int_distribution<int32_t> any(mn, mx);
  std::normal_distribution<double> gauss(0.0, 1.0);
  std::vector<Signal> s;
  auto add = [&](const char* name, auto fn) {   // fn(frame, channel) -> sample
    Signal x{name, std::vector<int32_t>((size_t)frames * ch)};
    for (int i = 0; i < frames; i++)
      for (int c = 0; c < ch; c++) x.pcm[(size_t)i * ch + c] = fn(i, c);
    s.push_back(std::move(x));
  };
  add("silence", [&](int, int) { return 0; });
  add("sine", [&](int i, int c) { return clampi(0.5 * full * sin(2 * M_PI * (c ? 440.0 : 1000.0) * i / 44100), bits); });
  add("white_noise_full", [&](int, int) { return any(rng); });
  add("quiet_noise", [&](int, int) { return clampi(1.5 * gauss(rng), bits); });   // mostly -2..2: zero runs, small k
  add("chirp", [&](int i, int c) {   // 20 Hz -> 20 kHz log sweep with a swelling envelope, right lagging left
    double t = (double)(i - c * 7) / 44100, T = (double)frames / 44100;
    double ph = 2 * M_PI * 20 * T / log(1000.0) * (exp(t / T * log(1000.0)) - 1);
    return clampi(0.8 * full * sin(ph) * (0.3 + 0.7 * fabs(sin(M_PI * t / T * 3))), bits);
  });
  add("music_like", [&](int i, int c) {   // harmonics, tremolo, a little noise, correlated channels (mid/side)
    double t = (double)i / 44100, v = 0;
    for (int h = 1; h <= 6; h++) v += sin(2 * M_PI * 220 * h * t + h) / h;
    v *= 0.25 * (1 + 0.5 * sin(2 * M_PI * 3 * t));
    v += (c ? 0.1 : -0.05) * sin(2 * M_PI * 3300 * t) + 0.002 * gauss(rng);
    return clampi(full * v, bits);
  });
  add("clipped", [&](int i, int c) { return clampi(3.0 * full * sin(2 * M_PI * (150.0 + 50 * c) * i / 44100), bits); });
  add("dc_extremes", [&](int i, int c) { return ((i / 500) & 1) ^ c ? mx : mn; });
  add("impulses", [&](int i, int c) { return i % 997 == 13 * c ? (i & 1 ? mx : mn) : 0; });
  if (ch == 2) {
    add("mono_in_stereo", [&](int i, int) { return clampi(0.6 * full * sin(2 * M_PI * 523.25 * i / 44100), bits); });
    add("antiphase", [&](int i, int c) {
      int32_t v = clampi(0.6 * full * sin(2 * M_PI * 700 * i / 44100), bits);
      return c ? (v == mn ? mx : -v) : v;
    });
    add("independent_noise_and_tone", [&](int i, int c) {
      return c ? clampi(0.3 * full * gauss(rng) / 3, bits) : clampi(0.7 * full * sin(2 * M_PI * 60 * i / 44100), bits);
    });
  }
  return s;
}

// Header fields of a frame's first element, to report which coding paths the streams exercised.
struct Coverage { int frames = 0, verbatim = 0, partial = 0, full = 0, mixed = 0, shifted = 0; int orders[32] = {}; };
uint32_t bits_at(const std::vector<uint8_t>& p, size_t& pos, int n) {
  uint32_t v = 0;
  for (int i = 0; i < n; i++, pos++) v = v << 1 | (pos / 8 < p.size() ? (p[pos / 8] >> (7 - pos % 8)) & 1 : 0);
  return v;
}
void note(Coverage& c, const std::vector<uint8_t>& p) {
  size_t pos = 0;
  uint32_t tag = bits_at(p, pos, 3);
  pos += 16;
  bool partial = bits_at(p, pos, 1);
  uint32_t shift = bits_at(p, pos, 2);
  bool verbatim = bits_at(p, pos, 1);
  c.frames++;
  (partial ? c.partial : c.full)++;
  if (verbatim) { c.verbatim++; return; }
  if (partial) pos += 32;
  pos += 8;
  int32_t mixRes = (int8_t)bits_at(p, pos, 8);
  if (tag == 1 && mixRes) c.mixed++;
  if (shift) c.shifted++;
  pos += 11;
  c.orders[bits_at(p, pos, 5)]++;
}

const uint8_t* cookie24(const std::vector<uint8_t>& atom) { return atom.data() + atom.size() - 24; }

int fuzz_iters() {
  const char* e = getenv("ALAC_FUZZ_ITERS");
  return e ? atoi(e) : 20000;
}

}  // namespace

TEST(alac_cookie_roundtrip) {
  uint8_t c[24];
  alac_cookie(c, 352, 16, 2, 44100);
  AlacConfig k;
  CHECK(alac_parse_cookie(c, 24, k));
  CHECK_EQ(k.frameLength, 352u);
  CHECK_EQ((int)k.bitDepth, 16);
  CHECK_EQ((int)k.pb, 40);
  CHECK_EQ((int)k.mb, 10);
  CHECK_EQ((int)k.kb, 14);
  CHECK_EQ((int)k.numChannels, 2);
  CHECK_EQ((int)k.maxRun, 255);
  CHECK_EQ(k.sampleRate, 44100u);
  CHECK(!alac_parse_cookie(c, 23, k));
}

TEST(alac_unsupported_configs) {
  AlacDecoder d;
  AlacConfig k;
  uint8_t c[24];
  alac_cookie(c, 352, 32, 2, 44100);
  alac_parse_cookie(c, 24, k);
  CHECK(d.init(k) == AlacStatus::Unsupported);   // 32-bit
  alac_cookie(c, 352, 16, 3, 44100);
  alac_parse_cookie(c, 24, k);
  CHECK(d.init(k) == AlacStatus::Unsupported);   // 3 channels
  alac_cookie(c, 0, 16, 2, 44100);
  alac_parse_cookie(c, 24, k);
  CHECK(d.init(k) == AlacStatus::BadConfig);
  alac_cookie(c, 352, 16, 2, 44100);
  c[8] = 0;   // kb 0
  alac_parse_cookie(c, 24, k);
  CHECK(d.init(k) == AlacStatus::BadConfig);
  CHECK(make_alac_decoder(352, 32, 44100) == nullptr);
  std::unique_ptr<AudioDecoder> a(make_alac_decoder(352, 16, 44100));
  CHECK(a != nullptr);
  int16_t out[2 * 352];
  const uint8_t cce[] = {0x40, 0, 0, 0};   // a coupling channel element (tag 2)
  CHECK_EQ(a->decode(cce, sizeof cce, out, 352), -1);
  CHECK(a->error() && strstr(a->error(), "unsupported"));
}

// The main check: every stream encoded by libavcodec decodes bit-exact to its input, and libavcodec's own decoder
// gives the same samples.
TEST(alac_bit_exact_vs_ffmpeg_encoder) {
  Coverage cov[2];   // per bit depth
  int streams = 0, packets = 0, mismatches = 0, crossChecked = 0, crossDiff = 0;
  struct Order { int lo, hi; };
  const Order orders[] = {{-1, -1}, {1, 1}, {4, 4}, {8, 8}, {2, 16}, {30, 30}};
  for (int bits : {16, 24})
    for (int ch : {2, 1})
      for (int frameSize : {352, 4096})
        for (const Order& o : orders) {
          if (frameSize == 4096 && o.lo != -1) continue;   // orders are varied on the AirPlay frame size
          const int frames = frameSize == 352 ? 352 * 40 + 100 : 4096 * 5 + 1000;   // with a short last frame
          for (Signal& s : make_signals(frames, ch, bits, 1234u + bits + ch + frameSize + o.lo)) {
            std::vector<uint8_t> atom;
            auto pk = ff_alac_encode_stream(s.pcm.data(), frames, ch, bits, 44100, frameSize, atom, o.lo, o.hi);
            CHECK(!pk.empty() && atom.size() >= 24);
            if (pk.empty() || atom.size() < 24) continue;
            AlacConfig k;
            alac_parse_cookie(cookie24(atom), 24, k);
            CHECK(k.pb == 40 && k.mb == 10 && k.kb == 14 && k.bitDepth == bits && k.numChannels == ch);
            // On the AirPlay frame size, configure the decoder exactly as the receiver does (alac_cookie()).
            uint8_t ours[24];
            if (frameSize == 352) {
              alac_cookie(ours, 352, (uint8_t)bits, (uint8_t)ch, 44100);
              alac_parse_cookie(ours, 24, k);
            } else memcpy(ours, cookie24(atom), 24);
            AlacDecoder d;
            CHECK(d.init(k) == AlacStatus::Ok);
            std::vector<int32_t> got, buf((size_t)k.frameLength * ch), ref;
            bool cross = streams % 3 == 0;   // libavcodec cross-check on a third of the streams
            for (auto& p : pk) {
              note(cov[bits == 24], p);
              uint32_t n = 0;
              int c = 0;
              AlacStatus st = d.decode(p.data(), p.size(), buf.data(), k.frameLength, n, c);
              if (st != AlacStatus::Ok || c != ch) {
                if (mismatches++ < 5) printf("    %s %d-bit %dch fs %d order %d: %s\n", s.name, bits, ch, frameSize, o.lo, alac_status_text(st));
                break;
              }
              got.insert(got.end(), buf.begin(), buf.begin() + (size_t)n * ch);
              if (cross) {
                int rc = 0;
                int rn = ff_alac_decode_s32(ours, p.data(), p.size(), ref, rc);
                crossChecked++;
                if (rn != (int)n || rc != c || memcmp(ref.data(), buf.data(), (size_t)n * c * 4)) crossDiff++;
              }
            }
            packets += (int)pk.size();
            streams++;
            if (got != s.pcm) {
              size_t i = 0;
              while (i < got.size() && i < s.pcm.size() && got[i] == s.pcm[i]) i++;
              if (mismatches++ < 5)
                printf("    %s %d-bit %dch fs %d order %d: differs at sample %zu of %zu (got %zu)\n", s.name, bits, ch,
                       frameSize, o.lo, i, s.pcm.size(), got.size());
            }
          }
        }
  printf("    %d streams, %d packets, %d mismatching; libavcodec cross-check: %d packets, %d differ\n", streams,
         packets, mismatches, crossChecked, crossDiff);
  for (int b = 0; b < 2; b++) {
    Coverage& c = cov[b];
    std::string ords;
    for (int i = 0; i < 32; i++)
      if (c.orders[i]) ords += " " + std::to_string(i) + ":" + std::to_string(c.orders[i]);
    printf("    %d-bit frames %d: verbatim %d, has-size %d, full %d, mid/side %d, shifted %d; orders%s\n", b ? 24 : 16,
           c.frames, c.verbatim, c.partial, c.full, c.mixed, c.shifted, ords.c_str());
  }
  CHECK_EQ(mismatches, 0);
  CHECK_EQ(crossDiff, 0);
  CHECK(crossChecked > 0);
  // The streams must have reached every coding path in scope.
  CHECK(cov[0].verbatim > 0 && cov[0].partial > 0 && cov[0].full > 0 && cov[0].mixed > 0);
  CHECK(cov[1].verbatim > 0 && cov[1].mixed > 0);
}

// Low bits sent apart ("shift" / extra bits) on a 16-bit stream with a 24-bit cookie: libavcodec does not write them,
// so take a libavcodec 16-bit frame of the high bits and splice the low bytes in where the format puts them (after
// the predictor headers, interleaved, 8 bits each), with bytesShifted = 1.
TEST(alac_shifted_low_bits) {
  const int frames = 352, ch = 2;
  std::vector<int32_t> hi((size_t)frames * ch), lo(hi.size()), want(hi.size());
  std::mt19937 rng(7);
  for (int i = 0; i < frames; i++)
    for (int c = 0; c < ch; c++) {
      size_t j = (size_t)i * ch + c;
      hi[j] = clampi(20000 * sin(2 * M_PI * (300 + 100 * c) * i / 44100) * (1 + c) / 2, 16);
      lo[j] = (int32_t)(rng() & 0xFF);
      want[j] = (int32_t)((uint32_t)hi[j] << 8 | (uint32_t)lo[j]);
    }
  std::vector<uint8_t> atom;
  auto pk = ff_alac_encode_stream(hi.data(), frames, ch, 16, 44100, frames, atom, 4, 8);
  CHECK_EQ(pk.size(), (size_t)1);
  if (pk.size() != 1) return;
  const std::vector<uint8_t>& p = pk[0];
  size_t pos = 3 + 16;
  bool partial = bits_at(p, pos, 1);
  pos += 2;
  bool verbatim = bits_at(p, pos, 1);
  CHECK(!verbatim);
  if (partial) pos += 32;
  pos += 16;
  for (int c = 0; c < ch; c++) {
    pos += 11;
    pos += 16 * bits_at(p, pos, 5);
  }
  // Rebuild the bit string: everything before `pos`, the low bytes, the rest; set bytesShifted (bits 20-21) to 01.
  std::vector<int> b;
  for (size_t i = 0; i < p.size() * 8; i++) b.push_back((p[i / 8] >> (7 - i % 8)) & 1);
  std::vector<int> nb(b.begin(), b.begin() + pos);
  for (int i = 0; i < frames; i++)
    for (int c = 0; c < ch; c++)
      for (int k = 7; k >= 0; k--) nb.push_back((lo[(size_t)i * ch + c] >> k) & 1);
  nb.insert(nb.end(), b.begin() + pos, b.end());
  nb[20] = 0;
  nb[21] = 1;
  std::vector<uint8_t> q((nb.size() + 7) / 8, 0);
  for (size_t i = 0; i < nb.size(); i++) q[i / 8] |= (uint8_t)(nb[i] << (7 - i % 8));
  uint8_t ck[24];
  alac_cookie(ck, 352, 24, 2, 44100);
  AlacConfig k;
  alac_parse_cookie(ck, 24, k);
  AlacDecoder d;
  CHECK(d.init(k) == AlacStatus::Ok);
  std::vector<int32_t> out((size_t)frames * ch);
  uint32_t n = 0;
  int c = 0;
  CHECK(d.decode(q.data(), q.size(), out.data(), frames, n, c) == AlacStatus::Ok);
  CHECK_EQ(n, (uint32_t)frames);
  CHECK(out == want);
  std::vector<int32_t> ref;
  int rc = 0;
  CHECK_EQ(ff_alac_decode_s32(ck, q.data(), q.size(), ref, rc), frames);   // libavcodec reads it the same way
  CHECK(ref == want);
}

// The receiver's adapter: stereo int16, 24-bit as the top 16 bits, mono spread to both sides.
TEST(alac_audio_decoder_adapter) {
  for (int bits : {16, 24})
    for (int ch : {1, 2}) {
      std::vector<int32_t> pcm((size_t)352 * ch);
      for (int i = 0; i < 352; i++)
        for (int c = 0; c < ch; c++)
          pcm[(size_t)i * ch + c] = clampi((1 << (bits - 2)) * sin(2 * M_PI * (500 + 300 * c) * i / 44100), bits);
      std::vector<uint8_t> atom;
      auto pk = ff_alac_encode_stream(pcm.data(), 352, ch, bits, 44100, 352, atom);
      CHECK_EQ(pk.size(), (size_t)1);
      if (pk.empty()) continue;
      std::unique_ptr<AudioDecoder> a(make_alac_decoder(352, bits, 44100));
      CHECK(a != nullptr);
      int16_t out[2 * 352];
      CHECK_EQ(a->decode(pk[0].data(), pk[0].size(), out, 352), 352);
      bool ok = true;
      for (int i = 0; i < 352; i++)
        for (int c = 0; c < 2; c++)
          ok = ok && out[2 * i + c] == (int16_t)(pcm[(size_t)i * ch + (c < ch ? c : 0)] >> (bits - 16));
      CHECK(ok);
      CHECK_EQ(a->decode(pk[0].data(), pk[0].size(), out, 100), 100);   // short output buffer: cut, not overrun
    }
}

// Every proper prefix of a valid frame is refused (the end-of-frame tag sits in the last byte), and decoding resumes
// correctly afterwards.
TEST(alac_truncated_frames) {
  std::vector<int32_t> pcm((size_t)352 * 2 * 4);
  for (size_t i = 0; i < pcm.size(); i++) pcm[i] = clampi(12000 * sin(0.01 * (double)i) + (double)(i % 7), 16);
  std::vector<uint8_t> atom;
  auto pk = ff_alac_encode_stream(pcm.data(), 352 * 4, 2, 16, 44100, 352, atom);
  CHECK_EQ(pk.size(), (size_t)4);
  AlacConfig k;
  uint8_t ck[24];
  alac_cookie(ck, 352, 16, 2, 44100);
  alac_parse_cookie(ck, 24, k);
  AlacDecoder d;
  d.init(k);
  std::vector<int32_t> out(352 * 2);
  int accepted = 0;
  for (auto& p : pk)
    for (size_t len = 0; len < p.size(); len++) {
      std::vector<uint8_t> cut(p.begin(), p.begin() + len);   // exact-size heap copy: ASan sees any over-read
      uint32_t n;
      int c;
      if (d.decode(cut.data(), cut.size(), out.data(), 352, n, c) == AlacStatus::Ok) accepted++;
    }
  CHECK_EQ(accepted, 0);
  uint32_t n;
  int c;
  CHECK(d.decode(pk[1].data(), pk[1].size(), out.data(), 352, n, c) == AlacStatus::Ok);
  CHECK(std::vector<int32_t>(out.begin(), out.end()) ==
        std::vector<int32_t>(pcm.begin() + 352 * 2, pcm.begin() + 352 * 4));
}

// Random bytes, bit flips and splices of valid frames, random lengths, on every supported configuration: the decoder
// must return (any status) without crashing; under build.sh sanitize ASan/UBSan also catch any out-of-bounds access
// or undefined arithmetic.
TEST(alac_fuzz) {
  std::mt19937 rng(99);
  std::vector<std::vector<uint8_t>> seeds;
  std::vector<uint8_t> atom;
  for (int bits : {16, 24})
    for (int ch : {1, 2})
      for (Signal& s : make_signals(352 * 3, ch, bits, 5))
        for (auto& p : ff_alac_encode_stream(s.pcm.data(), 352 * 3, ch, bits, 44100, 352, atom)) seeds.push_back(p);
  AlacDecoder dec[8];   // the AirPlay configurations, then the same with random Rice tuning (pb, mb, kb)
  int i = 0;
  for (int bits : {16, 24})
    for (int ch : {1, 2}) {
      uint8_t ck[24];
      alac_cookie(ck, 352, (uint8_t)bits, (uint8_t)ch, 44100);
      AlacConfig k;
      alac_parse_cookie(ck, 24, k);
      dec[i].init(k);
      k.pb = (uint8_t)rng();
      k.mb = (uint8_t)rng();
      k.kb = (uint8_t)(1 + rng() % 255);
      dec[4 + i++].init(k);
    }
  std::vector<int32_t> out(352 * 2);
  int ok = 0, iters = fuzz_iters();
  for (int it = 0; it < iters; it++) {
    std::vector<uint8_t> p;
    switch (rng() % 4) {
      case 0: p.resize(rng() % 3000); for (auto& b : p) b = (uint8_t)rng(); break;
      case 1: {   // valid frame with bit flips
        p = seeds[rng() % seeds.size()];
        int flips = 1 + (int)(rng() % 8);
        for (int f = 0; f < flips && !p.empty(); f++) p[rng() % p.size()] ^= (uint8_t)(1u << (rng() % 8));
        break;
      }
      case 2: {   // valid frame cut or extended with garbage
        p = seeds[rng() % seeds.size()];
        size_t len = rng() % (p.size() + 64);
        size_t old = p.size();
        p.resize(len);
        for (size_t j = old; j < len; j++) p[j] = (uint8_t)rng();
        break;
      }
      default: {   // header of one frame, body of another
        const auto& a = seeds[rng() % seeds.size()];
        const auto& b = seeds[rng() % seeds.size()];
        size_t cut = a.empty() ? 0 : rng() % a.size();
        p.assign(a.begin(), a.begin() + cut);
        if (!b.empty()) p.insert(p.end(), b.begin() + rng() % b.size(), b.end());
      }
    }
    uint32_t n;
    int c;
    if (dec[rng() % 8].decode(p.data(), p.size(), out.data(), 352, n, c) == AlacStatus::Ok) {
      ok++;
      CHECK(n >= 1 && n <= 352 && c >= 1 && c <= 2);
    }
  }
  printf("    %d fuzz inputs (%zu seed frames), %d decoded as valid\n", iters, seeds.size(), ok);
}

int main() {
  int failedCases = 0;
  for (auto& c : t::cases()) {
    int before = t::failures();
    printf("  %s\n", c.name);
    c.fn();
    if (t::failures() != before) failedCases++;
  }
  printf("%zu tests, %zu passed, %d failed\n", t::cases().size(), t::cases().size() - failedCases, failedCases);
  return failedCases ? 1 : 0;
}
