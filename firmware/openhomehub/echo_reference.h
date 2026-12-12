// The ES8311 and optional TAS2780 share a clock with the ES7210. Keep playback and capture aligned on that bus.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace echo {
template<int Slots>
inline void put_frame(int16_t* frame, int16_t sample) {
  static_assert(Slots == 2 || Slots == 4);
  for (int k = 0; k < Slots; k++) frame[k] = (k % (Slots / 2) == 0) ? sample : 0;
}

// In ES7210 I2S TDM mode the serial order is MIC1, MIC3 (DAC loopback), MIC2, MIC4.
inline uint16_t extract(const int16_t* tdm, size_t frames, int16_t* pair) {
  int peak = 0;
  for (size_t i = 0; i < frames; i++) {
    pair[2 * i] = tdm[4 * i];
    pair[2 * i + 1] = tdm[4 * i + 1];
    int v = pair[2 * i + 1];
    int mag = v < 0 ? -v : v;
    if (mag > peak) peak = mag;
  }
  return (uint16_t)peak;
}

// The external amplifier receives the same PCM directly. Its reference still comes through the ES8311.
inline bool available(bool codecsReady, bool dacUnmuted, bool external, bool restarting, bool shutDown) {
  return codecsReady && dacUnmuted && (!external || (!restarting && !shutDown));
}

enum class Path { Quiet, Missing, Clipped, Cancel };

class PlaybackReference {
 public:
  // Keep the filter running through short pauses and the room's decay, but never train it on a clipped reference.
  Path update(uint32_t nowMs, bool ready, bool playing, uint16_t mean, bool clipped) {
    if (!ready) {
      active_ = false;
      return Path::Quiet;
    }
    if (playing && !clipped && mean >= 8) {
      lastSignal_ = nowMs;
      active_ = true;
    }
    if (active_ && nowMs - lastSignal_ >= 500) active_ = false;
    if (clipped && (playing || active_)) {
      active_ = false;
      return Path::Clipped;
    }
    if (active_) return Path::Cancel;
    return playing ? Path::Missing : Path::Quiet;
  }
 private:
  uint32_t lastSignal_ = 0;
  bool active_ = false;
};
}  // namespace echo
