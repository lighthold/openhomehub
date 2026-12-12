// Host tests of the P4 and mini speaker filters. ./build.sh runs them; ./build.sh report prints the tables.
#include "mini_voicing.h"
#include "speaker_dsp.h"
#include "tas2780_regs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <chrono>
#include <complex>
#include <random>
#include <string>
#include <vector>

using namespace spk;

static int g_fail = 0, g_checks = 0, g_cases = 0, g_caseFail = 0;
static bool g_report = false;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_fail++; printf("    FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); } } while (0)
struct Case { const char* name; void (*fn)(); };
static std::vector<Case>& cases() { static std::vector<Case> c; return c; }
struct Reg { Reg(const char* n, void (*f)()) { cases().push_back({ n, f }); } };
#define TEST(name) static void test_##name(); static Reg reg_##name(#name, test_##name); static void test_##name()

static const float FS = 48000;
static const char* BOARDS[] = { "orb", "cube" };

// A profile with its overrides, staged for an amplifier ("int": the board's own; "ext": the TAS2780 on a rail of railV).
static Profile staged(const char* board, const char* id, float vb = 0, float fb = 0, const char* amp = "int", float railV = 0) {
  Overrides o; o.vbL = vb; o.fbHz = fb;
  return with_amp(apply_overrides(*find_profile(board, id), o), *find_amp(amp), railV);
}
static Design make(const char* board, const char* id, float vb = 0, float fb = 0, const char* amp = "int", float railV = 0) {
  Design d; make_design(d, staged(board, id, vb, fb, amp, railV), FS);
  return d;
}
// Every built-in profile on the board's amplifier, and the two Music boxes on the external one at 9 V and at 5 V.
struct Variant { const char* board; const char* id; float vb, fb; const char* amp; float rail; };
static std::vector<Variant> built_in_variants() {
  std::vector<Variant> vs;
  for (const char* b : BOARDS) { vs.push_back({ b, "frs5x", 0, 0, "int", 0 }); vs.push_back({ b, "nd65", 0, 0, "int", 0 }); }
  for (const char* b : BOARDS) for (float rail : { 9.f, 5.f }) vs.push_back({ b, "nd65", 0, 0, "ext", rail });
  return vs;
}
static Design make(const Variant& v) { return make(v.board, v.id, v.vb, v.fb, v.amp, v.rail); }
static std::string label(const Variant& v) {
  char buf[64];
  if (!strcmp(v.amp, "int")) snprintf(buf, sizeof buf, "%s/%s", v.board, v.id);
  else snprintf(buf, sizeof buf, "%s/%s ext %.0f V", v.board, v.id, v.rail);
  return buf;
}
static double volts_at_full_scale(const Profile& p) { return p.vfsPeak * pow(10.0, p.dacGainDb / 20.0); }

enum Src { SPEECH, MUSIC };

TEST(mini_bf32_voicing) {
  // Measure whole cycles once the filters settle. Remove speech headroom to compare the two curves.
  for (Src src : { SPEECH, MUSIC }) {
    auto gain = [src](int hz) {
      mini::Voicing eq;
      eq.design(FS);
      double energy = 0;
      for (int i = 0; i < 14400; i++) {
        float x = sin(2 * M_PI * hz * i / FS);
        float y = src == SPEECH ? eq.speech(x) / 0.6f : eq.music(x);
        if (i >= 4800) energy += y * y;
      }
      return 10 * log10(2 * energy / 9600);
    };
    const char* path = src == SPEECH ? "speech" : "music";
    double bass = gain(100), peak = gain(440), treble = gain(8000);
    CHECK(bass < -12 && bass > -13, "mini %s at 100 Hz: %.2f dB", path, bass);
    CHECK(peak < -5 && peak > -5.3, "mini %s at 440 Hz: %.2f dB", path, peak);
    CHECK(fabs(treble - (src == SPEECH ? 6 : 0)) < 0.2, "mini %s at 8 kHz: %.2f dB", path, treble);
    if (g_report) printf("    mini %s: 100 Hz %.2f dB, 440 Hz %.2f dB, 8 kHz %.2f dB\n", path, bass, peak, treble);
  }
}

// Steady-state gain of the chain at hz (fundamental only, I/Q over whole periods), input amplitude amp. outAmp gets the
// fundamental's amplitude, outPeak the largest sample in the measured stretch (a limited sine is no longer a pure sine,
// so its fundamental can be a little above its peak).
static double chain_gain_db(const Design& d, Src src, float volDb, double hz, float amp, Mode mode = MODE_FULL,
                            double* outAmp = nullptr, double* outPeak = nullptr) {
  static Chain c;
  c.apply(d); c.reset(); c.set_mode(mode); c.set_volume_db(volDb);
  const int B = 960;
  float in[B], out[B];
  int settle = (int)(FS * (hz < 100 ? 1.5 : 0.6));
  int periods = (int)ceil(0.3 * hz);
  int meas = (int)lround(periods * FS / hz);
  double I = 0, Q = 0, peak = 0;
  long n = 0, total = settle + meas + d.latency;
  while (n < total) {
    int k = (int)std::min<long>(B, total - n);
    for (int i = 0; i < k; i++) in[i] = (float)(amp * sin(2 * M_PI * hz * (n + i) / FS));
    c.process(src == SPEECH ? in : nullptr, src == MUSIC ? in : nullptr, out, k);
    for (int i = 0; i < k; i++) {
      long t = n + i - settle - d.latency;   // compare with the input that came out (any phase is fine for |.|)
      if (t >= 0 && t < meas) {
        double ph = 2 * M_PI * hz * (n + i) / FS; I += out[i] * cos(ph); Q += out[i] * sin(ph);
        peak = std::max(peak, (double)fabsf(out[i]));
      }
    }
    n += k;
  }
  double a = 2 * sqrt(I * I + Q * Q) / meas;
  if (outAmp) *outAmp = a;
  if (outPeak) *outPeak = peak;
  return 20 * log10(a / amp + 1e-30);
}

static bool stable(const Biquad& b) { return fabsf(b.a2) < 1 && fabsf(b.a1) < 1 + b.a2; }

// The chain's output for n samples of a music-path input, as the speaker gets it (full-scale units).
template <class Gen> static std::vector<float> chain_out(const Design& d, float volDb, long n, Gen gen, Mode mode = MODE_FULL) {
  static Chain c;
  c.apply(d); c.reset(); c.set_mode(mode); c.set_volume_db(volDb);
  std::vector<float> in(960), out(n);
  for (long k = 0; k < n; k += 960) {
    int m = (int)std::min<long>(960, n - k);
    for (int i = 0; i < m; i++) in[i] = gen(k + i);
    c.process(nullptr, in.data(), &out[k], m);
  }
  return out;
}
// How far a box moves for that output: the box's own displacement filters (excursion_model, the same digital model
// the limiter runs, checked against the analog model below) over y, peaks from sample `from` on. The filters start
// `warm` samples before it, so they have settled.
struct Travel { double drv = 0, pr = 0; };
static Travel travel(const Profile& p, const BoxTol& t, const std::vector<float>& y, long from, long warm = 24000) {
  ExModel e; excursion_model(e, p, t, FS);
  Travel r;
  for (long i = std::max(0L, from - warm); i < (long)y.size(); i++) {
    float w = e.pole.run(y[i]);
    double xd = fabs(e.drvK * e.drv.run(w)), xp = fabs(e.prK * e.pr.run(w));
    if (i >= from) { r.drv = std::max(r.drv, xd); r.pr = std::max(r.pr, xp); }
  }
  return r;
}
// A full-scale sine (amplitude amp) through the chain: settled output, with the measured stretch starting at `from`.
static std::vector<float> sine_out(const Design& d, float volDb, double hz, float amp, long* from) {
  long settle = (long)(FS * (hz < 100 ? 1.5 : 0.6)), meas = (long)(FS * std::max(0.25, 4 / hz));
  *from = settle + d.latency;
  return chain_out(d, volDb, *from + meas, [&](long n) { return (float)(amp * sin(2 * M_PI * hz * n / FS)); });
}
static std::vector<double> sine_grid(double lo, double hi, double perOctave) {
  std::vector<double> f;
  for (double x = lo; x <= hi * 1.0001; x *= pow(2, 1 / perOctave)) f.push_back(x);
  return f;
}
// Every rail the staging can be at: amp_rail_step() in audio.cpp rounds the reading to 0.5 V and treats everything
// above the nominal 9 V as 9 V; readings below 2.5 V are not taken as a rail at all.
static std::vector<float> staged_rails() { std::vector<float> r; for (float v = 2.5f; v <= 9.01f; v += 0.5f) r.push_back(v); return r; }
static std::vector<BoxTol> tolerance_boxes() { int n; const BoxTol* t = tolerance_set(&n); return std::vector<BoxTol>(t, t + n); }

// ---------------------------------------------------------------------------------------------------------------
TEST(rbj_biquads_match_the_cookbook) {
  // analytic checks of the designs, then the Direct Form I run against the analytic response
  Biquad pk = design({ BAND_PEAK, 1000, 1.0f, 6 }, FS);
  CHECK(fabs(pk.mag_db(1000, FS) - 6) < 0.01, "peak at f0 %.3f dB", pk.mag_db(1000, FS));
  Biquad ls = design({ BAND_LOWSHELF, 200, 0.7071f, 6 }, FS);
  CHECK(fabs(ls.mag_db(5, FS) - 6) < 0.05 && fabs(ls.mag_db(10000, FS)) < 0.05 && fabs(ls.mag_db(200, FS) - 3) < 0.05,
        "low shelf %.2f/%.2f/%.2f", ls.mag_db(5, FS), ls.mag_db(200, FS), ls.mag_db(10000, FS));
  Biquad hs = design({ BAND_HIGHSHELF, 3000, 0.7071f, -4 }, FS);
  CHECK(fabs(hs.mag_db(20000, FS) + 4) < 0.1 && fabs(hs.mag_db(20, FS)) < 0.02, "high shelf");
  Biquad hp = design({ BAND_HIGHPASS, 100, 0.7071f, 0 }, FS);
  CHECK(fabs(hp.mag_db(100, FS) + 3.0103) < 0.01, "HP -3 dB point %.3f", hp.mag_db(100, FS));
  Biquad ap = design({ BAND_ALLPASS, 150, 0.7071f, 0 }, FS);
  CHECK(fabs(ap.mag_db(40, FS)) < 1e-3 && fabs(ap.mag_db(4000, FS)) < 1e-3, "allpass flat");
  // DF1 in float vs analytic, down to 20 Hz (the low-frequency precision this design relies on)
  Biquad hp20 = design({ BAND_HIGHPASS, 40, 1.3066f, 0 }, FS);
  for (double f : { 20.0, 40.0, 80.0, 1000.0 }) {
    Biquad b = hp20;
    double I = 0, Q = 0; int settle = 48000, meas = (int)lround(ceil(0.5 * f) * FS / f);
    for (int n = 0; n < settle + meas; n++) {
      float y = b.run((float)sin(2 * M_PI * f * n / FS));
      if (n >= settle) { I += y * cos(2 * M_PI * f * n / FS); Q += y * sin(2 * M_PI * f * n / FS); }
    }
    double got = 20 * log10(2 * sqrt(I * I + Q * Q) / meas), want = hp20.mag_db(f, FS);
    CHECK(fabs(got - want) < 0.05, "DF1 run at %.0f Hz: %.3f vs %.3f dB", f, got, want);
  }
}

TEST(linkwitz_riley_split_sums_to_allpass) {
  Design d = make("orb", "nd65");
  // low + high = allpass: the dynamic bass gain at 1 changes nothing but phase
  for (double f : { 30.0, 100.0, 150.0, 220.0, 1000.0, 8000.0 }) {
    std::complex<double> z1 = std::polar(1.0, -2 * M_PI * f / FS), z2 = z1 * z1;
    auto H = [&](const Biquad& b) { return ((double)b.b0 + (double)b.b1 * z1 + (double)b.b2 * z2) / (1.0 + (double)b.a1 * z1 + (double)b.a2 * z2); };
    std::complex<double> lo = H(d.xoLp) * H(d.xoLp), ap = H(d.xoAp), hi = ap - lo;
    CHECK(fabs(std::abs(lo + hi) - 1) < 1e-5, "sum at %.0f", f);
    if (fabs(f - 150) < 1) CHECK(fabs(20 * log10(std::abs(lo)) + 6.02) < 0.05 && fabs(20 * log10(std::abs(hi)) + 6.02) < 0.05, "-6 dB at crossover");
  }
}

TEST(excursion_filters_follow_the_analog_model) {
  std::vector<Variant> vs = built_in_variants();
  vs.push_back({ "orb", "nd65", 0.6f, 60, "int", 0 }); vs.push_back({ "orb", "nd65", 0.6f, 75, "int", 0 });
  vs.push_back({ "cube", "nd65", 2.0f, 55, "int", 0 }); vs.push_back({ "cube", "nd65", 0.4f, 70, "int", 0 });
  vs.push_back({ "orb", "nd65", 0, 80, "ext", 9 }); vs.push_back({ "cube", "nd65", 0, 78, "ext", 9 });
  std::vector<BoxTol> tols = tolerance_boxes();
  for (const Variant& v : vs) {
    Design d = make(v);
    double vfs = volts_at_full_scale(d.prof);
    double worst = 0, worstP = 0;
    int nModels = 0;
    // the bank the limiter runs and every box of the tolerance set the tests measure with
    for (size_t k = 0; k < tols.size() + d.exN; k++) {
      ExModel e; BoxTol t;
      if (k < (size_t)d.exN) { e = d.ex[k]; t = d.exTol[k]; }
      else { t = tols[k - d.exN]; excursion_model(e, d.prof, t, FS); }
      nModels++;
      for (double f = 20; f <= 2000; f *= 1.06) {
        std::complex<double> z1 = std::polar(1.0, -2 * M_PI * f / FS), z2 = z1 * z1;
        auto H = [&](const Biquad& b) { return ((double)b.b0 + (double)b.b1 * z1 + (double)b.b2 * z2) / (1.0 + (double)b.a1 * z1 + (double)b.a2 * z2); };
        ModelPoint m = model_at(d.prof, f, t);
        double xd = std::abs(H(e.pole) * H(e.drv)) * e.drvK, want = m.xdMmPerV * vfs;
        worst = std::max(worst, fabs(20 * log10(xd / want)));
        if (d.hasPr) {
          double xp = std::abs(H(e.pole) * H(e.pr)) * e.prK, wantP = m.xpMmPerV * vfs;
          if (wantP > 1e-3 * want) worstP = std::max(worstP, fabs(20 * log10(xp / wantP)));
        }
      }
      CHECK(stable(e.pole) && stable(e.drv) && stable(e.pr), "%s: excursion filters stable", label(v).c_str());
    }
    CHECK(worst < 0.2 && worstP < 0.2, "%s vb %.2f fb %.0f: driver %.3f dB, radiator %.3f dB off", label(v).c_str(), v.vb, v.fb, worst, worstP);
    if (g_report) printf("    %s vb %.2f l fb %.1f Hz: %d excursion models (bank %d) within %.3f dB (driver), %.3f dB (radiator)\n",
                         label(v).c_str(), d.prof.vbL, d.prof.fbHz, nModels, d.exN, worst, worstP);
  }
}

TEST(box_eq_fit_flattens_the_predicted_response) {
  struct V { const char* board; const char* id; float vb, fb; };
  std::vector<V> vs;
  for (const char* b : BOARDS) { vs.push_back({ b, "frs5x", 0, 0 }); vs.push_back({ b, "nd65", 0, 0 }); }
  for (float fb : { 55.f, 60.f, 65.f, 70.f, 75.f }) for (float vb : { 0.6f, 1.0f, 1.5f }) vs.push_back({ "orb", "nd65", vb, fb });
  for (const V& v : vs) {
    auto t0 = std::chrono::steady_clock::now();
    Design d = make(v.board, v.id, v.vb, v.fb);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const Profile& p = d.prof;
    double worst = 0, maxEq = -99;
    for (double f = 20; f <= 20000; f *= 1.05) {
      double eq = d.musicBq[0].mag_db(f, FS) + d.musicBq[1].mag_db(f, FS);
      maxEq = std::max(maxEq, eq);
      if (f < 1.25 * p.targetHz || f > 2000) continue;
      double tot = model_at(p, f).splDb + eq;
      for (int k = 0; k < d.hpN; k++) tot += d.hpBq[k].mag_db(f, FS);
      double target = -10 * log10(1 + pow(p.targetHz / f, 8));
      worst = std::max(worst, fabs(tot - target));
    }
    CHECK(worst < 2.0, "%s/%s vb %.2f fb %.0f: %.2f dB from target above 1.25 x %.0f Hz", v.board, v.id, p.vbL, p.fbHz, worst, p.targetHz);
    CHECK(maxEq <= p.maxBoostDb + 0.3, "EQ boost %.2f dB > %.1f", maxEq, p.maxBoostDb);
    CHECK(stable(d.musicBq[0]) && stable(d.musicBq[1]), "fitted EQ stable");
    if (g_report)
      printf("    %-4s %-5s Vb %.2f l fb %4.1f Hz (PR %+.1f g each): hp %3.0f Hz target %3.0f Hz | %s %5.1f Hz Q %.2f %+5.1f dB, PK %5.1f Hz Q %.2f %+5.1f dB | "
             "rms %.2f dB, worst %.2f dB, fit %.1f ms\n", v.board, v.id, p.vbL, p.fbHz, fabs(pr_added_mass_g(p)) < 0.05 ? 0.0 : pr_added_mass_g(p), p.hpHz, p.targetHz,
             d.musicEq[0].type == BAND_LOWSHELF ? "LS" : "PK", d.musicEq[0].hz, d.musicEq[0].q, d.musicEq[0].db, d.musicEq[1].hz, d.musicEq[1].q, d.musicEq[1].db, d.fitErrDb, worst, ms);
  }
}

static const double RESP_F[] = { 30, 40, 50, 60, 70, 80, 100, 125, 150, 200, 300, 500, 1000, 2000, 4000, 8000, 12000 };

TEST(preset_responses_at_several_volumes) {
  // small signal (limiters idle): response relative to 1 kHz, music and speech, volume levels 1, 4, 7, 10
  const int levels[] = { 0, 3, 6, 9 };
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" }) {
    Design d = make(b, id);
    const Profile& p = d.prof;
    for (Src src : { MUSIC, SPEECH }) {
      double bass1 = 0, bass10 = 0;
      for (int li : levels) {
        float vol = VOLUME_DB[li];
        float amp = 0.01f;   // -40 dBFS: far from every limit even with the EQ boost at full volume
        double ref = chain_gain_db(d, src, vol, 1000, amp);
        std::string row;
        char buf[32];
        double lowRel = 0;
        for (double f : RESP_F) {
          double g = chain_gain_db(d, src, vol, f, amp) - ref;
          snprintf(buf, sizeof buf, "%6.1f", g); row += buf;
          if (fabs(f - 1.5 * p.targetHz) < 0.2 * p.targetHz || (f == 100 && src == SPEECH)) lowRel = g;
          CHECK(std::isfinite(g), "finite");
        }
        // overall gain at 1 kHz must equal volume + source gain (+ shelves at 1 kHz)
        if (li == 0) bass1 = chain_gain_db(d, src, vol, p.loudHz, amp) - ref;
        if (li == 9) bass10 = chain_gain_db(d, src, vol, p.loudHz, amp) - ref;
        if (g_report) printf("    %-4s %-5s %-6s level %2d (%+3.0f dB): %s\n", b, id, src == MUSIC ? "music" : "speech", li + 1, vol, row.c_str());
        (void)lowRel;
      }
      if (src == MUSIC) {
        CHECK(bass1 - bass10 > 0.75 * p.loudMaxDb && bass1 - bass10 < p.loudMaxDb + 0.5, "%s/%s loudness: bass at level 1 only %.1f dB above level 10", b, id, bass1 - bass10);
      } else {
        CHECK(fabs(bass1 - bass10) < 0.2, "%s/%s speech has no loudness (%.2f)", b, id, bass1 - bass10);
      }
    }
    if (g_report) {
      std::string hdr; char buf[32];
      for (double f : RESP_F) { snprintf(buf, sizeof buf, "%6.0f", f); hdr += buf; }
      printf("    %-35s %s  (Hz)\n", "", hdr.c_str());
    }
    // speech is cut well below the music response at 50 Hz (clarity, and no bass from the voice at all)
    double sp50 = chain_gain_db(d, SPEECH, -12, 50, 0.01f) - chain_gain_db(d, SPEECH, -12, 1000, 0.01f);
    double mu50 = chain_gain_db(d, MUSIC, -12, 50, 0.01f) - chain_gain_db(d, MUSIC, -12, 1000, 0.01f);
    CHECK(sp50 < mu50 - 6 || sp50 < -30, "%s/%s speech at 50 Hz %.1f dB, music %.1f dB", b, id, sp50, mu50);
    // the protective high-pass: well down half an octave below its corner
    double sub = chain_gain_db(d, MUSIC, -40, 0.6 * p.hpHz, 0.01f) - chain_gain_db(d, MUSIC, -40, 1000, 0.01f);
    CHECK(sub < -12, "%s/%s at 0.6 x hp (%.0f Hz): %.1f dB", b, id, 0.6 * p.hpHz, sub);
  }
}

// The limiter's own target: xmaxUse of Xmax for every model in its bank, and so for the nominal box, measured with the
// same digital models. It holds within TARGET_TOL (measured: under 0.1 %; the radiators' high-band share comes from the
// nominal model alone, and the hold keeps the gain flat on a steady tone).
static const double TARGET_TOL = 0.01;

TEST(excursion_limiter_keeps_the_cone_within_xmax_at_full_volume) {
  // the nominal box of every built-in profile, of some re-tuned boxes, on both amplifiers: full-scale sines 20-1000 Hz
  // (past every crossover, so the high band is covered too) at level 10
  std::vector<Variant> vs = built_in_variants();
  for (const char* amp : { "int", "ext" }) {
    float rail = !strcmp(amp, "ext") ? 9.f : 0.f;
    vs.push_back({ "orb", "nd65", 0.6f, 60, amp, rail }); vs.push_back({ "orb", "nd65", 0.6f, 75, amp, rail });
    vs.push_back({ "cube", "nd65", 2.0f, 55, amp, rail });
  }
  for (const Variant& v : vs) {
    Design d = make(v);
    const Profile& p = d.prof;
    double vfs = volts_at_full_scale(p);
    double worstD = 0, worstP = 0, bankD = 0, bankP = 0, worstDNoLim = 0, worstA = 0, fD = 0, fP = 0;
    for (double f : sine_grid(20, 1000, 9)) {
      long from;
      std::vector<float> y = sine_out(d, 0, f, 1.0f, &from);
      Travel t = travel(p, BoxTol(), y, from);
      if (t.drv > worstD) { worstD = t.drv; fD = f; }
      if (t.pr > worstP) { worstP = t.pr; fP = f; }
      for (int k = 0; k < d.exN; k++) { Travel b = travel(p, d.exTol[k], y, from); bankD = std::max(bankD, b.drv); bankP = std::max(bankP, b.pr); }
      for (long i = from; i < (long)y.size(); i++) worstA = std::max(worstA, (double)fabsf(y[i]));
      double gs = chain_gain_db(d, MUSIC, -40, f, 0.01f) + 40;   // what the same EQ would do without the limiter
      worstDNoLim = std::max(worstDNoLim, pow(10, gs / 20) * vfs * model_at(p, f).xdMmPerV);
    }
    double xmaxD = p.drv->xmax * 1e3, xmaxP = p.pr ? p.pr->xmax * 1e3 : 1e9;
    std::string l = label(v);
    CHECK(worstD <= xmaxD, "%s vb %.2f fb %.1f: driver %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), p.vbL, p.fbHz, worstD, fD, xmaxD);
    CHECK(p.drv->xlim >= p.drv->xmax && worstD <= p.drv->xlim * 1e3, "%s: driver %.2f mm > mechanical limit %.1f", l.c_str(), worstD, p.drv->xlim * 1e3);
    CHECK(worstP <= xmaxP, "%s: radiator %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), worstP, fP, xmaxP);
    CHECK(bankD <= d.xLimD * (1 + TARGET_TOL) && bankP <= d.xLimP * (1 + TARGET_TOL), "%s vb %.2f fb %.1f: the limiter's models reach %.3f / %.3f mm, "
          "its target is %.3f / %.3f", l.c_str(), p.vbL, p.fbHz, bankD, bankP, d.xLimD, d.xLimP);
    CHECK(worstA <= d.ceiling * 1.0001, "%s: a sample of %.4f above the ceiling %.4f", l.c_str(), worstA, d.ceiling);
    if (g_report)
      printf("    %-17s Vb %.2f fb %4.1f: full-scale sine 20-1000 Hz at level 10 -> driver max %.2f mm (%.0f Hz, Xmax %.1f; %.2f mm without the "
             "limiter; mechanical limit %.1f), radiator max %.2f mm (%.0f Hz); the limiter's %d model(s): %.2f / %.2f mm (target %.2f / %.2f)\n",
             l.c_str(), p.vbL, p.fbHz, worstD, fD, xmaxD, worstDNoLim, p.drv->xlim * 1e3, worstP, fP, d.exN, bankD, d.hasPr ? bankP : 0.0, d.xLimD,
             d.hasPr ? d.xLimP : 0.0);
  }
}

// The Music boxes on both amplifiers: the board's, and the external one at every rail the staging can be at.
struct AmpCfg { const char* amp; float rail; };
static std::vector<AmpCfg> music_amps(bool everyRail) {
  std::vector<AmpCfg> c = { { "int", 0 } };
  if (everyRail) for (float r : staged_rails()) c.push_back({ "ext", r });
  else for (float r : { 9.f, 7.f, 5.f, 3.f }) c.push_back({ "ext", r });
  return c;
}
static std::string amp_label(const AmpCfg& a) {
  char b[32];
  if (!strcmp(a.amp, "int")) snprintf(b, sizeof b, "board amp"); else snprintf(b, sizeof b, "ext %.1f V", a.rail);
  return b;
}
// The worst any box of the tolerance set does for one output, and which box and frequency that was.
struct Worst { double drv = 0, pr = 0; int boxD = 0, boxP = 0; double fD = 0, fP = 0; };
static void worst_over_boxes(Worst& w, const Profile& p, const std::vector<BoxTol>& tols, const std::vector<float>& y, long from, double f,
                             std::vector<Travel>* perBox = nullptr) {
  for (size_t k = 0; k < tols.size(); k++) {
    Travel t = travel(p, tols[k], y, from, 12000);
    if (t.drv > w.drv) { w.drv = t.drv; w.boxD = (int)k; w.fD = f; }
    if (t.pr > w.pr) { w.pr = t.pr; w.boxP = (int)k; w.fP = f; }
    if (perBox) { (*perBox)[k].drv = std::max((*perBox)[k].drv, t.drv); (*perBox)[k].pr = std::max((*perBox)[k].pr, t.pr); }
  }
}

TEST(excursion_over_the_tolerance_set) {
  // Safety without measuring anything. The chain is designed for the nominal box (the built-in tuning); the box it
  // drives is any of the 33 of the tolerance set (tolerance_set(): radiators +-10 %, suspensions +-20 %, air +-0.05 l,
  // each alone and every pair). Full-scale sines from 20 to 400 Hz on a 1/12-octave grid at level 10, on the board's
  // amplifier and on the external one at every rail the staging can be at: driver at or below Xmax, radiators at or
  // below theirs. At nominal tuning the limiter also holds its own target, and with the external amplifier at 9 V it
  // reaches it (the bank is not more cautious than it has to be).
  std::vector<BoxTol> tols = tolerance_boxes();
  for (const char* b : BOARDS) for (const AmpCfg& a : music_amps(true)) {
    Design d = make(b, "nd65", 0, 0, a.amp, a.rail);
    const Profile& p = d.prof;
    Worst w; double bankD = 0, bankP = 0;
    std::vector<Travel> perBox(tols.size());
    for (double f : sine_grid(20, 400, 12)) {
      long from;
      std::vector<float> y = sine_out(d, 0, f, 1.0f, &from);
      worst_over_boxes(w, p, tols, y, from, f, &perBox);
      for (int k = 0; k < d.exN; k++) { Travel t = travel(p, d.exTol[k], y, from, 12000); bankD = std::max(bankD, t.drv); bankP = std::max(bankP, t.pr); }
    }
    std::string l = std::string(b) + " " + amp_label(a);
    CHECK(w.drv <= p.drv->xmax * 1e3, "%s, %s: driver %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), tolerance_name(w.boxD), w.drv, w.fD, p.drv->xmax * 1e3);
    CHECK(w.pr <= p.pr->xmax * 1e3, "%s, %s: radiators %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), tolerance_name(w.boxP), w.pr, w.fP, p.pr->xmax * 1e3);
    CHECK(bankD <= d.xLimD * (1 + TARGET_TOL) && bankP <= d.xLimP * (1 + TARGET_TOL) && perBox[0].drv <= d.xLimD * (1 + TARGET_TOL),
          "%s: nominal box %.3f mm, the limiter's models %.3f / %.3f mm, target %.3f / %.3f", l.c_str(), perBox[0].drv, bankD, bankP, d.xLimD, d.xLimP);
    if (!strcmp(a.amp, "ext") && a.rail == 9) CHECK(bankD >= d.xLimD * (1 - 1.5 * TARGET_TOL), "%s: the limiter stops at %.3f mm, its target is %.3f", l.c_str(), bankD, d.xLimD);
    if (g_report) {
      printf("    %-4s nd65 %-10s: limiter bank", b, amp_label(a).c_str());
      for (int k = 0; k < d.exN; k++) printf(" [%s]", tolerance_name(d.exIdx[k]));
      printf(" (design estimate %.0f %% of Xmax) -> nominal %.2f mm, bank %.2f mm; worst of %zu boxes: driver %.2f mm (%s, %.0f Hz), radiators %.2f mm (%s)\n",
             d.exWorst * 100, perBox[0].drv, bankD, tols.size(), w.drv, tolerance_name(w.boxD), w.fD, w.pr, tolerance_name(w.boxP));
      if (!strcmp(a.amp, "int") || a.rail == 9) {
        for (size_t k = 0; k < 9; k++)
          printf("        %-28s box at %5.1f Hz (set %.1f): driver %.2f mm, radiators %.2f mm\n", tolerance_name((int)k), box_tuning_hz(p, tols[k]), p.fbHz,
                 perBox[k].drv, perBox[k].pr);
        int wk = 9; for (size_t k = 9; k < tols.size(); k++) if (perBox[k].drv > perBox[wk].drv) wk = (int)k;
        printf("        worst pair: %s, box at %.1f Hz: driver %.2f mm, radiators %.2f mm\n", tolerance_name(wk), box_tuning_hz(p, tols[wk]),
               perBox[wk].drv, perBox[wk].pr);
      }
    }
  }
}

static BoxTol compose(BoxTol a, const BoxTol& b) {
  a.prMass *= b.prMass; a.prStiff *= b.prStiff; a.drvStiff *= b.drvStiff; a.dVbL += b.dVbL;
  return a;
}
// The one change to the sheet box that tunes it to fb by one cause: 0 lighter radiators, 1 stiffer radiator suspensions,
// 2 less air. Bisection on box_tuning_hz (monotonic in each).
static BoxTol cause_for(const Profile& sheet, int cause, double fb) {
  double lo = cause == 2 ? -0.5 * sheet.vbL : 0.2, hi = cause == 2 ? 0 : cause == 1 ? 8 : 1;
  auto mk = [&](double x) { BoxTol t; if (cause == 0) t.prMass = (float)x; else if (cause == 1) t.prStiff = (float)x; else t.dVbL = (float)x; return t; };
  for (int it = 0; it < 60; it++) {
    double mid = (lo + hi) / 2, f = box_tuning_hz(sheet, mk(mid));
    bool belowMid = cause == 1 ? f < fb : f > fb;   // the answer lies above mid
    if (belowMid) lo = mid; else hi = mid;
  }
  return mk((lo + hi) / 2);
}
static const char* CAUSE[] = { "lighter radiators", "stiffer radiator suspensions", "less air" };

TEST(spk_fb_above_the_bare_tuning) {
  // SPK FB above what the bare radiators give in the box (no added mass can be taken off) is modelled, not clamped:
  // the model takes the radiators' suspensions as stiffer than the sheet's (pr_stiffness_factor), so its tuning and
  // its excursion follow the measured fb. A real box tuned that high got there by lighter radiators, stiffer
  // suspensions or less air; for each cause, combined with every box of the tolerance set (99 boxes), the chain
  // designed from the measured fb keeps the driver and the radiators within Xmax, on the board's amplifier and on the
  // external one at 9 V. Above max_tuning_hz() (PR_STIFF_MAX) the firmware refuses the setting.
  std::vector<BoxTol> tols = tolerance_boxes();
  for (const char* b : BOARDS) {
    Profile sheet = staged(b, "nd65");
    double bare = bare_tuning_hz(sheet), top = max_tuning_hz(sheet);
    CHECK(bare >= sheet.fbHz - 0.05 && top > bare + 5, "%s: bare tuning %.1f Hz, highest accepted %.1f Hz, built-in %.1f Hz", b, bare, top, sheet.fbHz);
    CHECK(tuning_supported(staged(b, "nd65", 0, (float)top * 0.999f)) && !tuning_supported(staged(b, "nd65", 0, (float)top * 1.01f)),
          "%s: the refusal starts at %.1f Hz", b, top);
    CHECK(fabs(pr_stiffness_factor(staged(b, "nd65", 0, (float)bare * 0.99f)) - 1) < 1e-9, "%s: below the bare tuning the sheet's suspensions", b);
    CHECK(fabs(pr_stiffness_factor(staged(b, "nd65", 0, (float)top)) - PR_STIFF_MAX) < 1e-3, "%s: stiffness factor at the top", b);
    if (g_report) printf("    %-4s nd65: bare radiators tune the box to %.1f Hz (built-in %.1f Hz); SPK FB takes up to %.1f Hz (suspensions x %.1f)\n",
                         b, bare, sheet.fbHz, top, PR_STIFF_MAX);
    struct Run { double fb; const char* amp; float rail; };
    for (const Run& r : { Run{ (bare + top) / 2, "ext", 9.f }, Run{ top * 0.999, "ext", 9.f }, Run{ top * 0.999, "int", 0.f } }) {
      Design d = make(b, "nd65", 0, (float)r.fb, r.amp, r.rail);
      // the model follows the setting: its tuning is the measured one, the excursion minimum sits there
      double fMin = 0, xMin = 1e9;
      for (double f = 30; f < 160; f += 0.05) { double x = model_at(d.prof, f).xdMmPerV; if (x < xMin) { xMin = x; fMin = f; } }
      CHECK(fabs(box_tuning_hz(d.prof) - r.fb) < 0.01 && fabs(fMin - r.fb) < 0.05 * r.fb,
            "%s SPK FB %.1f: model tuned to %.2f Hz, excursion minimum at %.1f Hz", b, r.fb, box_tuning_hz(d.prof), fMin);
      Profile real = staged(b, "nd65", 0, 0, r.amp, r.rail);   // the sheet box the real one deviates from
      std::vector<BoxTol> boxes;
      for (int c = 0; c < 3; c++) {
        BoxTol cause = cause_for(real, c, r.fb);
        CHECK(fabs(box_tuning_hz(real, cause) - r.fb) < 0.01, "%s: %s tunes to %.2f Hz", b, CAUSE[c], box_tuning_hz(real, cause));
        for (const BoxTol& t : tols) boxes.push_back(compose(cause, t));
      }
      Worst w;
      for (double f : sine_grid(20, 400, 12)) {
        long from;
        std::vector<float> y = sine_out(d, 0, f, 1.0f, &from);
        worst_over_boxes(w, real, boxes, y, from, f);
      }
      char l[96];
      snprintf(l, sizeof l, "%s SPK FB %.1f %s", b, r.fb, !strcmp(r.amp, "int") ? "board amp" : "ext 9 V");
      int nT = (int)tols.size();
      CHECK(w.drv <= real.drv->xmax * 1e3, "%s, %s + %s: driver %.2f mm at %.0f Hz", l, CAUSE[w.boxD / nT], tolerance_name(w.boxD % nT), w.drv, w.fD);
      CHECK(w.pr <= real.pr->xmax * 1e3, "%s, %s + %s: radiators %.2f mm at %.0f Hz", l, CAUSE[w.boxP / nT], tolerance_name(w.boxP % nT), w.pr, w.fP);
      if (g_report)
        printf("        %-28s (suspensions x %.2f): worst of %zu boxes driver %.2f mm (%s, %s, %.0f Hz), radiators %.2f mm\n", l,
               pr_stiffness_factor(d.prof), boxes.size(), w.drv, CAUSE[w.boxD / nT], tolerance_name(w.boxD % nT), w.fD, w.pr);
    }
  }
}

TEST(tas2780_registers_match_the_datasheet) {
  using namespace tas2780;
  // CHNL_0 AMP_LEVEL, SLOSE75B 8.9.9, 48 ksps column: 00h 11.0 dBV ... 14h 21.0 dBV in 0.5 dB, 15h-1Fh reserved
  for (int c = 0; c <= 0x14; c++) {
    double dbv = 11.0 + 0.5 * c;
    CHECK(amp_level_dbv(c) == (float)dbv && amp_level_code((float)dbv) == c, "AMP_LEVEL %02Xh is %.1f dBV", c, dbv);
  }
  for (float x : { 10.5f, 21.5f, 15.25f, 25.0f }) CHECK(amp_level_code(x) == -1, "%.2f dBV is not in the table", x);
  CHECK(chnl0(CDS_PVDD_ONLY, amp_level_code(15.5f)) == 0x92, "15.5 dBV, PVDD only: 92h");
  CHECK(chnl0(CDS_PVDD_ONLY, amp_level_code(21.0f)) == 0xA8, "21 dBV, PVDD only: A8h (TI's PWR_MODE0 script, Pimoroni)");
  CHECK(chnl0(CDS_Y_BRIDGE_HIGH, amp_level_code(21.0f)) == 0x28, "reset value 28h: 21 dBV, Y-bridge");
  // the value written is the one the chain is staged for
  int chnl = -1, init0 = -1, dcblk0 = -1;
  for (const RegWrite& w : AFTER_RESET) {
    if (w.page == 0 && w.reg == REG_CHNL_0) chnl = w.value;
    if (w.page == 1 && w.reg == P1_INIT_0) init0 = w.value;
    if (w.page == 0 && w.reg == REG_DC_BLK0) dcblk0 = w.value;
  }
  CHECK(chnl == chnl0(CDS_PVDD_ONLY, amp_level_code(AMP_LEVEL_DBV)), "CHNL_0 written as %02Xh", chnl);
  float written = full_scale_volts_peak(amp_level_dbv((chnl >> 1) & 0x1F));
  CHECK(fabsf(find_amp("ext")->vfsPeak - written) < 1e-4f, "ext amp staged for %.3f V peak, the register gives %.3f V", find_amp("ext")->vfsPeak, written);
  CHECK(((chnl >> 6) & 3) == CDS_PVDD_ONLY, "Class-D on PVDD only");
  CHECK(init0 == 0xC8, "INIT_0 %02Xh: C8h goes with PVDD only (PWR_MODE0, 10.2)", init0);
  CHECK(dcblk0 >= 0 && (dcblk0 & 0x80), "DC_BLK0 %02Xh: VBAT1S_MODE set (VBAT1S from PVDD)", dcblk0);
  // every page-0 set-up write is checked (but INT_CLK_CFG's self-clearing bit), with the value written
  for (const RegWrite& w : AFTER_RESET) {
    if (w.page != 0 || w.reg == REG_INT_CLK_CFG) continue;
    bool found = false;
    for (const RegCheck& c : CONFIG_CHECK)
      if (c.reg == w.reg) { found = true; CHECK((w.value & c.mask) == c.value, "check of %02Xh expects %02Xh, %02Xh is written", w.reg, c.value, w.value); }
    CHECK(found, "page-0 register %02Xh is written but not checked", w.reg);
  }
  // a register reset cannot pass the check: the gain and supply registers differ from their reset values
  for (uint8_t r : { (uint8_t)REG_CHNL_0, (uint8_t)REG_DC_BLK0, (uint8_t)REG_MODE_CTRL })
    for (const RegCheck& c : CONFIG_CHECK) if (c.reg == r) CHECK((c.reset & c.mask) != c.value, "%02Xh at reset (%02Xh) fails the check", r, c.reset);
  // the identification registers are never written, so they keep their reset values whatever state the chip is in
  for (const RegSig& g : SIGNATURE_P0) {
    for (const RegWrite& w : BEFORE_RESET) CHECK(!(w.page == 0 && w.reg == g.reg), "signature %02Xh written", g.reg);
    for (const RegWrite& w : AFTER_RESET) CHECK(!(w.page == 0 && w.reg == g.reg), "signature %02Xh written", g.reg);
  }
  for (const RegSig& g : SIGNATURE_P1)
    for (const RegWrite& w : AFTER_RESET) CHECK(!(w.page == 1 && w.reg == g.reg), "page-1 signature %02Xh written", g.reg);
  bool i0 = false, i3 = false;
  for (uint8_t v : P1_INIT_0_SEEN) i0 |= v == init0;
  for (const RegWrite& w : AFTER_RESET) if (w.page == 0xFD && w.reg == PFD_INIT_3) for (uint8_t v : PFD_INIT_3_SEEN) i3 |= v == w.value;
  CHECK(i0 && i3, "probe() accepts the page-1 and page-FD values the set-up leaves");
}

TEST(excursion_at_every_volume) {
  // Levels 1 to 9 (level 10 above): the loudness band adds bass as the volume comes down, so the lower levels are
  // checked too, for every box of the tolerance set. 1/6-octave grid, 20-400 Hz.
  std::vector<BoxTol> tols = tolerance_boxes();
  for (const char* b : BOARDS) for (const AmpCfg& a : music_amps(false)) {
    Design d = make(b, "nd65", 0, 0, a.amp, a.rail);
    const Profile& p = d.prof;
    double worstLevel = 0; int atLevel = 0;
    for (int li = 0; li < 9; li++) {
      Worst w;
      for (double f : sine_grid(20, 400, 6)) {
        long from;
        std::vector<float> y = sine_out(d, VOLUME_DB[li], f, 1.0f, &from);
        worst_over_boxes(w, p, tols, y, from, f);
      }
      CHECK(w.drv <= p.drv->xmax * 1e3 && w.pr <= p.pr->xmax * 1e3, "%s %s level %d, %s: driver %.2f mm at %.0f Hz, radiators %.2f mm", b,
            amp_label(a).c_str(), li + 1, tolerance_name(w.boxD), w.drv, w.fD, w.pr);
      if (w.drv > worstLevel) { worstLevel = w.drv; atLevel = li + 1; }
    }
    if (g_report) printf("    %-4s nd65 %-10s: levels 1-9, worst box of the set: driver %.2f mm (level %d)\n", b, amp_label(a).c_str(), worstLevel, atLevel);
  }
}

TEST(two_tone_bass_stays_within_xmax) {
  // 45 + 70 Hz at -3 dBFS each (a kick under a bass line), every level, every box of the tolerance set, both amplifiers
  // at every rail: the travel of each box's model over the last second (the two tones beat at 25 Hz)
  std::vector<BoxTol> tols = tolerance_boxes();
  for (const char* b : BOARDS) for (const AmpCfg& a : music_amps(true)) {
    Design d = make(b, "nd65", 0, 0, a.amp, a.rail);
    const Profile& p = d.prof;
    Worst top, all; int allLevel = 0;
    for (int li = 0; li < 10; li++) {
      long n = (long)(FS * 3), from = (long)(FS * 2);
      std::vector<float> y = chain_out(d, VOLUME_DB[li], n, [](long k) { return (float)(0.7 * sin(2 * M_PI * 45 * k / FS) + 0.7 * sin(2 * M_PI * 70 * k / FS)); });
      Worst w;
      worst_over_boxes(w, p, tols, y, from, 0);
      CHECK(w.drv <= p.drv->xmax * 1e3 && w.pr <= p.pr->xmax * 1e3, "%s %s level %d two-tone, %s: driver %.2f mm, radiators %.2f mm", b,
            amp_label(a).c_str(), li + 1, tolerance_name(w.boxD), w.drv, w.pr);
      if (li == 9) { top = w; Travel t = travel(p, BoxTol(), y, from); top.fD = t.drv; top.fP = t.pr; }
      if (w.drv > all.drv) { all = w; allLevel = li + 1; }
    }
    if (g_report && (!strcmp(a.amp, "int") || a.rail == 9 || a.rail == 5))
      printf("    %-4s nd65 %-10s two-tone 45+70 Hz: level 10 nominal box driver %.2f mm, radiators %.2f mm; worst box of the set %.2f / %.2f mm; "
             "any level %.2f mm (level %d)\n", b, amp_label(a).c_str(), top.fD, top.fP, top.drv, top.pr, all.drv, allLevel);
  }
}

TEST(peak_limiter_never_exceeds_the_ceiling) {
  std::mt19937 rng(1);
  std::normal_distribution<float> gauss(0, 1);
  for (const Variant& v : built_in_variants()) {
    Design d = make(v);
    static Chain c; c.apply(d); c.reset(); c.set_volume_db(0);
    float sp[960], mu[960], out[960];
    double peak = 0; long over = 0;
    for (int blk = 0; blk < 50 * 10; blk++) {      // 10 s: loud noise, bursts, clicks, full-scale square waves
      for (int i = 0; i < 960; i++) {
        long n = (long)blk * 960 + i;
        mu[i] = 0.5f * gauss(rng) + ((n / 4800) % 3 == 0 ? (((n / 50) & 1) ? 1.f : -1.f) : 0.f);
        sp[i] = (n % 9600 == 0) ? 1.f : 0.3f * sinf(2 * (float)M_PI * 3000 * n / FS);
        if (mu[i] > 1) mu[i] = 1; if (mu[i] < -1) mu[i] = -1;
      }
      c.process(sp, mu, out, 960);
      for (int i = 0; i < 960; i++) { peak = std::max(peak, (double)fabsf(out[i])); if (fabsf(out[i]) > d.ceiling * 1.0001f) over++; }
    }
    CHECK(over == 0, "%s: %ld samples above the ceiling %.3f (peak %.4f)", label(v).c_str(), over, d.ceiling, peak);
    if (g_report) printf("    %s: 10 s of clipped noise + square bursts + clicks at level 10 -> peak %.4f (ceiling %.4f = %.1f dBFS = %.2f V)\n",
                         label(v).c_str(), peak, d.ceiling, d.prof.ceilingDb, d.ceiling * volts_at_full_scale(d.prof));
  }
}

TEST(lookahead_gain_is_never_late) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> u(0, 1);
  // the four window lengths without hold, and the bass limiter's window with its 50 ms hold
  struct WH { int W, hold; };
  for (WH wh : { WH{ 2, 0 }, WH{ 17, 0 }, WH{ LA_PEAK + 1, 0 }, WH{ LA_BASS + 1, 0 }, WH{ LA_BASS + 1, 50 } }) {
    int W = wh.W;
    LookaheadGain g; g.init(W, 0.001f, wh.hold);
    std::vector<float> req(200000), out(200000);
    for (size_t i = 0; i < req.size(); i++) req[i] = u(rng) < 0.01f ? 0.05f + 0.9f * u(rng) : 1.f;
    long bad = 0;
    for (size_t i = 0; i < req.size(); i++) {
      out[i] = g.push(req[i]);
      if (i + 1 >= (size_t)W && out[i] > req[i - (W - 1)] + 1e-6f) bad++;
      if (out[i] > 1 || out[i] <= 0) bad++;
    }
    CHECK(bad == 0, "W %d hold %d ms: %ld late or out-of-range gains", W, wh.hold, bad);
  }
}

TEST(no_nan_no_subnormals_and_silence_decays_to_zero) {
  for (const Variant& v : built_in_variants()) for (Mode md : { MODE_FULL, MODE_FLAT, MODE_RAW }) {
    Design d = make(v);
    static Chain c; c.apply(d); c.reset(); c.set_mode(md); c.set_volume_db(0);
    float sp[960], mu[960], out[960];
    long bad = 0, sub = 0, nonzeroTail = 0;
    std::mt19937 rng(3);
    std::uniform_int_distribution<int> s16(-32768, 32767);
    for (int blk = 0; blk < 50 * 30; blk++) {        // 5 s of extreme int16 noise, then 25 s of digital silence
      bool loud = blk < 250;
      for (int i = 0; i < 960; i++) { sp[i] = loud ? s16(rng) / 32768.f : 0; mu[i] = loud ? s16(rng) / 32768.f : 0; }
      c.process(sp, mu, out, 960);
      for (int i = 0; i < 960; i++) {
        if (!std::isfinite(out[i])) bad++;
        if (std::fpclassify(out[i]) == FP_SUBNORMAL) sub++;
        if (blk > 50 * 25 && out[i] != 0) nonzeroTail++;
      }
    }
    CHECK(bad == 0 && sub == 0, "%s mode %d: %ld non-finite, %ld subnormal", label(v).c_str(), (int)md, bad, sub);
    CHECK(nonzeroTail == 0, "%s mode %d: %ld non-zero samples 20 s into silence", label(v).c_str(), (int)md, nonzeroTail);
  }
}

TEST(designs_are_stable_over_the_tuning_range) {
  long n = 0, bad = 0;
  std::mt19937 rng(11);
  std::uniform_real_distribution<float> u(0, 1);
  for (const Variant& v : built_in_variants())
    for (float fb = 40; fb <= 100; fb += 5) for (float vb : { 0.1f, 0.3f, 0.6f, 1.f, 2.f, 4.f }) {
      Overrides o; o.vbL = vb; o.fbHz = fb;
      for (int k = 0; k < 6; k++) {   // random PEQ bands as someone tuning by hand might set them
        o.peqSet[k] = true;
        o.peq[k] = { (BandType)(1 + (int)(u(rng) * 6) % 6), 20 * powf(1000, u(rng)), 0.2f + 8 * u(rng), -15 + 30 * u(rng) };
      }
      Profile p = with_amp(apply_overrides(*find_profile(v.board, v.id), o), *find_amp(v.amp), v.rail);
      Design d; make_design(d, p, FS);
      std::vector<const Biquad*> all = { &d.musicBq[0], &d.musicBq[1], &d.hpBq[0], &d.hpBq[1], &d.xoLp, &d.xoAp, &d.loudBp,
                                         &d.speechBq[0], &d.speechBq[1], &d.speechBq[2], &d.peqBq[0], &d.peqBq[1], &d.peqBq[2], &d.peqBq[3], &d.peqBq[4], &d.peqBq[5] };
      for (int k = 0; k < d.exN; k++) {
        const ExModel& e = d.ex[k];
        all.push_back(&e.pole); all.push_back(&e.drv); all.push_back(&e.pr);
        if (!std::isfinite(e.drvK) || !std::isfinite(e.prK) || e.drvK <= 0) bad++;
      }
      if (!d.valid || d.exN < 1) bad++;
      for (const Biquad* q : all) { n++; if (!stable(*q) || !std::isfinite(q->b0)) bad++; }
    }
  CHECK(bad == 0, "%ld of %ld sections unstable or not finite", bad, n);
  if (g_report) printf("    %ld sections checked (fb 40-100 Hz, Vb 0.1-4 l, random PEQ, both amplifiers): all poles inside the unit circle\n", n);
}

TEST(latency_is_constant_and_known) {
  for (Mode md : { MODE_FULL, MODE_FLAT, MODE_RAW }) {
    Design d = make("orb", "frs5x");
    static Chain c; c.apply(d); c.reset(); c.set_mode(md); c.set_volume_db(-20);
    std::vector<float> in(9600, 0), out(9600);
    in[100] = 1;
    for (int n = 0; n < 9600; n += 960) c.process(nullptr, &in[n], &out[n], 960);
    int first = -1;
    for (int i = 0; i < 9600; i++) if (fabsf(out[i]) > 1e-6f) { first = i; break; }
    CHECK(first == 100 + d.latency, "mode %d: first output at %d, want %d", (int)md, first, 100 + d.latency);
  }
}

TEST(volume_steps_glide_without_zipper) {
  Design d = make("orb", "nd65");
  static Chain c; c.apply(d); c.reset(); c.set_volume_db(VOLUME_DB[0]);
  std::vector<float> in(48000), out(48000);
  for (int n = 0; n < 48000; n++) in[n] = 0.2f * sinf(2 * (float)M_PI * 1000 * n / FS);
  double maxJump = 0; float prevEnv = 0;
  for (int n = 0; n < 48000; n += 480) {
    if (n == 9600) c.set_volume_db(VOLUME_DB[9]);   // level 1 -> 10 in one go
    c.process(&in[n], nullptr, &out[n], 480);
    float env = 0;
    for (int i = 0; i < 480; i++) env = std::max(env, fabsf(out[n + i]));
    if (n > 9600 && prevEnv > 0) maxJump = std::max(maxJump, (double)env / prevEnv);
    prevEnv = env;
  }
  CHECK(maxJump < 3.0, "envelope jumped x%.2f in one 10 ms block (50 dB step should glide over ~50 ms)", maxJump);
}

TEST(cpu_cost_per_block) {
  // 60 s of speech + music through the full chain in 20 ms blocks (the play task's block), wall time per sample
  for (const char* id : { "frs5x", "nd65", "nd65 ext" }) {
    Design d = strcmp(id, "nd65 ext") ? make("orb", id) : make("orb", "nd65", 0, 0, "ext", 9);
    static Chain c; c.apply(d); c.reset(); c.set_volume_db(0);
    float sp[960], mu[960], out[960];
    for (int i = 0; i < 960; i++) { sp[i] = 0.3f * sinf(i * 0.05f); mu[i] = 0.8f * sinf(i * 0.011f) + 0.2f * sinf(i * 0.3f); }
    const int blocks = 50 * 60;
    auto t0 = std::chrono::steady_clock::now();
    double sink = 0;
    for (int b = 0; b < blocks; b++) { c.process(sp, mu, out, 960); sink += out[b % 960]; }
    double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (blocks * 960.0);
    printf("    %s: %.1f ns per sample on this host (%.2f %% of one core at 48 kHz; %.1f us per 20 ms block)%s\n", id, ns,
           ns * 48000 / 1e7, ns * 960 / 1000, sink == 12345 ? "!" : "");
    int ex = d.exN * (d.hasPr ? 5 : 4) + (d.hasPr ? 1 : 0);   // the bank on both bands (no radiator model on the high band)
    int bq = d.speechN + 2 + d.peqN + d.hpN + 3 + ex;
    printf("    %s: %d biquad sections per sample with speech and music both playing (%d of them the excursion models)\n", id, bq, ex);
  }
}

// ---------------------------------------------------------------------------------------------------------------
// The Music boxes: radiators, amplifier staging, and what each build can put out.
static double ceiling_volts(const Profile& p) { return volts_at_full_scale(p) * pow(10.0, p.ceilingDb / 20.0); }

TEST(radiators_match_the_spec_sheet_and_tune_without_added_mass) {
  struct Box { const char* board; float vb, fb; } boxes[] = { { "orb", 0.59f, 73.5f }, { "cube", 0.70f, 69.3f } };
  for (const Box& bx : boxes) {
    const Profile* p = find_profile(bx.board, "nd65");
    CHECK(p && p->pr && p->prCount == 2, "%s nd65 has two radiators", bx.board);
    if (!p || !p->pr) continue;
    const Radiator& r = *p->pr;
    // Dayton Audio DMA58-PR, spec sheet 295-593
    CHECK(!strcmp(r.name, "Dayton Audio DMA58-PR"), "radiator is %s", r.name);
    CHECK(fabs(r.mmp * 1e3 - 6.7) < 1e-3 && fabs(r.fs - 39.8) < 1e-3 && fabs(r.qms - 3.93) < 1e-3, "Mms %.2f g, Fs %.1f Hz, Qms %.2f",
          r.mmp * 1e3, r.fs, r.qms);
    CHECK(fabs(r.sd * 1e4 - 14.5) < 1e-3 && fabs(r.xmax * 1e3 - 7) < 1e-3, "Sd %.2f cm2, Xmax %.1f mm", r.sd * 1e4, r.xmax * 1e3);
    // the sheet's derived values follow from those: Cms 2.4 mm/N, Rms 0.43 kg/s, Vd 10.2 cm3, Vas 0.71 l
    double w = 2 * M_PI * r.fs, cms = 1 / (w * w * r.mmp), rms = w * r.mmp / r.qms;
    double vas = 1.204 * 343.0 * 343.0 * r.sd * r.sd * cms;
    CHECK(fabs(cms * 1e3 - 2.4) < 0.05 && fabs(rms - 0.43) < 0.01, "Cms %.2f mm/N, Rms %.3f kg/s", cms * 1e3, rms);
    CHECK(fabs(r.sd * r.xmax * 1e6 - 10.2) < 0.1 && fabs(vas * 1e3 - 0.71) < 0.01, "Vd %.2f cm3, Vas %.3f l", r.sd * r.xmax * 1e6, vas * 1e3);
    // box and tuning: nothing is added to the radiators
    CHECK(fabs(p->vbL - bx.vb) < 1e-4 && fabs(p->fbHz - bx.fb) < 1e-3, "%s: %.2f l, %.1f Hz", bx.board, p->vbL, p->fbHz);
    double added = pr_added_mass_g(*p);
    CHECK(fabs(added) < 0.1, "%s: %.3f g added per radiator, want 0", bx.board, added);
    // the same tuning worked out here from the sheet's numbers: two radiators' suspensions plus the box's air spring
    double sp = 2 * r.sd, k = 2 / cms + 1.204 * 343.0 * 343.0 / (p->vbL * 1e-3) * sp * sp;
    double fbBare = sqrt(k / (2 * r.mmp)) / (2 * M_PI);
    CHECK(fabs(fbBare - p->fbHz) < 0.05, "%s: bare radiators tune to %.2f Hz, profile says %.1f", bx.board, fbBare, p->fbHz);
    // and the model agrees: the driver moves least where the radiators carry the output
    double fMin = 0, xMin = 1e9;
    for (double f = bx.fb - 15; f <= bx.fb + 15; f += 0.05) { double x = model_at(*p, f).xdMmPerV; if (x < xMin) { xMin = x; fMin = f; } }
    CHECK(fabs(fMin - p->fbHz) < 1.0, "%s: driver excursion minimum at %.2f Hz", bx.board, fMin);
    // the limiter's targets: 90 % of 3.5 mm and of 7 mm
    Design d = make(bx.board, "nd65");
    CHECK(fabs(d.xLimD - 3.15) < 1e-3 && fabs(d.xLimP - 6.3) < 1e-3, "%s: limits %.2f / %.2f mm", bx.board, d.xLimD, d.xLimP);
    CHECK(fabs(d.prof.hpHz - 0.8 * bx.fb) < 1e-3 && fabs(d.prof.targetHz - 0.9 * bx.fb) < 1e-3, "high-pass and target follow fb");
    if (g_report)
      printf("    %-4s nd65: %.2f l, 2x %s (Mms %.1f g, Fs %.1f Hz, Sd %.1f cm2, Xmax %.0f mm): bare tuning %.2f Hz, profile %.1f Hz, "
             "%+.3f g added each; high-pass %.1f Hz, EQ target %.1f Hz; limiter %.2f mm driver, %.2f mm radiators\n", bx.board, p->vbL, r.name,
             r.mmp * 1e3, r.fs, r.sd * 1e4, r.xmax * 1e3, fbBare, p->fbHz, added, d.prof.hpHz, d.prof.targetHz, d.xLimD, d.xLimP);
  }
}

TEST(amplifier_staging_in_volts) {
  const Amp* in = find_amp("int"); const Amp* ex = find_amp("ext");
  CHECK(in && ex && !find_amp("other"), "amplifiers int and ext");
  if (!in || !ex) return;
  // the board's amplifier: the table's numbers, bit for bit, whatever rail is passed
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" }) for (float rail : { 0.f, 3.f, 5.f, 9.f, 20.f }) {
    const Profile& base = *find_profile(b, id);
    Profile s = with_amp(base, *in, rail);
    CHECK(s.vfsPeak == base.vfsPeak && s.dacGainDb == base.dacGainDb && s.ceilingDb == base.ceilingDb &&
          s.musicGainDb == base.musicGainDb && s.speechGainDb == base.speechGainDb, "%s/%s int at %.0f V changed the profile", b, id, rail);
    CHECK(fabs(s.vfsPeak - 4.07) < 0.005 && s.ceilingDb == -1, "%s/%s int: %.3f V, %.2f dBFS", b, id, s.vfsPeak, s.ceilingDb);
  }
  { Overrides o; o.dacGainDb = -6;                      // the DAC volume stays in the board amplifier's path
    Profile s = with_amp(apply_overrides(*find_profile("orb", "nd65"), o), *in, 0);
    CHECK(s.dacGainDb == -6 && fabs(volts_at_full_scale(s) - 4.07 * pow(10, -6 / 20.0)) < 0.005, "int with DAC -6 dB: %.3f V", volts_at_full_scale(s)); }
  for (const char* b : BOARDS) {
    const Profile& base = *find_profile(b, "nd65");
    // external amplifier at 9 V: 15.5 dBV = 5.957 Vrms = 8.42 V peak at full scale, the -1 dBFS ceiling stands
    Profile s9 = with_amp(base, *ex, 9);
    CHECK(fabs(s9.vfsPeak - 8.42) < 0.005 && s9.dacGainDb == 0, "%s ext: %.3f V at full scale, DAC %.1f dB", b, s9.vfsPeak, s9.dacGainDb);
    CHECK(fabs(s9.vfsPeak / sqrt(2.0) - pow(10, 15.5 / 20)) < 0.002, "%s ext: %.4f Vrms is not 15.5 dBV", b, s9.vfsPeak / sqrt(2.0));
    CHECK(s9.ceilingDb == base.ceilingDb && fabs(ceiling_volts(s9) - 7.51) < 0.005, "%s ext 9 V: ceiling %.3f V (%.2f dBFS)", b, ceiling_volts(s9), s9.ceilingDb);
    CHECK(s9.musicGainDb == base.musicGainDb && s9.speechGainDb == base.speechGainDb, "%s ext 9 V: gains unchanged", b);
    CHECK(ceiling_volts(s9) <= 0.845 * 9, "%s ext 9 V: the rail passes %.2f V", b, 0.845 * 9);
    // the DAC volume is not in this path: an override changes nothing
    { Overrides o; o.dacGainDb = 6;
      Profile s = with_amp(apply_overrides(base, o), *ex, 9);
      CHECK(s.dacGainDb == 0 && s.vfsPeak == s9.vfsPeak && s.ceilingDb == s9.ceilingDb, "%s ext ignores the DAC volume", b); }
    // no reading (0): the nominal 9 V; above 9 V: nothing changes, the gain is fixed in volts
    for (float rail : { 0.f, 9.5f, 12.f, 15.f, 20.f }) {
      Profile s = with_amp(base, *ex, rail);
      CHECK(s.vfsPeak == s9.vfsPeak && s.dacGainDb == s9.dacGainDb && s.ceilingDb == s9.ceilingDb && s.musicGainDb == s9.musicGainDb &&
            s.speechGainDb == s9.speechGainDb, "%s ext at %.1f V differs from 9 V", b, rail);
    }
    // 5 V: the rail sets the ceiling, and the gains come down by the same number of dB
    Profile s5 = with_amp(base, *ex, 5);
    double cut = base.ceilingDb - s5.ceilingDb;
    CHECK(ceiling_volts(s5) <= 0.845 * 5 + 1e-4 && ceiling_volts(s5) > 0.845 * 5 - 0.005, "%s ext 5 V: ceiling %.3f V, rail passes %.3f", b, ceiling_volts(s5), 0.845 * 5);
    CHECK(fabs(s5.ceilingDb + 6.0) < 0.05 && fabs(cut - 20 * log10(7.51 / 4.225)) < 0.02, "%s ext 5 V: %.2f dBFS, cut %.2f dB", b, s5.ceilingDb, cut);
    CHECK(fabs((base.musicGainDb - s5.musicGainDb) - cut) < 1e-4 && fabs((base.speechGainDb - s5.speechGainDb) - cut) < 1e-4,
          "%s ext 5 V: gains lowered by %.2f / %.2f dB, ceiling by %.2f", b, base.musicGainDb - s5.musicGainDb, base.speechGainDb - s5.speechGainDb, cut);
    CHECK(s5.vfsPeak == s9.vfsPeak, "%s ext 5 V: full scale stays %.2f V (the gain is fixed)", b, s5.vfsPeak);
    // from 3 V up: never above what the rail passes, and never louder on a weaker rail
    double prevV = 0, prevG = -1e9;
    for (float rail = 3; rail <= 12.01f; rail += 0.5f) {
      Profile s = with_amp(base, *ex, rail);
      CHECK(ceiling_volts(s) <= 0.845 * rail + 1e-4, "%s ext %.1f V: ceiling %.3f V", b, rail, ceiling_volts(s));
      CHECK(ceiling_volts(s) >= prevV - 1e-6 && s.musicGainDb >= prevG - 1e-6, "%s ext %.1f V: not monotonic", b, rail);
      CHECK(fabs((s.ceilingDb - s.musicGainDb) - (base.ceilingDb - base.musicGainDb)) < 1e-4, "%s ext %.1f V: ceiling and gain move together", b, rail);
      prevV = ceiling_volts(s); prevG = s.musicGainDb;
    }
    // the design takes the staged numbers over
    Design d5 = make(b, "nd65", 0, 0, "ext", 5);
    CHECK(fabs(d5.ceiling * volts_at_full_scale(d5.prof) - ceiling_volts(s5)) < 1e-3 && fabs(20 * log10(d5.musicGain) - s5.musicGainDb) < 1e-3,
          "%s ext 5 V design: ceiling %.3f V, music %.2f dB", b, d5.ceiling * volts_at_full_scale(d5.prof), 20 * log10(d5.musicGain));
    if (g_report)
      for (float rail : { 9.f, 8.f, 7.f, 6.f, 5.f, 4.f }) {
        Profile s = with_amp(base, *ex, rail);
        printf("    %-4s nd65 ext, rail %4.1f V: full scale %.2f V peak, ceiling %6.2f dBFS = %.2f V peak (%.2f W sine into %.1f ohm), music %+.2f dB, "
               "speech %+.2f dB\n", b, rail, volts_at_full_scale(s), s.ceilingDb, ceiling_volts(s), ceiling_volts(s) * ceiling_volts(s) / 2 / s.drv->re,
               s.drv->re, s.musicGainDb, s.speechGainDb);
      }
  }
  // absolute level: the ND65-4 at 2.83 V in its passband, and 6 dB per doubling of the voltage
  const Driver& nd = *find_profile("orb", "nd65")->drv;
  CHECK(fabs(passband_spl_db(nd, 2.83) - 82.2) < 0.1, "ND65-4 at 2.83 V: %.2f dB SPL", passband_spl_db(nd, 2.83));
  CHECK(fabs(passband_spl_db(nd, 5.66) - passband_spl_db(nd, 2.83) - 6.02) < 0.01, "6 dB per doubling");
}

TEST(ceiling_power_stays_within_the_driver_rating) {
  CHECK(find_profile("orb", "nd65")->drv->pRms == 15 && find_profile("orb", "frs5x")->drv->pRms == 5, "rated power: ND65-4 15 W, FRS 5 X 5 W");
  double worst = 0;
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" }) for (const char* amp : { "int", "ext" })
    for (float rail : { 0.f, 3.f, 4.f, 5.f, 6.f, 7.5f, 9.f, 12.f, 15.f, 20.f }) for (float dac : { -1000.f, -6.f, 6.f, 12.f }) {
      Overrides o; o.dacGainDb = dac;
      Profile s = with_amp(apply_overrides(*find_profile(b, id), o), *find_amp(amp), rail);
      double v = ceiling_volts(s), w = v * v / 2 / s.drv->re;
      worst = std::max(worst, w / s.drv->pRms);
      CHECK(w <= s.drv->pRms * 1.0001, "%s/%s %s at %.1f V, DAC %+.0f dB: %.2f W of sine at the ceiling, rated %.0f W", b, id, amp, rail, dac, w, s.drv->pRms);
      if (g_report && dac < -100 && (rail == 5 || rail == 9) && (rail == 9 || !strcmp(amp, "ext")))
        printf("    %-4s %-5s %s%s: ceiling %.2f V peak = %.2f W of sine into %.1f ohm (rated %.0f W)\n", b, id, amp,
               !strcmp(amp, "ext") ? (rail == 9 ? " 9 V" : " 5 V") : "", v, w, s.drv->re, s.drv->pRms);
    }
  // where the rating does bind (the FRS 5 X behind a DAC volume of +12 dB), the ceiling comes down to it and the gains stay
  Overrides o; o.dacGainDb = 12;
  const Profile& base = *find_profile("orb", "frs5x");
  Profile s = with_amp(apply_overrides(base, o), *find_amp("int"), 0);
  double v = ceiling_volts(s);
  CHECK(fabs(v * v / 2 / s.drv->re - 5) < 0.01 && s.musicGainDb == base.musicGainDb && s.speechGainDb == base.speechGainDb,
        "FRS 5 X at +12 dB: %.2f W at the ceiling", v * v / 2 / s.drv->re);
  if (g_report) printf("    highest sine power at any ceiling: %.0f %% of the driver's rating\n", worst * 100);
}

// What a build can put out as a sine, from the model alone: the highest level that stays within the amplifier's ceiling
// and keeps every model in the excursion limiter's bank within xmaxUse (90 %) of the driver's and the radiators' Xmax
// (on the board's amplifier the bank is the nominal box alone).
struct Cap { double spl, vpk; const char* binds; };
static Cap capability(const Design& d, double hz) {
  const Profile& p = d.prof;
  ModelPoint m = model_at(p, hz);
  double xd = 0, xp = 0;
  for (int k = 0; k < d.exN; k++) { ModelPoint b = model_at(p, hz, d.exTol[k]); xd = std::max(xd, b.xdMmPerV); xp = std::max(xp, b.xpMmPerV); }
  double vAmp = ceiling_volts(p);
  double vDrv = p.xmaxUse * p.drv->xmax * 1e3 / xd;
  double vPr = p.pr ? p.xmaxUse * p.pr->xmax * 1e3 / xp : 1e30;
  Cap c = { 0, vAmp, "amp" };
  if (vDrv < c.vpk) { c.vpk = vDrv; c.binds = "driver"; }
  if (vPr < c.vpk) { c.vpk = vPr; c.binds = "radiator"; }
  c.spl = passband_spl_db(*p.drv, c.vpk / sqrt(2.0)) + m.splDb;
  return c;
}
// The build before this change, for the "before" column: two Dayton ND65-PR (spec sheet 290-205: Mms 3.2 g, Fs 73 Hz,
// Qms 2.69, Sd 15.6 cm2, 5 mm), each with 5.3 g added, tuned to 74 Hz (orb) and 70 Hz (cube), on the board's amplifier.
static const Radiator OLD_ND65_PR = { "Dayton Audio ND65-PR", 3.2e-3f, 73.f, 2.69f, 15.6e-4f, 5.0e-3f };
static Profile old_build(const char* board) {
  Profile p = *find_profile(board, "nd65");
  p.pr = &OLD_ND65_PR;
  p.fbHz = !strcmp(board, "orb") ? 74.f : 70.f;
  return with_amp(p, *find_amp("int"), 0);
}
static const double OUT_F[] = { 50, 60, 70, 80, 100, 150, 200, 500, 1000 };

TEST(capability_of_each_build_from_the_model) {
  for (const char* b : BOARDS) {
    struct Cfg { const char* name; Profile p; Design d; } cfg[] = {
      { "old build, board amp", old_build(b), {} },
      { "new, board amp", staged(b, "nd65"), {} },
      { "new, ext 9 V", staged(b, "nd65", 0, 0, "ext", 9), {} },
      { "new, ext 5 V", staged(b, "nd65", 0, 0, "ext", 5), {} },
    };
    for (Cfg& c : cfg) { make_design(c.d, c.p, FS); c.p = c.d.prof; }
    CHECK(fabs(pr_added_mass_g(cfg[0].p) - 5.3) < 0.1, "%s old build: %.2f g added per radiator", b, pr_added_mass_g(cfg[0].p));
    // mid-band: the amplifier binds, so the difference between builds is the difference in volts
    Cap o = capability(cfg[0].d, 1000), n = capability(cfg[1].d, 1000), e9 = capability(cfg[2].d, 1000), e5 = capability(cfg[3].d, 1000);
    CHECK(!strcmp(o.binds, "amp") && !strcmp(n.binds, "amp") && !strcmp(e9.binds, "amp") && !strcmp(e5.binds, "amp"), "%s: the amplifier binds at 1 kHz", b);
    CHECK(fabs(n.spl - o.spl) < 0.05, "%s 1 kHz: new %.2f, old %.2f dB", b, n.spl, o.spl);
    CHECK(fabs((e9.spl - n.spl) - 20 * log10(7.51 / 3.63)) < 0.05, "%s 1 kHz: ext 9 V is %.2f dB above the board amp", b, e9.spl - n.spl);
    CHECK(fabs((e5.spl - n.spl) - 20 * log10(4.225 / 3.63)) < 0.05, "%s 1 kHz: ext 5 V is %.2f dB above the board amp", b, e5.spl - n.spl);
    CHECK(fabs(n.spl - (passband_spl_db(*cfg[1].p.drv, 3.63 / sqrt(2.0)) + model_at(cfg[1].p, 1000).splDb)) < 0.05, "%s 1 kHz level from 3.63 V", b);
    for (const Cfg& c : cfg) for (double f : OUT_F) {
      Cap k = capability(c.d, f);
      ModelPoint m = model_at(c.p, f);
      CHECK(k.vpk <= ceiling_volts(c.p) * 1.000001 && k.vpk * m.xdMmPerV <= 0.9 * c.p.drv->xmax * 1e3 * 1.000001 &&
            k.vpk * m.xpMmPerV <= 0.9 * c.p.pr->xmax * 1e3 * 1.000001, "%s %s at %.0f Hz: beyond a limit", b, c.name, f);
    }
    // more voltage never lowers what the box can do, at any frequency
    for (double f : OUT_F) CHECK(capability(cfg[2].d, f).spl >= capability(cfg[1].d, f).spl - 1e-9 &&
                                 capability(cfg[2].d, f).spl >= capability(cfg[3].d, f).spl - 1e-9, "%s %.0f Hz: ext 9 V below another build (%.2f, %.2f, %.2f)", b, f,
                                 capability(cfg[2].d, f).spl, capability(cfg[1].d, f).spl, capability(cfg[3].d, f).spl);
    if (g_report) {
      printf("    %s nd65: highest sine level within the amplifier's ceiling and 90 %% of the driver's and the radiators' Xmax for every model\n"
             "    of the excursion limiter's bank\n"
             "    (lumped model, dB SPL at 1 m in a half space, and which limit binds)\n    %8s", b, "Hz");
      for (const Cfg& c : cfg) printf(" | %-22s", c.name);
      printf("\n");
      auto row = [&](double f, bool own) {
        if (own) printf("    %8s", "own fb"); else printf("    %8.0f", f);
        for (const Cfg& c : cfg) { Cap k = capability(c.d, own ? c.p.fbHz : f); printf(" | %5.1f %-8s %5.2f V", k.spl, k.binds, k.vpk); }
        printf("\n");
      };
      for (double f : OUT_F) row(f, false);
      row(0, true);
      printf("    own fb = each box's tuning: %.1f Hz for the old build, %.1f Hz for the new one. Ceilings: %.2f / %.2f / %.2f / %.2f V peak\n",
             cfg[0].p.fbHz, cfg[1].p.fbHz, ceiling_volts(cfg[0].p), ceiling_volts(cfg[1].p), ceiling_volts(cfg[2].p), ceiling_volts(cfg[3].p));
    }
  }
}

TEST(chain_output_for_a_full_scale_sine_at_level_10) {
  // the running chain (music path, voicing and both limiters) against the model's limits
  for (const char* b : BOARDS) {
    struct Cfg { const char* name; const char* amp; float rail; } cfg[] = { { "board amp", "int", 0 }, { "ext 9 V", "ext", 9 }, { "ext 5 V", "ext", 5 } };
    std::vector<double> fs(std::begin(OUT_F), std::end(OUT_F));
    fs.push_back(find_profile(b, "nd65")->fbHz);
    std::vector<std::string> rows(fs.size());
    for (const Cfg& c : cfg) {
      Design d = make(b, "nd65", 0, 0, c.amp, c.rail);
      const Profile& p = d.prof;
      double vfs = volts_at_full_scale(p);
      for (size_t i = 0; i < fs.size(); i++) {
        // the fundamental carries the level and the excursion; the largest sample is what the amplifier has to deliver
        double a, pk;
        chain_gain_db(d, MUSIC, 0, fs[i], 1.0f, MODE_FULL, &a, &pk);
        ModelPoint m = model_at(p, fs[i]);
        double vpk = pk * vfs, spl = passband_spl_db(*p.drv, a * vfs / sqrt(2.0)) + m.splDb, xd = a * vfs * m.xdMmPerV, xp = a * vfs * m.xpMmPerV;
        CHECK(vpk <= ceiling_volts(p) * 1.0001, "%s %s %.1f Hz: %.3f V above the ceiling %.3f V", b, c.name, fs[i], vpk, ceiling_volts(p));
        CHECK(xd <= p.drv->xmax * 1e3 && xp <= p.pr->xmax * 1e3, "%s %s %.1f Hz: driver %.2f mm, radiators %.2f mm", b, c.name, fs[i], xd, xp);
        // a sine cannot be louder than the model allows with the whole Xmax (the limiter aims at 90 % of it) and the
        // ceiling as its fundamental's amplitude plus the 4/pi a flat-topped wave can gain over its peak
        static Design full; full = d; full.prof.xmaxUse = 1;
        CHECK(spl <= capability(full, fs[i]).spl + 20 * log10(4 / M_PI), "%s %s %.1f Hz: chain %.2f dB SPL above anything the model allows (%.2f)", b, c.name,
              fs[i], spl, capability(full, fs[i]).spl);
        char buf[96];
        snprintf(buf, sizeof buf, " | %5.2f V %5.1f dB %4.2f/%4.2f mm", vpk, spl, xd, xp);
        rows[i] += buf;
      }
    }
    if (g_report) {
      printf("    %s nd65: full-scale sine on the music path at level 10, as the chain puts it out\n"
             "    (volts peak at the speaker, dB SPL at 1 m in a half space from the model, driver / radiator excursion)\n    %8s", b, "Hz");
      for (const Cfg& c : cfg) printf(" | %-30s", c.name);
      printf("\n");
      for (size_t i = 0; i < fs.size(); i++) {
        if (i + 1 == fs.size()) printf("    fb %5.1f%s\n", fs[i], rows[i].c_str()); else printf("    %8.0f%s\n", fs[i], rows[i].c_str());
      }
    }
  }
}

int main(int argc, char** argv) {
  g_report = argc > 1 && !strcmp(argv[1], "report");
  for (auto& c : cases()) {
    int before = g_fail;
    printf("  %s\n", c.name);
    c.fn();
    g_cases++;
    if (g_fail != before) g_caseFail++;
  }
  printf("%d tests, %d passed, %d failed (%d checks, %d failed)\n", g_cases, g_cases - g_caseFail, g_caseFail, g_checks, g_fail);
  return g_fail ? 1 : 0;
}
