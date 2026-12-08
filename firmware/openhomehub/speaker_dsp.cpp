// Speaker processing for the P4 boards: see speaker_dsp.h and docs/sound.md.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")   // the sketch builds with -Os; the per-sample loop is about 1.5x faster at -O2 (esp-dsp benchmarks)
#endif
#include "speaker_dsp.h"
#include <math.h>
#include <string.h>
#include <complex>

namespace spk {

static const double PI = 3.14159265358979323846;
static const double RHO_C2 = 1.204 * 343.0 * 343.0;   // air at 20 C: rho * c^2 = 141.6 kPa

// ---------------- biquad ----------------
void Biquad::flush() {
  const float tiny = 1e-15f;   // ~ -300 dBFS; keeps the state out of the subnormal range after long silence
  if (fabsf(x1) < tiny) x1 = 0;
  if (fabsf(x2) < tiny) x2 = 0;
  if (fabsf(y1) < tiny) y1 = 0;
  if (fabsf(y2) < tiny) y2 = 0;
}

double Biquad::mag_db(double hz, double fs) const {
  std::complex<double> z1 = std::polar(1.0, -2 * PI * hz / fs), z2 = z1 * z1;
  std::complex<double> num = (double)b0 + (double)b1 * z1 + (double)b2 * z2;
  std::complex<double> den = 1.0 + (double)a1 * z1 + (double)a2 * z2;
  return 20 * log10(std::abs(num) / std::abs(den) + 1e-300);
}

static Biquad norm(double b0, double b1, double b2, double a0, double a1, double a2) {
  Biquad q;
  q.b0 = (float)(b0 / a0); q.b1 = (float)(b1 / a0); q.b2 = (float)(b2 / a0);
  q.a1 = (float)(a1 / a0); q.a2 = (float)(a2 / a0);
  return q;
}

// Robert Bristow-Johnson, "Cookbook formulae for audio EQ biquad filter coefficients" (W3C Audio EQ Cookbook).
Biquad design(const Band& b, float fs) {
  if (b.type == BAND_OFF || b.hz <= 0 || b.hz >= fs / 2) return Biquad();
  double A = pow(10.0, b.db / 40.0), w0 = 2 * PI * b.hz / fs, c = cos(w0), s = sin(w0);
  double q = b.q > 0.05 ? b.q : 0.05, al = s / (2 * q), sa = 2 * sqrt(A) * al;
  switch (b.type) {
    case BAND_PEAK:      return norm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    case BAND_LOWSHELF:  return norm(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c),
                                     A * ((A + 1) - (A - 1) * c - sa), (A + 1) + (A - 1) * c + sa,
                                     -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    case BAND_HIGHSHELF: return norm(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c),
                                     A * ((A + 1) + (A - 1) * c - sa), (A + 1) - (A - 1) * c + sa,
                                     2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    case BAND_LOWPASS:   return norm((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    case BAND_HIGHPASS:  return norm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    case BAND_ALLPASS:   return norm(1 - al, -2 * c, 1 + al, 1 + al, -2 * c, 1 - al);
    case BAND_BANDPASS:  return norm(al, 0, -al, 1 + al, -2 * c, 1 - al);   // constant 0 dB peak gain
    default:             return Biquad();
  }
}

Biquad bilinear(double n2, double n1, double n0, double d2, double d1, double d0, double fs, double warpHz) {
  double K = 2 * PI * warpHz / tan(PI * warpHz / fs);   // s = K (1 - z^-1) / (1 + z^-1), exact at warpHz
  double K2 = K * K;
  return norm(n2 * K2 + n1 * K + n0, 2 * (n0 - n2 * K2), n2 * K2 - n1 * K + n0,
              d2 * K2 + d1 * K + d0, 2 * (d0 - d2 * K2), d2 * K2 - d1 * K + d0);
}

// ---------------- profiles ----------------
// Visaton FRS 5 X 8 ohm (art. 2235): visaton.de product page. Re = Rdc 7.7 ohm (gives Qes 0.90 against the listed 0.88).
// The ±2 mm Visaton lists is the mechanical excursion limit (xlim). The linear Xmax is an ESTIMATE, not a datasheet
// value: (winding height 3 mm - plate 2.5 mm) / 2 = 0.25 mm of pure overhang, plus the usual fringe-field allowance,
// gives 0.5 mm. Measure it (Klippel, or the excursion at which THD at fs reaches 10 %) and correct it here.
// Rated power 5 W (maximum power 8 W), same page.
static const Driver FRS5X = { "Visaton FRS 5 X 8 ohm", 7.7f, 2.67f, 0.70e-3f, 190.f, 3.49f, 12.5e-4f, 0.5e-3f, 2.0e-3f, 5.f };
// Dayton Audio ND65-4: spec sheet 290-204 (daytonaudio.com). Xmax 3.5 mm is Dayton's linear Xmax (Vd 5.4 cm³ =
// Sd x Xmax). The sheet states no mechanical limit, so xlim is set to Xmax: the limiter never goes beyond it anyway.
// RMS power handling 15 W, same sheet.
static const Driver ND65_4 = { "Dayton Audio ND65-4", 3.5f, 2.68f, 2.5e-3f, 89.5f, 5.56f, 15.6e-4f, 3.5e-3f, 3.5e-3f, 15.f };
// Dayton Audio DMA58-PR: spec sheet 295-593 (daytonaudio.com), "for the passive only with no additional mass added":
// Mms 6.7 g, Fs 39.8 Hz, Qms 3.93, Sd 14.5 cm², Xmax 7 mm (Vd 10.2 cm³ = Sd x Xmax). Cms 2.4 mm/N and Rms 0.43 kg/s on
// the sheet follow from these three (2.39 mm/N, 0.426 kg/s). Dayton's product page calls the 7 mm Xmech as well, so it
// is the mechanical limit and the limiter stays at xmaxUse of it.
static const Radiator DMA58_PR = { "Dayton Audio DMA58-PR", 6.7e-3f, 39.8f, 3.93f, 14.5e-4f, 7.0e-3f };

// Gain staging (docs/sound.md): ES8311 full-scale output 0.9 Vrms per output pin at AVDD 3.3 V (datasheet rev 10),
// 1.8 Vrms between OUTP and OUTN; NS4150B gain 240k / 150k = 1.6 (Waveshare XC schematic R102/R103). So digital full
// scale with the DAC volume at 0 dB is 1.8 * 1.6 * sqrt(2) = 4.07 V peak at the speaker, about the NS4150B's clip point
// at 5 V (2.0 W into 4 ohm at 1 % THD = 4.0 V peak; 1.3 W into 8 ohm = 4.6 V peak).
static const float VFS = 1.8f * 1.6f * 1.41421356f;
// External amplifier (amp_tas2780.cpp): TI TAS2780 with AMP_LEVEL 15.5 dBV, which is the rms output for a full-scale
// sine (datasheet SLOSE75B 8.4.2.3: VAMP = input dBFS + digital volume + amplifier level), so 5.957 Vrms = 8.42 V peak
// at digital full scale, whatever the supply: the gain is fixed in volts, and that is the power ceiling (8.1 W of sine
// into the ND65-4's 3.5 ohm at the -1 dBFS ceiling). The supply only decides how much of it comes out unclipped
// (8.4.2.3, equation 2): VPK = PVDD x RL / (RL + RP + RFET) with RFET 0.25 ohm for the PVDD supply and 0.1 ohm allowed
// for the wires gives 0.909 for 3.5 ohm; times 0.93 for supply tolerance and sag under load: 0.845 x PVDD (7.61 V at
// 9 V, so the -1 dBFS ceiling of 7.51 V stands; 4.23 V at 5 V). A driver of higher impedance loses less, so 0.845 is on
// the safe side for it.
static const float VFS_EXT = 5.9566f * 1.41421356f;
static const Amp AMPS[] = {
  // id, name, full scale V peak, DAC volume in the path, nominal rail V, unclipped peak / rail
  { "int", "ES8311 + NS4150B on the board (5 V)", VFS, true, 0, 0 },
  { "ext", "TAS2780 on I2S (9 V rail)", VFS_EXT, false, 9.0f, 0.845f },
};

#define SPEECH_FRS { { BAND_HIGHPASS, 150, 0.7071f, 0 }, { BAND_HIGHSHELF, 2800, 0.7071f, 6 }, { BAND_OFF, 0, 0, 0 } }
#define SPEECH_ND65 { { BAND_HIGHPASS, 100, 0.7071f, 0 }, { BAND_HIGHSHELF, 3000, 0.7071f, 3 }, { BAND_OFF, 0, 0, 0 } }
#define NO_PEQ { { BAND_OFF, 0, 0, 0 }, { BAND_OFF, 0, 0, 0 }, { BAND_OFF, 0, 0, 0 }, { BAND_OFF, 0, 0, 0 }, { BAND_OFF, 0, 0, 0 }, { BAND_OFF, 0, 0, 0 } }

static const Profile PROFILES[] = {
  // id, board, desc, driver, radiator, count, Vb L, fb, vfs, dac dB, ceiling dB, xmax use,
  // hp Hz, order, xover, target Hz, max boost, hp/fb, target/fb, loud Hz, slope, max, knee, music dB, speech, speech dB, PEQ
  { "frs5x", "orb", "Visaton FRS 5 X, closed 0.42 l (case/orb)", &FRS5X, nullptr, 0, 0.42f, 0, VFS, 0, -1, 0.9f,
    120, 4, 500, 170, 6, 0, 0, 200, 0.25f, 5, 10, -3, SPEECH_FRS, -4.4f, NO_PEQ },
  { "frs5x", "cube", "Visaton FRS 5 X, closed 0.14 l (case/cube)", &FRS5X, nullptr, 0, 0.14f, 0, VFS, 0, -1, 0.9f,
    140, 4, 500, 200, 6, 0, 0, 230, 0.25f, 5, 10, -3, SPEECH_FRS, -4.4f, NO_PEQ },
  // Orb Music (case/orb-music): 0.59 l net and two DMA58-PR as they come, with nothing on their rods: this model puts
  // the box at 73.5 Hz (pr_added_mass_g() is 0 there); the high-pass follows at 0.8 x fb = 59 Hz.
  { "nd65", "orb", "Dayton ND65-4 + 2x DMA58-PR (Orb Music, 0.59 l)", &ND65_4, &DMA58_PR, 2, 0.59f, 73.5f, VFS, 0, -1, 0.9f,
    52, 4, 150, 58, 8, 0.8f, 0.9f, 90, 0.3f, 8, 10, -4, SPEECH_ND65, -3, NO_PEQ },
  // Cube Music (case/cube-music): 0.70 l net, the same two bare radiators: 69.3 Hz.
  { "nd65", "cube", "Dayton ND65-4 + 2x DMA58-PR (Cube Music, 0.70 l)", &ND65_4, &DMA58_PR, 2, 0.70f, 69.3f, VFS, 0, -1, 0.9f,
    52, 4, 150, 58, 8, 0.8f, 0.9f, 90, 0.3f, 8, 10, -4, SPEECH_ND65, -3, NO_PEQ },
};

const Profile* find_profile(const char* board, const char* id) {
  for (const Profile& p : PROFILES)
    if (!strcmp(p.board, board) && !strcmp(p.id, id)) return &p;
  return nullptr;
}
const Profile* default_profile(const char* board) {
  const Profile* p = find_profile(board, "frs5x");
  return p ? p : &PROFILES[0];
}
const char* profile_ids() { return "frs5x nd65"; }

Profile apply_overrides(const Profile& base, const Overrides& o) {
  Profile p = base;
  if (o.fbHz > 0) p.fbHz = o.fbHz;
  if (o.vbL > 0) p.vbL = o.vbL;
  if (o.dacGainDb > -100) p.dacGainDb = o.dacGainDb;
  for (int i = 0; i < 6; i++) if (o.peqSet[i]) p.peq[i] = o.peq[i];
  return p;
}

// ---------------- amplifier staging ----------------
const Amp* find_amp(const char* id) {
  for (const Amp& a : AMPS)
    if (!strcmp(a.id, id)) return &a;
  return nullptr;
}

Profile with_amp(const Profile& in, const Amp& a, float railV) {
  Profile p = in;
  p.vfsPeak = a.vfsPeak;
  if (!a.dacGain) p.dacGainDb = 0;
  double ceilV = p.vfsPeak * pow(10.0, (p.dacGainDb + p.ceilingDb) / 20.0);   // the profile's own ceiling in volts
  double railCut = 0, powerCut = 0;                                           // dB each limit takes off the ceiling
  if (a.railK > 0) {
    double railCeil = a.railK * (railV > 0 ? railV : a.railNominalV);
    if (railCeil < ceilV) { railCut = 20 * log10(ceilV / railCeil); ceilV = railCeil; }
  }
  double ratedV = sqrt(2.0 * p.drv->pRms * p.drv->re);                        // peak of a sine of the rated power into Re
  if (ratedV < ceilV) powerCut = 20 * log10(ceilV / ratedV);
  // Untouched when no limit binds, so the board's own amplifier keeps the table's values bit for bit.
  if (railCut > 0 || powerCut > 0) p.ceilingDb -= (float)(railCut + powerCut);
  if (railCut > 0) { p.musicGainDb -= (float)railCut; p.speechGainDb -= (float)railCut; }
  return p;
}

double passband_spl_db(const Driver& d, double vrms) {
  // Mass-controlled piston in a half space: p = rho x Sd x (Bl / Re) / Mms x V / (2 pi r), r = 1 m, re 20 uPa.
  double pa = 1.204 * d.sd * d.bl / (d.re * d.mms) * vrms / (2 * PI);
  return 20 * log10(pa / 20e-6 + 1e-300);
}

// ---------------- loudspeaker model ----------------
struct Lumped {           // SI; driver (d) and the radiators together (p)
  double bl_re, md, rd, kd, sd, mp, rp, kp, sp, K;
  bool pr;
};
static Lumped lumped(const Profile& p) {
  const Driver& d = *p.drv;
  Lumped m = {};
  double wd = 2 * PI * d.fs;
  m.K = RHO_C2 / (p.vbL * 1e-3);
  m.bl_re = d.bl / d.re;
  m.md = d.mms;
  m.rd = wd * d.mms / d.qms + d.bl * d.bl / d.re;     // mechanical + electrical damping
  m.kd = wd * wd * d.mms + m.K * d.sd * d.sd;         // suspension (1/Cms) + box air spring
  m.sd = d.sd;
  m.pr = p.pr && p.prCount > 0;
  if (m.pr) {
    const Radiator& r = *p.pr;
    double n = p.prCount, wp = 2 * PI * r.fs;
    double kSusp = n * wp * wp * r.mmp;
    m.sp = n * r.sd;
    m.kp = kSusp + m.K * m.sp * m.sp;
    double wb = 2 * PI * p.fbHz;
    m.mp = m.kp / (wb * wb);                          // total moving mass that puts the radiators' box resonance at fb
    if (m.mp < n * r.mmp) m.mp = n * r.mmp;           // lighter than the bare radiators: not reachable, use them as they are
    m.rp = n * wp * r.mmp / r.qms;
  }
  return m;
}
double pr_added_mass_g(const Profile& p) {
  if (!p.pr || p.prCount <= 0) return 0;
  Lumped m = lumped(p);
  const Radiator& r = *p.pr;
  double n = p.prCount, wb = 2 * PI * p.fbHz;
  return (m.kp / (wb * wb) / n - r.mmp) * 1e3;
}

ModelPoint model_at(const Profile& p, double hz) {
  typedef std::complex<double> C;
  Lumped m = lumped(p);
  C s(0, 2 * PI * hz);
  C Dd = m.md * s * s + m.rd * s + m.kd;
  C xd, xp = 0;
  if (m.pr) {
    C Dp = m.mp * s * s + m.rp * s + m.kp;
    double c = m.K * m.sd * m.sp;
    C den = Dd * Dp - c * c;
    xd = m.bl_re * Dp / den;
    xp = -m.bl_re * c / den;
  } else {
    xd = m.bl_re / Dd;
  }
  C spl = s * s * (m.sd * xd + m.sp * xp);      // far-field pressure ~ volume acceleration
  double ref = m.sd * m.bl_re / m.md;            // mass-controlled (passband) level
  ModelPoint r;
  r.splDb = 20 * log10(std::abs(spl) / ref + 1e-300);
  r.xdMmPerV = std::abs(xd) * 1e3;
  r.xpMmPerV = std::abs(xp) * 1e3;
  return r;
}

// Roots of a monic quartic (Durand-Kerner), returned as two real quadratics s^2 + a s + b.
static void quartic_to_quads(const double c[5], double q[2][2]) {
  typedef std::complex<double> C;
  C r[4] = { C(0.4, 0.9), C(0.4, 0.9) * C(0.4, 0.9), C(0.4, 0.9) * C(0.4, 0.9) * C(0.4, 0.9), 0 };
  r[3] = r[2] * C(0.4, 0.9);
  auto f = [&](C x) { return (((x + c[3]) * x + c[2]) * x + c[1]) * x + c[0]; };
  for (int it = 0; it < 500; it++) {
    double moved = 0;
    for (int i = 0; i < 4; i++) {
      C den = 1;
      for (int j = 0; j < 4; j++) if (j != i) den *= r[i] - r[j];
      C d = f(r[i]) / den;
      r[i] -= d;
      moved += std::abs(d);
    }
    if (moved < 1e-14) break;
  }
  // pair each complex root with its conjugate, the real ones with each other
  bool used[4] = {};
  int nq = 0;
  for (int i = 0; i < 4 && nq < 2; i++) {
    if (used[i] || fabs(r[i].imag()) < 1e-9) continue;
    int best = -1; double bd = 1e300;
    for (int j = 0; j < 4; j++) if (j != i && !used[j]) {
      double dd = std::abs(r[j] - std::conj(r[i]));
      if (dd < bd) { bd = dd; best = j; }
    }
    used[i] = used[best] = true;
    q[nq][0] = -2 * r[i].real(); q[nq][1] = std::norm(r[i]); nq++;
  }
  int reals[4], nr = 0;
  for (int i = 0; i < 4; i++) if (!used[i]) reals[nr++] = i;
  for (int k = 0; k + 1 < nr && nq < 2; k += 2) {
    double a = r[reals[k]].real(), b = r[reals[k + 1]].real();
    q[nq][0] = -(a + b); q[nq][1] = a * b; nq++;
  }
}

static float dc_normalise(Biquad& b) {   // scale to unity DC gain, return the factor taken out
  double g = ((double)b.b0 + b.b1 + b.b2) / (1.0 + b.a1 + b.a2);
  b.b0 = (float)(b.b0 / g); b.b1 = (float)(b.b1 / g); b.b2 = (float)(b.b2 / g);
  return (float)g;
}

static void design_excursion(Design& d, const Profile& p) {
  Lumped m = lumped(p);
  double fs = d.fs;
  double mmPerUnit = p.vfsPeak * pow(10.0, p.dacGainDb / 20.0) * 1e3;   // metres per volt -> mm per full-scale unit
  if (!m.pr) {
    // x/V = (Bl/Re) / (Md s^2 + Rd s + Kd)
    double f0 = sqrt(m.kd / m.md) / (2 * PI);
    d.exPole = bilinear(0, 0, 1, 1, m.rd / m.md, m.kd / m.md, fs, f0);
    float g = dc_normalise(d.exPole);
    d.exDrv = Biquad(); d.exPr = Biquad();
    d.exDrvK = (float)(m.bl_re / m.md * g * mmPerUnit);
    d.exPrK = 0; d.hasPr = false;
  } else {
    // den(s) = Dd(s) Dp(s) - c^2, a quartic; x_d = (Bl/Re) Dp / den, x_p = -(Bl/Re) c / den.
    double c = m.K * m.sd * m.sp;
    double a4 = m.md * m.mp;
    double co[5];
    co[4] = 1;
    co[3] = (m.md * m.rp + m.rd * m.mp) / a4;
    co[2] = (m.md * m.kp + m.rd * m.rp + m.kd * m.mp) / a4;
    co[1] = (m.rd * m.kp + m.kd * m.rp) / a4;
    co[0] = (m.kd * m.kp - c * c) / a4;
    // scale s by w0 so the coefficients are O(1) for the root finder
    double w0 = 2 * PI * p.fbHz, cs[5];
    for (int i = 0; i <= 4; i++) cs[i] = co[i] / pow(w0, 4 - i);
    double q[2][2] = { { 1, 1 }, { 1, 1 } };
    quartic_to_quads(cs, q);
    double q1a = q[0][0] * w0, q1b = q[0][1] * w0 * w0, q2a = q[1][0] * w0, q2b = q[1][1] * w0 * w0;
    double f1 = sqrt(fabs(q1b)) / (2 * PI), f2 = sqrt(fabs(q2b)) / (2 * PI);
    d.exPole = bilinear(0, 0, 1, 1, q2a, q2b, fs, f2);
    float g0 = dc_normalise(d.exPole);
    d.exDrv = bilinear(m.mp, m.rp, m.kp, 1, q1a, q1b, fs, f1);
    float g1 = dc_normalise(d.exDrv);
    d.exPr = bilinear(0, 0, 1, 1, q1a, q1b, fs, f1);
    float g2 = dc_normalise(d.exPr);
    d.exDrvK = (float)(m.bl_re / a4 * g0 * g1 * mmPerUnit);
    d.exPrK = (float)(m.bl_re * c / a4 * g0 * g2 * mmPerUnit);
    d.hasPr = true;
  }
  d.hiMmPerFs = (float)(model_at(p, p.xoverHz).xdMmPerV * p.vfsPeak * pow(10.0, p.dacGainDb / 20.0));
  d.xLimD = p.xmaxUse * p.drv->xmax * 1e3f;
  d.xLimP = d.hasPr ? p.xmaxUse * p.pr->xmax * 1e3f : 1e9f;
}

// ---------------- box EQ fit ----------------
// Low shelf + peak, fitted so that model + high-pass + EQ follows a 4th-order Butterworth high-pass at targetHz from
// 0.7 x targetHz to 2 kHz, with the EQ never boosting more than maxBoostDb anywhere. Coordinate descent in float:
// a few thousand response evaluations, some tens of ms on the P4, done when a profile is (re)loaded.
namespace {
struct FitGrid {
  static const int N = 56;
  float hz[N], c1[N], s1[N], c2[N], s2[N], fixedDb[N], targetDb[N], w[N];
};
inline float bq_db(const Biquad& b, const FitGrid& g, int i) {
  float re = b.b0 + b.b1 * g.c1[i] + b.b2 * g.c2[i], im = -(b.b1 * g.s1[i] + b.b2 * g.s2[i]);
  float dr = 1 + b.a1 * g.c1[i] + b.a2 * g.c2[i], di = -(b.a1 * g.s1[i] + b.a2 * g.s2[i]);
  return 10 * log10f((re * re + im * im) / (dr * dr + di * di) + 1e-30f);
}
struct FitParams { float f0, q0, g0, f1, q1, g1; };
}  // namespace

static float fit_cost(const FitParams& f, BandType t0, const FitGrid& g, float fs, float maxBoost, float& rmsOut) {
  Biquad b0 = design({ t0, f.f0, t0 == BAND_LOWSHELF ? 0.7071f : f.q0, f.g0 }, fs);
  Biquad b1 = design({ BAND_PEAK, f.f1, f.q1, f.g1 }, fs);
  float err = 0, wsum = 0, pen = 0;
  for (int i = 0; i < FitGrid::N; i++) {
    float eq = bq_db(b0, g, i) + bq_db(b1, g, i);
    if (eq > maxBoost) pen += (eq - maxBoost) * (eq - maxBoost);
    float e = g.fixedDb[i] + eq - g.targetDb[i];
    err += g.w[i] * e * e; wsum += g.w[i];
  }
  rmsOut = sqrtf(err / (wsum > 0 ? wsum : 1));
  return err / (wsum > 0 ? wsum : 1) + 100 * pen;
}

// Closed boxes roll off at 12 dB/octave over a wide range: low shelf + peak. Radiator boxes fall at 24 dB/octave below
// fb and the driver unloads there, so they get two peaks: the boost stays above the tuning instead of feeding the
// sub-fb region that the high-pass and the excursion limiter would then have to take away again.
static void fit_box_eq(Design& d, const Profile& p, const Biquad* hp, int hpN) {
  FitGrid g;
  float fs = d.fs, ft = p.targetHz;
  BandType t0 = p.pr ? BAND_PEAK : BAND_LOWSHELF;
  for (int i = 0; i < FitGrid::N; i++) {
    float hz = 20.f * powf(2000.f / 20.f, i / (float)(FitGrid::N - 1));
    float w = 2 * (float)PI * hz / fs;
    g.hz[i] = hz; g.c1[i] = cosf(w); g.s1[i] = sinf(w); g.c2[i] = cosf(2 * w); g.s2[i] = sinf(2 * w);
    double fixed = model_at(p, hz).splDb;
    for (int k = 0; k < hpN; k++) fixed += hp[k].mag_db(hz, fs);
    g.fixedDb[i] = (float)fixed;
    g.targetDb[i] = (float)(-10 * log10(1 + pow(ft / hz, 8)));
    g.w[i] = hz >= 0.8f * ft ? 1.f : 0.f;
  }
  FitParams f = { 1.4f * ft, 1, 3, 2.5f * ft, 1, 0 };
  const float lo[6] = { 0.7f * ft, 0.3f, p.pr ? -6.f : 0.f, 0.7f * ft, 0.3f, -8 };
  const float hi[6] = { 4 * ft, 3, p.maxBoostDb, 8 * ft, 4, p.maxBoostDb };
  float step[6] = { 1.25f, 1.3f, 1, 1.2f, 1.3f, 1 };   // multiplicative for frequencies and Q, additive for gains
  const bool mult[6] = { true, true, false, true, true, false };
  float rms;
  float best = fit_cost(f, t0, g, fs, p.maxBoostDb, rms);
  for (int pass = 0; pass < 400; pass++) {
    bool improved = false;
    for (int k = 0; k < 6; k++) {
      if (k == 1 && t0 == BAND_LOWSHELF) continue;
      for (int dir = -1; dir <= 1; dir += 2) {
        FitParams t = f;
        float* v = &t.f0 + k;
        *v = mult[k] ? (dir > 0 ? *v * step[k] : *v / step[k]) : *v + dir * step[k];
        if (*v < lo[k]) *v = lo[k];
        if (*v > hi[k]) *v = hi[k];
        float c = fit_cost(t, t0, g, fs, p.maxBoostDb, rms);
        if (c < best - 1e-6f) { best = c; f = t; improved = true; }
      }
    }
    if (!improved) {
      bool tiny = true;
      for (int k = 0; k < 6; k++) {
        step[k] = mult[k] ? 1 + (step[k] - 1) * 0.5f : step[k] * 0.5f;
        if (mult[k] ? step[k] > 1.002f : step[k] > 0.02f) tiny = false;
      }
      if (tiny) break;
    }
  }
  fit_cost(f, t0, g, fs, p.maxBoostDb, rms);
  d.musicEq[0] = { t0, f.f0, t0 == BAND_LOWSHELF ? 0.7071f : f.q0, f.g0 };
  d.musicEq[1] = { BAND_PEAK, f.f1, f.q1, f.g1 };
  d.fitErrDb = rms;
}

void make_design(Design& d, const Profile& in, float fs) {
  d = Design();
  d.fs = fs;
  d.prof = in;
  Profile& p = d.prof;
  if (p.pr && p.hpPerFb > 0) p.hpHz = p.hpPerFb * p.fbHz;
  if (p.pr && p.targetPerFb > 0) p.targetHz = p.targetPerFb * p.fbHz;
  d.valid = true;
  // protective high-pass (Butterworth: Q 0.5412 and 1.3066 for 4th order, 0.7071 for 2nd)
  if (p.hpOrder >= 4) {
    d.hpBq[0] = design({ BAND_HIGHPASS, p.hpHz, 0.5412f, 0 }, fs);
    d.hpBq[1] = design({ BAND_HIGHPASS, p.hpHz, 1.3066f, 0 }, fs);
    d.hpN = 2;
  } else if (p.hpOrder > 0) {
    d.hpBq[0] = design({ BAND_HIGHPASS, p.hpHz, 0.7071f, 0 }, fs);
    d.hpN = 1;
  }
  fit_box_eq(d, p, d.hpBq, d.hpN);
  d.musicBq[0] = design(d.musicEq[0], fs);
  d.musicBq[1] = design(d.musicEq[1], fs);
  d.musicGain = powf(10, p.musicGainDb / 20);
  d.speechN = 0;
  for (int i = 0; i < 3; i++) if (p.speech[i].type != BAND_OFF) d.speechBq[d.speechN++] = design(p.speech[i], fs);
  d.speechGain = powf(10, p.speechGainDb / 20);
  d.peqN = 0;
  for (int i = 0; i < 6; i++) if (p.peq[i].type != BAND_OFF) d.peqBq[d.peqN++] = design(p.peq[i], fs);
  // Linkwitz-Riley 4 split: low = LP2(LP2(x)) with Q 0.7071; low + high = 2nd-order allpass (Q 0.7071)
  d.xoLp = design({ BAND_LOWPASS, p.xoverHz, 0.7071f, 0 }, fs);
  d.xoAp = design({ BAND_ALLPASS, p.xoverHz, 0.7071f, 0 }, fs);
  design_excursion(d, p);
  d.ceiling = powf(10, p.ceilingDb / 20);
  d.loudBp = design({ BAND_BANDPASS, p.loudHz, 0.7071f, 0 }, fs);   // 0 dB at loudHz, octave-wide skirts
  d.latency = LA_BASS + LA_PEAK;
}

// ---------------- look-ahead gain ----------------
void LookaheadGain::init(int window, float releaseCoef) {
  W = window < 1 ? 1 : window > MAXW ? MAXW : window;
  head = tail = count = 0; t = 0; ri = 0; r = 1; rel = releaseCoef;
  for (int i = 0; i < W; i++) rq[i] = 1u << 20;
  sum = (uint32_t)W << 20;
  min_seen = 1;
}

float LookaheadGain::push(float g) {
  // sliding minimum of the last W required gains (deque with increasing values)
  while (count && qv[(tail + MAXW - 1) % MAXW] >= g) { tail = (tail + MAXW - 1) % MAXW; count--; }
  qv[tail] = g; qi[tail] = t; tail = (tail + 1) % MAXW; count++;
  while ((uint32_t)(t - qi[head]) >= (uint32_t)W) { head = (head + 1) % MAXW; count--; }
  float m = qv[head];
  t++;
  // release towards 1, never above the windowed minimum
  r += rel * (1 - r);
  if (m < r) r = m;
  // boxcar average over W: reaches the minimum exactly when the delayed sample comes out
  uint32_t q = (uint32_t)(r * (float)(1 << 20));
  sum += q - rq[ri]; rq[ri] = q; if (++ri == W) ri = 0;
  float out = (float)(sum / (uint32_t)W) * (1.0f / (1 << 20));
  if (out < min_seen) min_seen = out;
  return out;
}

// ---------------- chain ----------------
void Chain::reset() {
  for (auto& b : sp) b.reset();
  for (auto& b : mu) b.reset();
  for (auto& b : peq) b.reset();
  for (auto& b : hp) b.reset();
  lp1.reset(); lp2.reset(); ap.reset(); exPole.reset(); exDrv.reset(); exPr.reset();
  loud.reset();
  memset(loD, 0, sizeof loD); memset(hiD, 0, sizeof hiD); memset(pkD, 0, sizeof pkD);
  bdi = pdi = 0;
  float fs = d.fs > 0 ? d.fs : 48000;
  bassLim.init(LA_BASS + 1, 1 - expf(-1 / (0.25f * fs)));   // 250 ms release
  peakLim.init(LA_PEAK + 1, 1 - expf(-1 / (0.06f * fs)));   // 60 ms release
}

void Chain::apply(const Design& nd) {
  bool fresh = !d.valid || !nd.valid || strcmp(d.prof.id, nd.prof.id) || strcmp(d.prof.board, nd.prof.board) ||
               d.hpN != nd.hpN || d.speechN != nd.speechN || d.hasPr != nd.hasPr;
  int oldPeqN = d.peqN;
  d = nd;
  for (int i = 0; i < 3; i++) sp[i].set_coeffs(d.speechBq[i]);
  for (int i = 0; i < 2; i++) mu[i].set_coeffs(d.musicBq[i]);
  for (int i = 0; i < 6; i++) { peq[i].set_coeffs(d.peqBq[i]); if (i >= oldPeqN) peq[i].reset(); }
  for (int i = 0; i < 2; i++) hp[i].set_coeffs(d.hpBq[i]);
  lp1.set_coeffs(d.xoLp); lp2.set_coeffs(d.xoLp); ap.set_coeffs(d.xoAp);
  exPole.set_coeffs(d.exPole); exDrv.set_coeffs(d.exDrv); exPr.set_coeffs(d.exPr);
  loud.set_coeffs(d.loudBp);
  if (fresh) reset();
}

void Chain::update_loudness() {
  const Profile& p = d.prof;
  float atten = -volDbNow - p.loudKneeDb;
  float db = atten > 0 ? atten * p.loudSlope : 0;
  if (db > p.loudMaxDb) db = p.loudMaxDb;
  loudDb = mode == MODE_FULL ? db : 0;
  loudGTarget = powf(10, loudDb / 20);
}

float Chain::bass_gain_min() { float v = bassLim.min_seen; bassLim.min_seen = 1; return v; }
float Chain::peak_gain_min() { float v = peakLim.min_seen; peakLim.min_seen = 1; return v; }

float Chain::process(const float* speech, const float* music, float* out, int n) {
  if (!d.valid) { for (int i = 0; i < n; i++) out[i] = 0; return 0; }
  // sources that start again begin from a clean state (their filters only rang out silence in between)
  if (speech && !speechOn) for (auto& b : sp) b.reset();
  if (music && !musicOn) { for (auto& b : mu) b.reset(); loud.reset(); }
  speechOn = speech != nullptr; musicOn = music != nullptr;
  volTarget = powf(10, (mode == MODE_RAW && volTargetDb > -20 ? -20 : volTargetDb) / 20);   // raw: no protection, so -20 dB at most
  if (volDbNow < -150) vol = volTarget;                   // first block: no fade from silence
  volDbNow = 20 * log10f(vol + 1e-9f);
  update_loudness();
  const float volK = 1 - expf(-1 / (0.015f * d.fs));       // 15 ms volume glide (no zipper noise)
  const float loudStep = (loudGTarget - loudG) / (n > 0 ? n : 1);
  const bool full = mode == MODE_FULL, raw = mode == MODE_RAW;
  float speechAbs = 0;
  for (int i = 0; i < n; i++) {
    float m = 0;
    if (speech) {
      float s = speech[i];
      if (!raw) for (int k = 0; k < d.speechN; k++) s = sp[k].run(s);
      s *= d.speechGain;
      speechAbs += fabsf(s);
      m += s;
    }
    if (music) {
      float x = music[i];
      if (full) {
        x = mu[1].run(mu[0].run(x));
        loudG += loudStep;                                 // bass band boost: x + (g - 1) * bandpass(x)
        x += (loudG - 1) * loud.run(x);
      }
      m += full ? x * d.musicGain : x;                     // flat / raw: unvoiced, so SPK TONE levels are exact
    }
    if (full) for (int k = 0; k < d.peqN; k++) m = peq[k].run(m);
    if (!raw) for (int k = 0; k < d.hpN; k++) m = hp[k].run(m);
    vol += volK * (volTarget - vol);
    m *= vol;
    // bass band and its excursion
    float lo, hi;
    if (!raw) {
      lo = lp2.run(lp1.run(m));
      hi = ap.run(m) - lo;
      float w = exPole.run(lo);
      float xd = fabsf(d.exDrvK * exDrv.run(w));
      float xh = fabsf(hi) * d.hiMmPerFs;
      float g = 1;
      if (xd + xh > d.xLimD) { float room = d.xLimD - xh; g = room > 0 ? room / (xd + 1e-12f) : 0; }
      if (d.hasPr) {
        float xp = fabsf(d.exPrK * exPr.run(w));
        if (xp > d.xLimP) { float gp = d.xLimP / xp; if (gp < g) g = gp; }
      }
      if (g < 0.05f) g = 0.05f;                            // -26 dB: the protective high-pass does the rest
      float gb = bassLim.push(g);
      float l = loD[bdi], h = hiD[bdi];
      loD[bdi] = lo; hiD[bdi] = hi;
      if (++bdi == LA_BASS) bdi = 0;
      m = h + gb * l;
    } else {
      float l = loD[bdi];                                  // same delay, no processing: latency stays constant
      loD[bdi] = m; hiD[bdi] = 0;
      if (++bdi == LA_BASS) bdi = 0;
      m = l;
    }
    // peak limiter
    float a = fabsf(m);
    float gp = peakLim.push(a > d.ceiling ? d.ceiling / a : 1);
    float y = pkD[pdi] * gp;
    pkD[pdi] = m;
    if (++pdi == LA_PEAK) pdi = 0;
    if (y > 1) y = 1; else if (y < -1) y = -1;
    out[i] = y;
  }
  loudG = loudGTarget;
  for (auto& b : sp) b.flush();
  for (auto& b : mu) b.flush();
  for (auto& b : peq) b.flush();
  for (auto& b : hp) b.flush();
  lp1.flush(); lp2.flush(); ap.flush(); exPole.flush(); exDrv.flush(); exPr.flush();
  loud.flush();
  return speechAbs;
}

}  // namespace spk
