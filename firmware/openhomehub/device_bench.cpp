// Take a consistent snapshot before formatting the USB reply, outside the audio tasks' critical section.
#include "device_bench.h"
#include "config.h"
#include "hub.h"
#include "wake_store.h"
#include <esp_heap_caps.h>

namespace bench {
std::atomic<bool> active{false};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
BenchCounters counters;

bool command(const String& cmd) {
  if (cmd == "BENCH RESET") {
    portENTER_CRITICAL(&lock);
    counters = {};
    counters.start = millis();
    active = true;
    portEXIT_CRITICAL(&lock);
    Serial.println("[bench] reset");
  } else if (cmd == "BENCH STOP") {
    active = false;
    Serial.println("[bench] stopped");
  } else if (cmd == "BENCH?") {
    if (!active) { Serial.println("[bench] inactive"); return true; }
    BenchCounters c;
    record([&](const BenchCounters& current) { c = current; });
    const uint32_t elapsed = millis() - c.start;
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    multi_heap_info_t heap;
    heap_caps_get_info(&heap, caps);
    uint32_t models = 0;
#if !WAKE_ESPSR
    models = wake_store_fingerprint();
#endif
    Serial.printf("[bench] {\"board\":\"%s\",\"fw\":\"%s\",\"models\":\"%08x\",\"hub\":%s,\"ms\":%u,"
                  "\"mic_frames\":%u,\"mic_drops\":%u,\"speaker_drops\":%u,\"wake_drops\":%u,"
                  "\"wake_frames\":%u,\"wake_max_us\":%u,\"loop_max_us\":%u,\"display_max_us\":%u,"
                  "\"turns\":%u,\"first_audio_max_ms\":%u,\"heap_free\":%u,\"heap_largest\":%u,\"psram_free\":%u}\n",
                  BOARD_NAME, FW_VERSION, (unsigned)models, hub_thread_running() ? "true" : "false", (unsigned)elapsed,
                  (unsigned)c.micFrames, (unsigned)c.micDrops, (unsigned)c.speakerDrops, (unsigned)c.wakeDrops,
                  (unsigned)c.wakeFrames, (unsigned)c.wakeMax, (unsigned)c.loopMax, (unsigned)c.displayMax,
                  (unsigned)c.turns, (unsigned)c.firstAudioMax, (unsigned)heap.total_free_bytes,
                  (unsigned)heap.largest_free_block, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  } else return false;
  return true;
}
}
