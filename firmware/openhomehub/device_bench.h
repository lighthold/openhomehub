// USB measurements are opt-in. The microphone, wake and loop tasks share one sampling interval.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

struct BenchCounters {
  uint32_t start = 0, micFrames = 0, micDrops = 0, speakerDrops = 0, wakeDrops = 0;
  uint32_t wakeFrames = 0, wakeMax = 0, loopMax = 0, displayMax = 0, turns = 0, firstAudioMax = 0;
  uint32_t thinking = 0;
  bool waiting = false, speaking = false;

  void state(const char* name, uint32_t now) {
    speaking = !strcmp(name, "speaking");
    if (speaking) return;
    waiting = !strcmp(name, "thinking");
    thinking = now;
  }
  void audio(uint32_t now) {
    if (!waiting || !speaking) return;
    waiting = false;
    ++turns;
    peak(firstAudioMax, now - thinking);
  }
  static void peak(uint32_t& value, uint32_t sample) {
    if (sample > value) value = sample;
  }
};

#ifdef ARDUINO
#include <Arduino.h>
namespace bench {
extern std::atomic<bool> active;
extern portMUX_TYPE lock;
extern BenchCounters counters;

template<class Update> void record(Update update) {
  if (!active.load(std::memory_order_relaxed)) return;
  portENTER_CRITICAL(&lock);
  update(counters);
  portEXIT_CRITICAL(&lock);
}
bool command(const String& cmd);
}
#endif
