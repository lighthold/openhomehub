// Output-side timing (SPEC 5.5, 5.7): the anchor maths, a variable-ratio polyphase windowed-sinc resampler
// (stereo, float) and the PI drift controller that steers its ratio.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace ap {

// "Frame rtp plays when clock `clockId` reads masterNs."
struct Anchor {
  bool valid = false;
  uint32_t rtp = 0;
  int64_t masterNs = 0;
  uint64_t clockId = 0;
};

// Local time at which frame F is heard, given the anchor's local time (master time minus offset).
inline int64_t frame_local_time(uint32_t F, uint32_t anchorRtp, int64_t anchorLocalNs, int sampleRate) {
  return anchorLocalNs + (int64_t)((double)(int32_t)(F - anchorRtp) * 1e9 / sampleRate);
}
// Fractional frame that should be heard at local time T: rtpA + (T - anchorLocal) * sr (relative to anchorRtp).
inline double frame_at_local(int64_t T, int64_t anchorLocalNs, int sampleRate) {
  return (double)(T - anchorLocalNs) * sampleRate / 1e9;
}

class Resampler {
 public:
  static const int kTaps = 16;      // per phase
  static const int kPhases = 32;
  Resampler();
  void reset();                      // clears history; next input starts a new stream
  // step = input frames per output frame (sr_in / sr_out * (1 + eps)).
  void set_step(double step) { step_ = step; }
  double step() const { return step_; }
  // Pushes input frames (interleaved stereo int16) into the history. Returns how many were taken (it holds up to
  // kHistory frames; call produce() to drain).
  size_t push(const int16_t* in, size_t frames);
  void push_silence(size_t frames);
  // Produces up to maxOut output frames (interleaved stereo float, nominal range +-32768). Returns frames written.
  size_t produce(float* out, size_t maxOut);
  // Input frames buffered beyond what the next output needs.
  double available() const { return count_ - pos_ - kTaps; }
  // Stream position (in input frames since reset(), fractional) of the next output frame. reset() pre-fills
  // kTaps/2 - 1 zero frames so that position 0 is the first frame pushed.
  double read_position() const { return consumed_ + pos_; }
  // Drops `frames` whole input frames (re-seek forward).
  void skip(double frames);

 private:
  static const int kHistory = 4096;
  float coef_[kPhases + 1][kTaps];
  float buf_[2 * (kHistory + kTaps)];   // interleaved stereo
  int count_ = 0;                        // frames in buf_
  double pos_ = 0;                       // read position within buf_ (frame index of the filter's first tap)
  double consumed_ = 0;                  // frames dropped from the front of buf_ since reset
  double step_ = 1.0;
  void compact();
};

// PI controller (SPEC 5.7): error e in seconds (positive = we play late, i.e. the frame we output should have played
// already) to a ratio correction eps; the resampler step is base * (1 + eps).
class DriftController {
 public:
  void reset() { integral_ = 0; eps_ = 0; }
  double update(double errorSec, double dtSec);
  double eps() const { return eps_; }
  double kp = 0.5;        // 1/s: a 1 ms error is corrected over about 2 s
  double ki = 0.0625;     // 1/s^2: kp^2/4, critically damped (time constant 4 s)
  double maxIntegral = 300e-6;
  double maxEps = 1000e-6;

 private:
  double integral_ = 0, eps_ = 0;
};

}  // namespace ap
