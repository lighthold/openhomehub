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

static Design make(const char* board, const char* id, float vb = 0, float fb = 0) {
  Overrides o; o.vbL = vb; o.fbHz = fb;
  Profile p = apply_overrides(*find_profile(board, id), o);
  Design d; make_design(d, p, FS);
  return d;
}

// Steady-state gain of the chain at hz (fundamental only, I/Q over whole periods), input amplitude amp.
enum Src { SPEECH, MUSIC };
static double chain_gain_db(const Design& d, Src src, float volDb, double hz, float amp, Mode mode = MODE_FULL,
                            double* outAmp = nullptr) {
  static Chain c;
  c.apply(d); c.reset(); c.set_mode(mode); c.set_volume_db(volDb);
  const int B = 960;
  float in[B], out[B];
  int settle = (int)(FS * (hz < 100 ? 1.5 : 0.6));
  int periods = (int)ceil(0.3 * hz);
  int meas = (int)lround(periods * FS / hz);
  double I = 0, Q = 0;
  long n = 0, total = settle + meas + d.latency;
  while (n < total) {
    int k = (int)std::min<long>(B, total - n);
    for (int i = 0; i < k; i++) in[i] = (float)(amp * sin(2 * M_PI * hz * (n + i) / FS));
    c.process(src == SPEECH ? in : nullptr, src == MUSIC ? in : nullptr, out, k);
    for (int i = 0; i < k; i++) {
      long t = n + i - settle - d.latency;   // compare with the input that came out (any phase is fine for |.|)
      if (t >= 0 && t < meas) { double ph = 2 * M_PI * hz * (n + i) / FS; I += out[i] * cos(ph); Q += out[i] * sin(ph); }
    }
    n += k;
  }
  double a = 2 * sqrt(I * I + Q * Q) / meas;
  if (outAmp) *outAmp = a;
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
  struct V { const char* board; const char* id; float vb, fb; };
  std::vector<V> vs;
  for (const char* b : BOARDS) { vs.push_back({ b, "frs5x", 0, 0 }); vs.push_back({ b, "nd65", 0, 0 }); }
  vs.push_back({ "orb", "nd65", 0.6f, 60 }); vs.push_back({ "orb", "nd65", 0.6f, 75 }); vs.push_back({ "cube", "nd65", 2.0f, 55 });
  vs.push_back({ "cube", "nd65", 0.4f, 70 });
  for (const V& v : vs) {
    Design d = make(v.board, v.id, v.vb, v.fb);
    double worst = 0, worstP = 0;
    for (double f = 20; f <= 2000; f *= 1.06) {
      std::complex<double> z1 = std::polar(1.0, -2 * M_PI * f / FS), z2 = z1 * z1;
      auto H = [&](const Biquad& b) { return ((double)b.b0 + (double)b.b1 * z1 + (double)b.b2 * z2) / (1.0 + (double)b.a1 * z1 + (double)b.a2 * z2); };
      ModelPoint m = model_at(d.prof, f);
      double vfs = d.prof.vfsPeak;
      double xd = std::abs(H(d.exPole) * H(d.exDrv)) * d.exDrvK, want = m.xdMmPerV * vfs;
      worst = std::max(worst, fabs(20 * log10(xd / want)));
      if (d.hasPr) {
        double xp = std::abs(H(d.exPole) * H(d.exPr)) * d.exPrK, wantP = m.xpMmPerV * vfs;
        if (wantP > 1e-3 * want) worstP = std::max(worstP, fabs(20 * log10(xp / wantP)));
      }
    }
    CHECK(worst < 0.5 && worstP < 0.5, "%s/%s vb %.2f fb %.0f: driver %.2f dB, radiator %.2f dB off", v.board, v.id, v.vb, v.fb, worst, worstP);
    CHECK(stable(d.exPole) && stable(d.exDrv) && stable(d.exPr), "excursion filters stable");
    if (g_report) printf("    %s/%s vb %.2f l fb %.0f Hz: excursion model within %.2f dB (driver), %.2f dB (radiator)\n",
                         v.board, v.id, d.prof.vbL, d.prof.fbHz, worst, worstP);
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
      printf("    %-4s %-5s Vb %.2f l fb %4.0f Hz (PR +%.1f g each): hp %3.0f Hz target %3.0f Hz | %s %5.1f Hz Q %.2f %+5.1f dB, PK %5.1f Hz Q %.2f %+5.1f dB | "
             "rms %.2f dB, worst %.2f dB, fit %.1f ms\n", v.board, v.id, p.vbL, p.fbHz, pr_added_mass_g(p), p.hpHz, p.targetHz,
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
  struct V { const char* board; const char* id; float vb, fb; };
  std::vector<V> vs;
  for (const char* b : BOARDS) { vs.push_back({ b, "frs5x", 0, 0 }); vs.push_back({ b, "nd65", 0, 0 }); }
  vs.push_back({ "orb", "nd65", 0.6f, 60 }); vs.push_back({ "orb", "nd65", 0.6f, 75 }); vs.push_back({ "cube", "nd65", 2.0f, 55 });
  for (const V& v : vs) {
    Design d = make(v.board, v.id, v.vb, v.fb);
    const Profile& p = d.prof;
    double worstD = 0, worstP = 0, worstDNoLim = 0; double fD = 0, fP = 0;
    for (double f = 20; f <= 1000; f *= 1.12) {   // past every crossover: the high band is bounded too
      double a;
      chain_gain_db(d, MUSIC, 0, f, 1.0f, MODE_FULL, &a);   // full-scale sine, volume 10
      ModelPoint m = model_at(p, f);
      double xd = a * p.vfsPeak * m.xdMmPerV, xp = a * p.vfsPeak * m.xpMmPerV;
      if (xd > worstD) { worstD = xd; fD = f; }
      if (xp > worstP) { worstP = xp; fP = f; }
      // what the same EQ would do without the limiter (small-signal gain scaled up)
      double gs = chain_gain_db(d, MUSIC, -40, f, 0.01f) + 40;
      worstDNoLim = std::max(worstDNoLim, pow(10, gs / 20) * p.vfsPeak * m.xdMmPerV);
    }
    double xmaxD = p.drv->xmax * 1e3, xmaxP = p.pr ? p.pr->xmax * 1e3 : 1e9;
    CHECK(worstD <= xmaxD, "%s/%s vb %.2f fb %.0f: driver %.2f mm at %.0f Hz > Xmax %.1f", v.board, v.id, p.vbL, p.fbHz, worstD, fD, xmaxD);
    CHECK(p.drv->xlim >= p.drv->xmax && worstD <= p.drv->xlim * 1e3, "%s/%s: driver %.2f mm > mechanical limit %.1f", v.board, v.id, worstD, p.drv->xlim * 1e3);
    CHECK(worstP <= xmaxP, "%s/%s: radiator %.2f mm at %.0f Hz > Xmax %.1f", v.board, v.id, worstP, fP, xmaxP);
    if (g_report)
      printf("    %-4s %-5s Vb %.2f fb %3.0f: full-scale sine 20-1000 Hz at level 10 -> driver max %.2f mm (%.0f Hz, Xmax %.1f; %.2f mm without the "
             "limiter; mechanical limit %.1f), radiator max %.2f mm (%.0f Hz)\n", v.board, v.id, p.vbL, p.fbHz, worstD, fD, xmaxD, worstDNoLim, p.drv->xlim * 1e3, worstP, fP);
  }
}

TEST(two_tone_bass_stays_within_xmax) {
  // 45 + 70 Hz at -3 dBFS each (a kick under a bass line), level 10: sum of both components' excursion amplitudes
  for (const char* b : BOARDS) {
    Design d = make(b, "nd65");
    const Profile& p = d.prof;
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
      xs += a * p.vfsPeak * model_at(p, f).xdMmPerV; xp += a * p.vfsPeak * model_at(p, f).xpMmPerV;
    }
    CHECK(xs <= p.drv->xmax * 1e3 && xp <= p.pr->xmax * 1e3, "%s two-tone: driver %.2f mm, radiator %.2f mm", b, xs, xp);
    if (g_report) printf("    %s nd65 two-tone 45+70 Hz at level 10: driver <= %.2f mm, radiator <= %.2f mm\n", b, xs, xp);
  }
}

TEST(peak_limiter_never_exceeds_the_ceiling) {
  std::mt19937 rng(1);
  std::normal_distribution<float> gauss(0, 1);
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" }) {
    Design d = make(b, id);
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
    CHECK(over == 0, "%s/%s: %ld samples above the ceiling %.3f (peak %.4f)", b, id, over, d.ceiling, peak);
    if (g_report) printf("    %s/%s: 10 s of clipped noise + square bursts + clicks at level 10 -> peak %.4f (ceiling %.4f = %.1f dBFS)\n",
                         b, id, peak, d.ceiling, d.prof.ceilingDb);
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
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" }) for (Mode md : { MODE_FULL, MODE_FLAT, MODE_RAW }) {
    Design d = make(b, id);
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
    CHECK(bad == 0 && sub == 0, "%s/%s mode %d: %ld non-finite, %ld subnormal", b, id, (int)md, bad, sub);
    CHECK(nonzeroTail == 0, "%s/%s mode %d: %ld non-zero samples 20 s into silence", b, id, (int)md, nonzeroTail);
  }
}

TEST(designs_are_stable_over_the_tuning_range) {
  long n = 0, bad = 0;
  std::mt19937 rng(11);
  std::uniform_real_distribution<float> u(0, 1);
  for (const char* b : BOARDS) for (const char* id : { "frs5x", "nd65" })
    for (float fb = 40; fb <= 100; fb += 5) for (float vb : { 0.1f, 0.3f, 0.6f, 1.f, 2.f, 4.f }) {
      Overrides o; o.vbL = vb; o.fbHz = fb;
      for (int k = 0; k < 6; k++) {   // random PEQ bands as someone tuning by hand might set them
        o.peqSet[k] = true;
        o.peq[k] = { (BandType)(1 + (int)(u(rng) * 6) % 6), 20 * powf(1000, u(rng)), 0.2f + 8 * u(rng), -15 + 30 * u(rng) };
      }
      Profile p = apply_overrides(*find_profile(b, id), o);
      Design d; make_design(d, p, FS);
      const Biquad* all[] = { &d.musicBq[0], &d.musicBq[1], &d.hpBq[0], &d.hpBq[1], &d.xoLp, &d.xoAp, &d.loudBp, &d.exPole, &d.exDrv, &d.exPr,
                              &d.speechBq[0], &d.speechBq[1], &d.speechBq[2], &d.peqBq[0], &d.peqBq[1], &d.peqBq[2], &d.peqBq[3], &d.peqBq[4], &d.peqBq[5] };
      for (const Biquad* q : all) { n++; if (!stable(*q) || !std::isfinite(q->b0)) bad++; }
      if (!std::isfinite(d.exDrvK) || !std::isfinite(d.exPrK) || d.exDrvK <= 0) bad++;
    }
  CHECK(bad == 0, "%ld of %ld sections unstable or not finite", bad, n);
  if (g_report) printf("    %ld sections checked (fb 40-100 Hz, Vb 0.1-4 l, random PEQ): all poles inside the unit circle\n", n);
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
