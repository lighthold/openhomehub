#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "resampler.h"
#include <math.h>
#include <string.h>

namespace ap {

static const double kPi = 3.14159265358979323846;
static const double kCutoff = 0.90;   // of the input Nyquist frequency: we only ever upsample (44.1 -> 48) or keep 48

Resampler::Resampler() {
  // coef_[p][k] = h(kTaps/2 - 1 + p/kPhases - k): windowed sinc evaluated at the distance between tap k and the
  // interpolation point; each phase normalised to unity DC gain.
  for (int p = 0; p <= kPhases; p++) {
    double frac = (double)p / kPhases, sum = 0;
    for (int k = 0; k < kTaps; k++) {
      double d = kTaps / 2 - 1 + frac - k;                 // in [-kTaps/2, kTaps/2]
      double x = kCutoff * d;
      double sinc = fabs(x) < 1e-9 ? 1.0 : sin(kPi * x) / (kPi * x);
      double w = (d + kTaps / 2.0) / kTaps;                // 0..1 across the window
      double win = 0.42 - 0.5 * cos(2 * kPi * w) + 0.08 * cos(4 * kPi * w);   // Blackman
      coef_[p][k] = (float)(sinc * win);
      sum += sinc * win;
    }
    for (int k = 0; k < kTaps; k++) coef_[p][k] = (float)(coef_[p][k] / sum);
  }
  reset();
}

void Resampler::reset() {
  count_ = kTaps / 2 - 1;   // zero lead-in so that stream frame 0 is the first output
  memset(buf_, 0, sizeof(float) * 2 * count_);
  pos_ = 0;
  consumed_ = 0;
}

void Resampler::compact() {
  int drop = (int)floor(pos_);
  if (drop > count_) drop = count_;
  if (drop <= 0) return;
  memmove(buf_, buf_ + 2 * drop, sizeof(float) * 2 * (count_ - drop));
  count_ -= drop;
  pos_ -= drop;
  consumed_ += drop;
}

size_t Resampler::push(const int16_t* in, size_t frames) {
  compact();
  // Frames the read position has already skipped past are dropped right away (after skip()).
  size_t space = (size_t)(kHistory + kTaps - count_);
  size_t n = frames < space ? frames : space;
  float* d = buf_ + 2 * count_;
  for (size_t i = 0; i < 2 * n; i++) d[i] = in[i];
  count_ += (int)n;
  return n;
}

void Resampler::push_silence(size_t frames) {
  while (frames > 0) {
    compact();
    size_t space = (size_t)(kHistory + kTaps - count_);
    if (!space) return;
    size_t n = frames < space ? frames : space;
    memset(buf_ + 2 * count_, 0, sizeof(float) * 2 * n);
    count_ += (int)n;
    frames -= n;
  }
}

size_t Resampler::produce(float* out, size_t maxOut) {
  size_t n = 0;
  while (n < maxOut) {
    int i0 = (int)floor(pos_);
    if (i0 < 0 || i0 + kTaps > count_) break;
    double fp = (pos_ - i0) * kPhases;
    int p = (int)fp;
    float a = (float)(fp - p);
    const float* c0 = coef_[p];
    const float* c1 = coef_[p + 1];
    const float* x = buf_ + 2 * i0;
    float l = 0, r = 0;
    for (int k = 0; k < kTaps; k++) {
      float c = c0[k] + a * (c1[k] - c0[k]);
      l += c * x[2 * k];
      r += c * x[2 * k + 1];
    }
    out[2 * n] = l;
    out[2 * n + 1] = r;
    n++;
    pos_ += step_;
  }
  if (pos_ > kHistory / 2) compact();
  return n;
}

void Resampler::skip(double frames) {
  if (frames <= 0) return;
  pos_ += frames;
  compact();
  if (pos_ >= count_) {          // skipped past everything we hold: the rest is dropped from future input
    consumed_ += count_;
    pos_ -= count_;
    count_ = 0;
    // pos_ > 0 now means "ignore that many frames of the next input": produce() waits until they have arrived
  }
}

double DriftController::update(double e, double dt) {
  integral_ += ki * e * dt;
  if (integral_ > maxIntegral) integral_ = maxIntegral;
  if (integral_ < -maxIntegral) integral_ = -maxIntegral;
  eps_ = kp * e + integral_;
  if (eps_ > maxEps) eps_ = maxEps;
  if (eps_ < -maxEps) eps_ = -maxEps;
  return eps_;
}

}  // namespace ap
#endif
