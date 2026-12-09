#pragma once
// The start of a wake-word turn (audio.cpp, wake_tflm.cpp): the last moments of the microphone, kept all the time, and
// where in them the firing model's score began to rise. Plain C++ with no Arduino calls, so preroll_host/ tests it on
// the Mac.
//
// Why: the detector fires only once the mean of its last few scores reaches the cutoff, 50-380 ms after the name ended
// (measured with okay_nabu and 18 voices, relay/src/preroll.ts), and a command said straight after the name has begun
// by then. Streaming from the detection lost the start of it. The device now sends the 1.5 s before the detection
// first, and says how long before the detection its model's score rose; the relay starts the command there.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A ring of the newest `capacity` samples. Written by one task, read by another under the caller's lock.
class PreRollRing {
 public:
  void attach(int16_t* buffer, size_t capacity) {
    buf_ = buffer;
    cap_ = capacity;
    head_ = filled_ = 0;
  }
  size_t size() const { return filled_; }
  void write(const int16_t* samples, size_t n) {
    if (!buf_ || !cap_) return;
    if (n >= cap_) {                              // more than fits: only the newest
      samples += n - cap_;
      n = cap_;
    }
    size_t first = n < cap_ - head_ ? n : cap_ - head_;
    memcpy(buf_ + head_, samples, first * sizeof(int16_t));
    memcpy(buf_, samples + first, (n - first) * sizeof(int16_t));
    head_ = (head_ + n) % cap_;
    filled_ = filled_ + n < cap_ ? filled_ + n : cap_;
  }
  // Hands the samples to `sink(const int16_t*, size_t)` oldest first, in at most two pieces; returns how many.
  template <class Sink>
  size_t read(Sink&& sink) const {
    if (!filled_) return 0;
    size_t start = (head_ + cap_ - filled_) % cap_;
    size_t first = filled_ < cap_ - start ? filled_ : cap_ - start;
    sink(buf_ + start, first);
    if (filled_ > first) sink(buf_, filled_ - first);
    return filled_;
  }
  void clear() { head_ = filled_ = 0; }

 private:
  int16_t* buf_ = nullptr;
  size_t cap_ = 0, head_ = 0, filled_ = 0;
};

// A model's raw scores (0..255, one per run), newest last in a ring of kRawRuns.
class ScoreTrail {
 public:
  static constexpr int kRawRuns = 64;             // about 1.9 s at a run every 30 ms
  void push(uint8_t score) {
    runs_[next_] = score;
    next_ = (next_ + 1) % kRawRuns;
    if (count_ < kRawRuns) count_++;
  }
  void clear() { next_ = count_ = 0; }
  // How many runs before the newest the stretch of scores that led to a detection began: walking back from the newest
  // run while the run before (or the one before that: one dip is allowed) scored at least half the cutoff. 0 when the
  // newest run alone did it.
  int rise_runs(uint8_t cutoff) const {
    int half = (cutoff + 1) / 2, j = count_ - 1;
    while (j > 0 && (at(j - 1) >= half || (j > 1 && at(j - 2) >= half))) j--;
    return count_ ? count_ - 1 - j : 0;
  }

 private:
  uint8_t at(int i) const { return runs_[(next_ - count_ + i + kRawRuns) % kRawRuns]; }   // i: 0 = oldest kept
  uint8_t runs_[kRawRuns] = {0};
  int next_ = 0, count_ = 0;
};
