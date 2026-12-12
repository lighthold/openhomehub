// Both mini cases use the BF 32 in nearly the same volume. Keep their filters independent of I2S for host tests.
#pragma once
#include <math.h>

namespace mini {
// RBJ-cookbook biquads in transposed direct form II.
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
  float step(float x) {
    float y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
  }
  static Biquad make(float b0, float b1, float b2, float a0, float a1, float a2) {
    Biquad q;
    q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0;
    return q;
  }
  static Biquad highpass(float fs, float hz, float qf) {
    float w = 2 * (float)M_PI * hz / fs, c = cosf(w), al = sinf(w) / (2 * qf);
    return make((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
  }
  static Biquad peak(float fs, float hz, float qf, float db) {
    float A = powf(10, db / 40), w = 2 * (float)M_PI * hz / fs, c = cosf(w), al = sinf(w) / (2 * qf);
    return make(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
  }
  static Biquad highshelf(float fs, float hz, float db) {   // shelf slope 1
    float A = powf(10, db / 40), w = 2 * (float)M_PI * hz / fs, c = cosf(w);
    float k = 2 * sqrtf(A) * sinf(w) / 2 * sqrtf(2.0f);
    return make(A * ((A + 1) + (A - 1) * c + k), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - k),
                (A + 1) - (A - 1) * c + k, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - k);
  }
};

// The minis' 32 mm driver sits in a 23–24 ml sealed box: resonance near 400 Hz with a Q around 1.7, so the response
// bulges ~5 dB at 440 Hz and falls away below ~270 Hz. A 200 Hz high-pass keeps the cone from what it cannot play, a
// -5 dB dip flattens the bulge, and +6 dB above 2.8 kHz keeps speech clear.
struct Voicing {
  Biquad cut, bulge, presence;
  void design(float fs) {
    cut = Biquad::highpass(fs, 200, 0.7071f);
    bulge = Biquad::peak(fs, 440, 1.7f, -5);
    presence = Biquad::highshelf(fs, 2800, 6);
  }
  float speech(float x) { return presence.step(bulge.step(cut.step(x))) * 0.6f; }
  float music(float x) { return bulge.step(cut.step(x)); }
};
}  // namespace mini
