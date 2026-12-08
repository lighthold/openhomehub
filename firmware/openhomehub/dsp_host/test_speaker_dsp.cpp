// Host tests of the speaker processing (speaker_dsp.cpp). ./build.sh runs them; ./build.sh report prints the tables.
#include "speaker_dsp.h"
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

// Steady-state gain of the chain at hz (fundamental only, I/Q over whole periods), input amplitude amp. outAmp gets the
// fundamental's amplitude, outPeak the largest sample in the measured stretch (a limited sine is no longer a pure sine,
// so its fundamental can be a little above its peak).
enum Src { SPEECH, MUSIC };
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
  for (const Variant& v : vs) {
    Design d = make(v);
    double worst = 0, worstP = 0;
    for (double f = 20; f <= 2000; f *= 1.06) {
      std::complex<double> z1 = std::polar(1.0, -2 * M_PI * f / FS), z2 = z1 * z1;
      auto H = [&](const Biquad& b) { return ((double)b.b0 + (double)b.b1 * z1 + (double)b.b2 * z2) / (1.0 + (double)b.a1 * z1 + (double)b.a2 * z2); };
      ModelPoint m = model_at(d.prof, f);
      double vfs = volts_at_full_scale(d.prof);
      double xd = std::abs(H(d.exPole) * H(d.exDrv)) * d.exDrvK, want = m.xdMmPerV * vfs;
      worst = std::max(worst, fabs(20 * log10(xd / want)));
      if (d.hasPr) {
        double xp = std::abs(H(d.exPole) * H(d.exPr)) * d.exPrK, wantP = m.xpMmPerV * vfs;
        if (wantP > 1e-3 * want) worstP = std::max(worstP, fabs(20 * log10(xp / wantP)));
      }
    }
    CHECK(worst < 0.5 && worstP < 0.5, "%s vb %.2f fb %.0f: driver %.2f dB, radiator %.2f dB off", label(v).c_str(), v.vb, v.fb, worst, worstP);
    CHECK(stable(d.exPole) && stable(d.exDrv) && stable(d.exPr), "excursion filters stable");
    if (g_report) printf("    %s vb %.2f l fb %.1f Hz: excursion model within %.2f dB (driver), %.2f dB (radiator)\n",
                         label(v).c_str(), d.prof.vbL, d.prof.fbHz, worst, worstP);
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

TEST(excursion_limiter_keeps_the_cone_within_xmax_at_full_volume) {
  std::vector<Variant> vs = built_in_variants();
  vs.push_back({ "orb", "nd65", 0.6f, 60, "int", 0 }); vs.push_back({ "orb", "nd65", 0.6f, 75, "int", 0 });
  vs.push_back({ "cube", "nd65", 2.0f, 55, "int", 0 });
  for (const Variant& v : vs) {
    Design d = make(v);
    const Profile& p = d.prof;
    double vfs = volts_at_full_scale(p);
    double worstD = 0, worstP = 0, worstDNoLim = 0, worstA = 0; double fD = 0, fP = 0;
    for (double f = 20; f <= 1000; f *= 1.12) {   // past every crossover: the high band is bounded too
      double a, pk;
      chain_gain_db(d, MUSIC, 0, f, 1.0f, MODE_FULL, &a, &pk);   // full-scale sine, volume 10
      ModelPoint m = model_at(p, f);
      double xd = a * vfs * m.xdMmPerV, xp = a * vfs * m.xpMmPerV;
      if (xd > worstD) { worstD = xd; fD = f; }
      if (xp > worstP) { worstP = xp; fP = f; }
      worstA = std::max(worstA, pk);
      // what the same EQ would do without the limiter (small-signal gain scaled up)
      double gs = chain_gain_db(d, MUSIC, -40, f, 0.01f) + 40;
      worstDNoLim = std::max(worstDNoLim, pow(10, gs / 20) * vfs * m.xdMmPerV);
    }
    double xmaxD = p.drv->xmax * 1e3, xmaxP = p.pr ? p.pr->xmax * 1e3 : 1e9;
    std::string l = label(v);
    CHECK(worstD <= xmaxD, "%s vb %.2f fb %.1f: driver %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), p.vbL, p.fbHz, worstD, fD, xmaxD);
    CHECK(p.drv->xlim >= p.drv->xmax && worstD <= p.drv->xlim * 1e3, "%s: driver %.2f mm > mechanical limit %.1f", l.c_str(), worstD, p.drv->xlim * 1e3);
    CHECK(worstP <= xmaxP, "%s: radiator %.2f mm at %.0f Hz > Xmax %.1f", l.c_str(), worstP, fP, xmaxP);
    CHECK(worstA <= d.ceiling * 1.0001, "%s: a sample of %.4f above the ceiling %.4f", l.c_str(), worstA, d.ceiling);
    if (g_report)
      printf("    %-17s Vb %.2f fb %4.1f: full-scale sine 20-1000 Hz at level 10 -> driver max %.2f mm (%.0f Hz, Xmax %.1f; %.2f mm without the "
             "limiter; mechanical limit %.1f), radiator max %.2f mm (%.0f Hz), at most %.2f V peak\n", l.c_str(), p.vbL, p.fbHz, worstD, fD, xmaxD,
             worstDNoLim, p.drv->xlim * 1e3, worstP, fP, worstA * vfs);
  }
}

TEST(two_tone_bass_stays_within_xmax) {
  // 45 + 70 Hz at -3 dBFS each (a kick under a bass line), level 10: sum of both components' excursion amplitudes
  for (const Variant& v : built_in_variants()) {
    if (strcmp(v.id, "nd65")) continue;
    const char* b = v.board;
    Design d = make(v);
    const Profile& p = d.prof;
    double vfs = volts_at_full_scale(p);
    static Chain c; c.apply(d); c.reset(); c.set_volume_db(0);
    const int N = (int)(FS * 3);
    std::vector<float> in(N), out(N);
    for (int n = 0; n < N; n++) in[n] = (float)(0.7 * sin(2 * M_PI * 45 * n / FS) + 0.7 * sin(2 * M_PI * 70 * n / FS));
    for (int n = 0; n < N; n += 960) c.process(nullptr, &in[n], &out[n], std::min(960, N - n));
    double xs = 0, xp = 0;
    for (double f : { 45.0, 70.0 }) {
      double I = 0, Q = 0; int m = 0;
      for (int n = (int)FS * 2; n < N; n++, m++) { I += out[n] * cos(2 * M_PI * f * n / FS); Q += out[n] * sin(2 * M_PI * f * n / FS); }
      double a = 2 * sqrt(I * I + Q * Q) / m;
      xs += a * vfs * model_at(p, f).xdMmPerV; xp += a * vfs * model_at(p, f).xpMmPerV;
    }
    (void)b;
    CHECK(xs <= p.drv->xmax * 1e3 && xp <= p.pr->xmax * 1e3, "%s two-tone: driver %.2f mm, radiator %.2f mm", label(v).c_str(), xs, xp);
    if (g_report) printf("    %s two-tone 45+70 Hz at level 10: driver <= %.2f mm, radiator <= %.2f mm\n", label(v).c_str(), xs, xp);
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
  for (int W : { 2, 17, LA_PEAK + 1, LA_BASS + 1 }) {
    LookaheadGain g; g.init(W, 0.001f);
    std::vector<float> req(200000), out(200000);
    for (size_t i = 0; i < req.size(); i++) req[i] = u(rng) < 0.01f ? 0.05f + 0.9f * u(rng) : 1.f;
    long bad = 0;
    for (size_t i = 0; i < req.size(); i++) {
      out[i] = g.push(req[i]);
      if (i + 1 >= (size_t)W && out[i] > req[i - (W - 1)] + 1e-6f) bad++;
      if (out[i] > 1 || out[i] <= 0) bad++;
    }
    CHECK(bad == 0, "W %d: %ld late or out-of-range gains", W, bad);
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
      const Biquad* all[] = { &d.musicBq[0], &d.musicBq[1], &d.hpBq[0], &d.hpBq[1], &d.xoLp, &d.xoAp, &d.loudBp, &d.exPole, &d.exDrv, &d.exPr,
                              &d.speechBq[0], &d.speechBq[1], &d.speechBq[2], &d.peqBq[0], &d.peqBq[1], &d.peqBq[2], &d.peqBq[3], &d.peqBq[4], &d.peqBq[5] };
      for (const Biquad* q : all) { n++; if (!stable(*q) || !std::isfinite(q->b0)) bad++; }
      if (!std::isfinite(d.exDrvK) || !std::isfinite(d.exPrK) || d.exDrvK <= 0) bad++;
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
  for (const char* id : { "frs5x", "nd65" }) {
    Design d = make("orb", id);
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
    int bq = d.speechN + 2 + d.peqN + d.hpN + 3 + (d.hasPr ? 3 : 1);
    printf("    %s: %d biquad sections per sample with speech and music both playing\n", id, bq);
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
// and within xmaxUse (90 %) of the driver's and the radiators' Xmax.
struct Cap { double spl, vpk; const char* binds; };
static Cap capability(const Profile& p, double hz) {
  ModelPoint m = model_at(p, hz);
  double vAmp = ceiling_volts(p);
  double vDrv = p.xmaxUse * p.drv->xmax * 1e3 / m.xdMmPerV;
  double vPr = p.pr ? p.xmaxUse * p.pr->xmax * 1e3 / m.xpMmPerV : 1e30;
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
    struct Cfg { const char* name; Profile p; } cfg[] = {
      { "old build, board amp", old_build(b) },
      { "new, board amp", staged(b, "nd65") },
      { "new, ext 9 V", staged(b, "nd65", 0, 0, "ext", 9) },
      { "new, ext 5 V", staged(b, "nd65", 0, 0, "ext", 5) },
    };
    CHECK(fabs(pr_added_mass_g(cfg[0].p) - 5.3) < 0.1, "%s old build: %.2f g added per radiator", b, pr_added_mass_g(cfg[0].p));
    // mid-band: the amplifier binds, so the difference between builds is the difference in volts
    Cap o = capability(cfg[0].p, 1000), n = capability(cfg[1].p, 1000), e9 = capability(cfg[2].p, 1000), e5 = capability(cfg[3].p, 1000);
    CHECK(!strcmp(o.binds, "amp") && !strcmp(n.binds, "amp") && !strcmp(e9.binds, "amp") && !strcmp(e5.binds, "amp"), "%s: the amplifier binds at 1 kHz", b);
    CHECK(fabs(n.spl - o.spl) < 0.05, "%s 1 kHz: new %.2f, old %.2f dB", b, n.spl, o.spl);
    CHECK(fabs((e9.spl - n.spl) - 20 * log10(7.51 / 3.63)) < 0.05, "%s 1 kHz: ext 9 V is %.2f dB above the board amp", b, e9.spl - n.spl);
    CHECK(fabs((e5.spl - n.spl) - 20 * log10(4.225 / 3.63)) < 0.05, "%s 1 kHz: ext 5 V is %.2f dB above the board amp", b, e5.spl - n.spl);
    CHECK(fabs(n.spl - (passband_spl_db(*cfg[1].p.drv, 3.63 / sqrt(2.0)) + model_at(cfg[1].p, 1000).splDb)) < 0.05, "%s 1 kHz level from 3.63 V", b);
    for (const Cfg& c : cfg) for (double f : OUT_F) {
      Cap k = capability(c.p, f);
      ModelPoint m = model_at(c.p, f);
      CHECK(k.vpk <= ceiling_volts(c.p) * 1.000001 && k.vpk * m.xdMmPerV <= 0.9 * c.p.drv->xmax * 1e3 * 1.000001 &&
            k.vpk * m.xpMmPerV <= 0.9 * c.p.pr->xmax * 1e3 * 1.000001, "%s %s at %.0f Hz: beyond a limit", b, c.name, f);
    }
    // more voltage never lowers what the box can do, at any frequency
    for (double f : OUT_F) CHECK(capability(cfg[2].p, f).spl >= capability(cfg[1].p, f).spl - 1e-9 &&
                                 capability(cfg[2].p, f).spl >= capability(cfg[3].p, f).spl - 1e-9, "%s %.0f Hz: ext 9 V below another build", b, f);
    if (g_report) {
      printf("    %s nd65: highest sine level within the amplifier's ceiling, 90 %% of the driver's Xmax and 90 %% of the radiators' Xmax\n"
             "    (lumped model, dB SPL at 1 m in a half space, and which limit binds)\n    %8s", b, "Hz");
      for (const Cfg& c : cfg) printf(" | %-22s", c.name);
      printf("\n");
      auto row = [&](double f, bool own) {
        if (own) printf("    %8s", "own fb"); else printf("    %8.0f", f);
        for (const Cfg& c : cfg) { Cap k = capability(c.p, own ? c.p.fbHz : f); printf(" | %5.1f %-8s %5.2f V", k.spl, k.binds, k.vpk); }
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
        Profile full = p; full.xmaxUse = 1;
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

TEST(a_box_off_its_nominal_tuning) {
  // Nothing was built or measured: the real radiators and box will differ from the sheet. The chain is designed for the
  // nominal box; here the box it actually drives has radiators 10 % lighter or heavier, suspensions 20 % softer or
  // stiffer (Fs x 0.89 / x 1.10) or 0.05 l less or more air.
  struct Off { const char* what; float mass, fs, vb; } offs[] = {
    { "as the sheet says", 1, 1, 0 }, { "radiators 10 % lighter", 0.9f, 1.054f, 0 }, { "radiators 10 % heavier", 1.1f, 0.953f, 0 },
    { "suspensions 20 % stiffer", 1, 1.095f, 0 }, { "suspensions 20 % softer", 1, 0.894f, 0 }, { "0.05 l less air", 1, 1, -0.05f },
    { "0.05 l more air", 1, 1, 0.05f },
  };
  for (const char* b : BOARDS) for (const char* amp : { "int", "ext" }) {
    Design d = make(b, "nd65", 0, 0, amp, 9);
    const Profile& p = d.prof;
    double vfs = volts_at_full_scale(p);
    std::vector<double> fs, amps;
    for (double f = 20; f <= 1000; f *= 1.06) { double a; chain_gain_db(d, MUSIC, 0, f, 1.0f, MODE_FULL, &a); fs.push_back(f); amps.push_back(a); }
    for (const Off& o : offs) {
      Radiator r = *p.pr;                             // the same mass with another Fs is another suspension
      r.mmp *= o.mass; r.fs *= o.fs;
      Profile real = p;
      real.pr = &r; real.vbL += o.vb;
      real.fbHz = 1000;                               // far above anything reachable: the model takes the radiators bare
      double k = 2 * pow(2 * M_PI * r.fs, 2) * r.mmp + 1.204 * 343.0 * 343.0 / (real.vbL * 1e-3) * pow(2 * r.sd, 2);
      double fbReal = sqrt(k / (2 * r.mmp)) / (2 * M_PI);
      double worstD = 0, worstP = 0;
      for (size_t i = 0; i < fs.size(); i++) {
        ModelPoint m = model_at(real, fs[i]);
        worstD = std::max(worstD, amps[i] * vfs * m.xdMmPerV); worstP = std::max(worstP, amps[i] * vfs * m.xpMmPerV);
      }
      CHECK(worstP <= r.xmax * 1e3, "%s %s, %s: radiators %.2f mm", b, amp, o.what, worstP);
      if (!strcmp(amp, "int")) CHECK(worstD <= p.drv->xmax * 1e3, "%s int, %s: driver %.2f mm", b, o.what, worstD);
      if (g_report) printf("    %-4s nd65 %s, %-24s: box at %.1f Hz (set %.1f) -> driver max %.2f mm, radiators max %.2f mm\n", b,
                           !strcmp(amp, "int") ? "board amp" : "ext 9 V  ", o.what, fbReal, p.fbHz, worstD, worstP);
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
