#pragma once
// Speaker processing for the P4 boards (orb, cube): loudspeaker model, per-profile EQ, excursion and peak limiting.
// Plain C++ (no Arduino, no ESP-IDF): the firmware (audio.cpp) and the host tests (dsp_host/) build the same code.
// docs/sound.md explains the chain, the profiles, the serial commands and how to retune after measuring.
//
// Signal: mono float at 48 kHz, full scale = 1.0. Two sources come in per block, already at 48 kHz:
//   speech (relay replies, chimes, alarms)  -> speech voicing (high-pass, presence shelf, gain)  --+
//   music  (AirPlay, SPK TONE/SWEEP)        -> music voicing (box EQ fit, loudness, gain)       --+-> mix
//   mix -> PEQ (measured corrections) -> protective high-pass -> volume -> bass split (LR4)
//       -> excursion limiter (bass band gain from a bank of driver + passive-radiator models: the nominal box and the
//          tolerance boxes it needs to keep every box of the tolerance set within Xmax; look-ahead, hold, release)
//       -> peak limiter (look-ahead, ceiling) -> out
// Every limit is in volts at the speaker: a profile is staged for the amplifier that plays it (with_amp), the board's own
// or an external one on a measured supply rail, and the model, the excursion limiter and the ceiling follow.
// Biquads: RBJ Audio EQ Cookbook (Bristow-Johnson), Direct Form I. Box model: Small, "Passive-Radiator Loudspeaker
// Systems", JAES 22 (1974), lumped driver + box + radiator equations, mapped to z with the bilinear transform.
#include <stdint.h>
#include <stddef.h>

namespace spk {

// ---------------- biquad ----------------
enum BandType : uint8_t { BAND_OFF = 0, BAND_PEAK, BAND_LOWSHELF, BAND_HIGHSHELF, BAND_LOWPASS, BAND_HIGHPASS, BAND_ALLPASS, BAND_BANDPASS };
struct Band { BandType type; float hz, q, db; };   // shelves: q = 0.7071 is the cookbook's S = 1

struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;   // normalised (a0 = 1)
  float x1 = 0, x2 = 0, y1 = 0, y2 = 0;           // Direct Form I state: good with float at low f/fs
  inline float run(float x) {
    float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x; y2 = y1; y1 = y;
    return y;
  }
  void reset() { x1 = x2 = y1 = y2 = 0; }
  void flush();                                   // tiny states to zero (no subnormals after silence)
  void set_coeffs(const Biquad& c) { b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2; }
  double mag_db(double hz, double fs) const;      // |H(e^jw)| in dB (design checks, tests)
};
Biquad design(const Band& b, float fs);           // RBJ cookbook; BAND_OFF gives a pass-through
// Analog section (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0) -> digital, bilinear transform pre-warped at warpHz.
Biquad bilinear(double n2, double n1, double n0, double d2, double d1, double d0, double fs, double warpHz);

// ---------------- loudspeaker ----------------
struct Driver {          // Thiele-Small, SI units (datasheet values; Cms and Rms follow from Fs, Mms and Qms)
  const char* name;
  float re, bl, mms, fs, qms, sd;          // ohm, T*m, kg, Hz, -, m^2
  float xmax;                              // linear excursion, m (one way): the limiter's target (times xmaxUse)
  float xlim;                              // mechanical limit, m (one way): never to be reached
  float pRms;                              // rated continuous power, W: a sine at the ceiling stays at or under it
};
struct Radiator {        // one passive radiator without added mass
  const char* name;
  float mmp, fs, qms, sd, xmax;           // kg, Hz (free air), -, m^2, m
};
struct Profile {
  const char* id;                 // "frs5x", "nd65" (NVS key value and serial name)
  const char* board;              // "orb", "cube"
  const char* desc;
  const Driver* drv;
  const Radiator* pr;             // nullptr: closed box
  int prCount;
  float vbL;                      // net box volume, litres
  float fbHz;                     // passive-radiator box tuning (ignored for a closed box)
  // gain staging: speaker peak volts at digital full scale with the DAC volume at 0 dB, and the fixed DAC volume. The
  // table holds the board's own amplifier; with_amp() stages a profile for another one.
  float vfsPeak, dacGainDb;
  float ceilingDb;                // peak limiter ceiling, dBFS
  float xmaxUse;                  // fraction of Xmax the limiter allows (driver and radiator)
  // protection
  float hpHz; int hpOrder;        // protective Butterworth high-pass (2 or 4)
  float xoverHz;                  // bass band for the excursion limiter (Linkwitz-Riley 4)
  // music voicing: box EQ fitted at design time so model x EQ x high-pass ~ 4th-order Butterworth at targetHz
  float targetHz, maxBoostDb;
  float hpPerFb, targetPerFb;     // > 0 (radiator boxes): hpHz and targetHz follow the tuning (fbHz times this)
  float loudHz, loudSlope, loudMaxDb, loudKneeDb;   // loudness: band boost at loudHz, +slope dB per dB of attenuation
                                                    // beyond kneeDb, capped at loudMaxDb
  float musicGainDb;
  Band speech[3]; float speechGainDb;
  Band peq[6];                    // measured corrections for this board + driver (applied to both sources)
};
const Profile* find_profile(const char* board, const char* id);   // nullptr if unknown
const Profile* default_profile(const char* board);                // "frs5x" for the board
const char* profile_ids();                                         // "frs5x nd65"

// ---------------- amplifier ----------------
struct Amp {
  const char* id;                 // "int", "ext" (serial name)
  const char* name;
  float vfsPeak;                  // speaker peak volts at digital full scale
  bool dacGain;                   // the profile's DAC volume sits in this path (false: fixed gain, dacGainDb becomes 0)
  float railNominalV;             // supply the full level needs, V; 0: the rail is not measured and sets no limit
  float railK;                    // highest unclipped peak as a fraction of the rail
};
const Amp* find_amp(const char* id);                               // nullptr if unknown
// The profile staged for an amplifier on a supply rail (railV <= 0: the amplifier's nominal rail). Full scale comes from
// the amplifier. The ceiling is the lowest of the profile's own, what the rail passes without clipping and the driver's
// rated power as a sine. When the rail lowers the ceiling, the music and speech gains come down by the same amount: a
// weak supply makes the device quieter instead of pushing everything into the peak limiter.
Profile with_amp(const Profile& p, const Amp& amp, float railV);
// Half-space sound pressure level at 1 m in the model's passband (where model_at().splDb is 0) for vrms at the
// terminals: add model_at().splDb for the level at a frequency.
double passband_spl_db(const Driver& d, double vrms);

// Complex response of the model at hz (driver and radiator displacement per volt, SPL normalised to the
// mass-controlled passband = 0 dB). Used by the design, the tests and SPK? .
struct ModelPoint { double splDb, xdMmPerV, xpMmPerV; };
// A box off its nominal values: radiator moving mass, radiator and driver suspension stiffness as factors, net air
// volume in litres added. model_at() with one of these models the real box when it differs from the profile.
struct BoxTol { float prMass = 1, prStiff = 1, drvStiff = 1, dVbL = 0; };
ModelPoint model_at(const Profile& p, double hz, const BoxTol& t = BoxTol());
// The tolerance set the excursion limiter is designed for (speaker_dsp.cpp, docs/sound.md): 33 boxes, index 0 nominal.
const BoxTol* tolerance_set(int* n);
const char* tolerance_name(int i);
double box_tuning_hz(const Profile& p, const BoxTol& t = BoxTol());   // the radiators' box resonance (0: closed box)
double pr_added_mass_g(const Profile& p);      // added mass per radiator for fbHz (negative: above the bare tuning)
// Above the bare radiators' tuning the model takes their suspensions as stiffer than the sheet's: by this factor (1 at
// or below it). SPK FB and SPK VB refuse a box that needs more than PR_STIFF_MAX (tuning_supported), because a box
// that far from the sheet is more likely mis-measured or mis-built than modelled well by any one cause.
double pr_stiffness_factor(const Profile& p);
static const float PR_STIFF_MAX = 2.0f;
double bare_tuning_hz(const Profile& p);       // fbHz the bare radiators give in vbL (0: closed box)
double max_tuning_hz(const Profile& p);        // the highest fbHz tuning_supported() takes in vbL (0: closed box)
bool tuning_supported(const Profile& p);       // pr_stiffness_factor(p) <= PR_STIFF_MAX (always for a closed box)

// ---------------- design (coefficients only; computed off the audio task) ----------------
static const int EX_BANK = 4;
struct ExModel {                  // one box's displacement as filters on the signal, mm per full-scale unit
  Biquad pole;                    // 1/den2(s) (closed box: the whole model)
  Biquad drv;                     // Dp(s)/den1(s): driver displacement (times drvK)
  Biquad pr;                      // 1/den1(s): radiator displacement (times prK)
  float drvK = 0, prK = 0;
};
// The displacement filters of the profile's box, or of a tolerance variant of it, for this staging (vfsPeak, dacGainDb).
void excursion_model(ExModel& e, const Profile& p, const BoxTol& t, float fs);
struct Design {
  Profile prof = {};              // the profile with overrides and fb-derived frequencies applied
  bool valid = false;
  float fs = 48000;
  Band musicEq[2];                // the fitted box EQ (low shelf + peak)
  float fitErrDb = 0;             // rms deviation from the target over the fit band
  Biquad speechBq[3]; int speechN = 0; float speechGain = 1;
  Biquad musicBq[2]; float musicGain = 1;
  Biquad peqBq[6]; int peqN = 0;
  Biquad hpBq[2]; int hpN = 0;
  Biquad xoLp, xoAp;              // LR4 low-pass = xoLp twice; high = allpass - low
  // excursion model (mm per full-scale unit, i.e. already times vfsPeak)
  // excursion limiter (design_limiter): the bank of models it holds under xLimD / xLimP, the nominal box first
  ExModel ex[EX_BANK]; BoxTol exTol[EX_BANK]; int exIdx[EX_BANK] = {}; int exN = 0;
  float exWorst = 0;              // the design's estimate: largest share of Xmax any box of the tolerance set reaches
  bool hasPr = false;
  float xLimD = 0, xLimP = 0;     // mm
  float ceiling = 0.89f;
  Biquad loudBp;                  // loudness: band around loudHz, added with a volume-dependent weight
  int latency = 0;                // samples of look-ahead delay in the chain
};
struct Overrides {                // NVS-stored per profile (SPK FB/VB/DACGAIN/PEQ); 0 / BAND_OFF = use the profile
  float fbHz = 0, vbL = 0, dacGainDb = -1000;
  Band peq[6] = {};
  bool peqSet[6] = {};
};
Profile apply_overrides(const Profile& base, const Overrides& o);
void make_design(Design& d, const Profile& p, float fs);   // tens of ms (the box EQ fit): not on the audio task

// Device volume levels 1..10 on the P4 boards, dB before the limiters (the amplifier's gain stays fixed).
static const float VOLUME_DB[10] = { -50, -43, -36, -29, -23, -17, -12, -8, -4, 0 };

// ---------------- the running chain ----------------
enum Mode : uint8_t { MODE_FULL = 0, MODE_FLAT, MODE_RAW };   // flat: protection only; raw: peak limiter only
static const int LA_BASS = 240, LA_PEAK = 64;                  // look-ahead samples (5 ms, 1.3 ms at 48 kHz)

// Gain <= every required gain in the next W samples, then slow release (no overshoot). With a hold, the release starts
// only after the required gain has stayed above the gain for that long: a bass tone asks for its lowest gain once per
// cycle, and a gain that crept up between the peaks (the release) would let the cone overshoot at the next peak, by up
// to 2 % at 45 Hz with the 250 ms release. A hold of one period of the lowest tone keeps the gain flat on a steady tone.
class LookaheadGain {
 public:
  void init(int window, float releaseCoef, int holdMs1 = 0);   // hold in blocks of 48 samples (1 ms at 48 kHz), at most HOLD_MAX
  float push(float greq);   // greq in (0, 1]; returns the gain for the sample pushed W-1 calls ago
  float min_seen = 1;       // lowest gain since the last read (SPK?)
 private:
  static const int MAXW = LA_BASS + 1;
  int W = 1, head = 0, tail = 0, count = 0, ri = 0;
  uint32_t t = 0;
  float qv[MAXW]; uint32_t qi[MAXW];        // monotonic deque of (value, index) for the sliding minimum
  uint32_t rq[MAXW]; uint32_t sum = 0; // boxcar of the released minimum, Q20
  float r = 1, rel = 0;
 public:
  static const int HOLD_MAX = 64, HOLD_BLOCK = 48;
 private:
  float hq[HOLD_MAX];                       // the lowest required gain of each of the last hn blocks
  int hn = 0, hi = 0, hc = 0; float hBlk = 1, hMin = 1;
};

class Chain {
 public:
  void apply(const Design& d);     // new coefficients; keeps the state where it can (no click on volume or PEQ edits)
  void reset();
  void set_volume_db(float db) { volTargetDb = db; }
  void set_mode(Mode m) { mode = m; }
  Mode get_mode() const { return mode; }
  // n <= 960. speech / music may be nullptr (source silent). out gets n mono samples. Returns sum |voiced speech|.
  float process(const float* speech, const float* music, float* out, int n);
  // stats (read from another task; approximate is fine)
  float bass_gain_min(), peak_gain_min();
  float loud_db() const { return loudDb; }
  float volume_db() const { return volDbNow; }
  int latency() const { return d.latency; }
  const Design& design() const { return d; }
 private:
  Design d;
  Mode mode = MODE_FULL;
  Biquad sp[3], mu[2], peq[6], hp[2], lp1, lp2, ap;
  Biquad exS[EX_BANK][3];         // each bank model on the bass band: pole, driver, radiator
  Biquad exH[EX_BANK][2], exHp;   // each on the high band (pole, driver), and the nominal radiator on it
  Biquad loud;
  float loudDb = 0, loudG = 1, loudGTarget = 1;
  float volTargetDb = -20, volDbNow = -200, vol = 0, volTarget = 0;
  bool speechOn = false, musicOn = false;
  LookaheadGain bassLim, peakLim;
  float loD[LA_BASS], hiD[LA_BASS]; int bdi = 0;
  float pkD[LA_PEAK]; int pdi = 0;
  void update_loudness();
};

}  // namespace spk
