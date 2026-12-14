// Wake words on the device: microWakeWord streaming models (one per bot, relay/src/bots.ts), several at once, run by
// TensorFlow Lite Micro (the ESP_TF library). wake_store.cpp loads the models from the "model" flash partition, or
// takes new ones from the relay, and passes each to wake_engine_add() with its slot number.
//
// The pipeline: 16 kHz mono PCM arrives through a stream buffer from the audio task. One TFLM audio frontend turns it
// into 40 log-mel features every 10 ms with the settings microWakeWord's training uses (pymicro-features: 30 ms
// windows, 125-7500 Hz, noise reduction, PCAN, log scale), so the models see on the device what they saw in training.
// Each model collects `stride` feature rows in its input tensor, runs once, and its uint8 output goes into a short
// history; when the history's mean reaches the model's cutoff, that slot fires. Every model has its own interpreter,
// tensor arena and resource variables (its streaming state) in PSRAM.
// Echo guard: on the minis the engine also listens while the device speaks (the echo canceller takes the device's
// own voice out first, audio.cpp), and what the canceller leaves can sound enough like a wake word to cut a reply
// off. While the device hears itself (audio.cpp calls wake_engine_set_echo), no model fires during the first
// WAKE_ECHO_HOLD_MS (the canceller is still adapting at the start of a sound, so most echo is left then), and after
// that a model needs its cutoff plus WAKE_ECHO_GAP_PCT of the way from its cutoff to 1.0 (a cutoff of 0.97 becomes
// 0.985 at 50 %). Tune both on the board: README_BUILD.md, "Wake word".
// Each model keeps its last raw scores (preroll.h ScoreTrail); a detection records when its audio was heard and how
// long before it the score began to rise, for the pre-roll the turn starts with (relay/src/preroll.ts).
// The stop word: one more slot past the bots' (kStopSlot) holds the firmware's own "Stopp"/"stop" model (stop_model.h,
// enabled on the minis). It runs only while wake_engine_set_stop(true) (the device speaks or an
// alarm rings) and fires its own callback instead of a wake word's.
// Not built with WAKE_ESPSR=1 (esp-sr's WakeNet in audio.cpp instead).
#include "config.h"
#include "device_bench.h"
#if !WAKE_ESPSR
#include "wake_engine.h"
#include <esp_rom_crc.h>
#include <Arduino.h>
#include <ESP_TF.h>
#include <atomic>
#include <new>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "preroll.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "tensorflow/lite/experimental/microfrontend/lib/frontend.h"
#include "tensorflow/lite/experimental/microfrontend/lib/frontend_util.h"
#include "tensorflow/lite/micro/micro_allocator.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_resource_variable.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace {

constexpr int kRate = 16000;
constexpr int kMel = 40;                          // features per 10 ms row
constexpr float kMelToFloat = 0.0390625f;         // pymicro-features' scale from the frontend's uint16 to float
constexpr int kHistoryMax = 20;                   // longest probability history a manifest may ask for
constexpr uint32_t kQuietAfterFireMs = 2000;      // no model fires again this soon
constexpr size_t kArenaSlack = 8 * 1024;          // on top of the manifest's arena size: the interpreter's own tables
constexpr size_t kArenaUnknown = 64 * 1024;       // a manifest without an arena size
constexpr size_t kStateArena = 2 * 1024;          // resource variables (the streaming layers' state)
constexpr int kStateVariables = 20;
constexpr size_t kPcmBufferBytes = kRate * sizeof(int16_t);   // 1 s
constexpr int kStopSlot = WAKE_MAX_MODELS;        // the stop word's slot, after the bots' ones
#ifndef WAKE_ECHO_HOLD_MS
#define WAKE_ECHO_HOLD_MS 700
#endif
#ifndef WAKE_ECHO_GAP_PCT
#define WAKE_ECHO_GAP_PCT 50
#endif

uint8_t* psram(size_t bytes) { return (uint8_t*)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// One wake word's model and its running state.
class Detector {
 public:
  int slot;
  uint8_t threshold;                              // fires when the mean of `history` (0..255) reaches it
  float recent = 0;
  uint32_t peakSum = 0, runs = 0;
  unsigned scale() const { return 255 * historyLen_; }
  uint32_t invokeUs = 0;

  Detector(int slot_, uint8_t* flatbuffer, uint8_t threshold_, int history)
      : slot(slot_), threshold(threshold_), model_(flatbuffer), historyLen_(constrain(history, 1, kHistoryMax)) {}
  ~Detector() {
    delete interpreter_;
    heap_caps_free(arena_);
    heap_caps_free(stateArena_);
    heap_caps_free(model_);
  }

  // Builds the interpreter; nullptr on success, else the reason for wake_engine_add().
  const char* start(const tflite::MicroOpResolver& ops, size_t arenaBytes) {
    arenaBytes_ = arenaBytes;
    arena_ = psram(arenaBytes);
    stateArena_ = psram(kStateArena);
    if (!arena_ || !stateArena_) return "no_memory";
    auto* stateAlloc = tflite::MicroAllocator::Create(stateArena_, kStateArena);
    if (!stateAlloc) return "no_memory";
    auto* state = tflite::MicroResourceVariables::Create(stateAlloc, kStateVariables);
    if (!state) return "no_memory";
    interpreter_ = new (std::nothrow) tflite::MicroInterpreter(tflite::GetModel(model_), ops, arena_, arenaBytes, state);
    if (!interpreter_) return "no_memory";
    if (interpreter_->AllocateTensors() != kTfLiteOk) return "no_arena";
    const TfLiteTensor* in = interpreter_->input(0);
    const TfLiteTensor* out = interpreter_->output(0);
    bool shapeOk = in->type == kTfLiteInt8 && in->dims->size == 3 && in->dims->data[2] == kMel;
    if (!shapeOk || out->type != kTfLiteUInt8) return "bad_io";
    rowsPerRun_ = in->dims->data[1];
    inScale_ = in->params.scale;
    inZeroPoint_ = in->params.zero_point;
    settle();
    return nullptr;
  }

  // After a pause (or a detection) the streaming state is stale: forget the history and skip a few runs.
  void settle() {
    memset(history_, 0, sizeof history_);
    trail_.clear();
    skipRuns_ = historyLen_ * 4;
  }
  // How long before its newest run the score that fired began to rise, in ms.
  uint32_t rise_ms() const { return (uint32_t)trail_.rise_runs(threshold) * rowsPerRun_ * 10; }
  void clear_history() { memset(history_, 0, sizeof history_); }

  // Adds one feature row; true when the model ran and has a fresh mean in `recent`.
  bool push(const uint16_t* mel) {
    int8_t* row = interpreter_->input(0)->data.int8 + rowsFilled_ * kMel;
    for (int i = 0; i < kMel; i++) {
      long q = lroundf(mel[i] * kMelToFloat / inScale_) + inZeroPoint_;
      row[i] = (int8_t)constrain(q, -128L, 127L);
    }
    if (++rowsFilled_ < rowsPerRun_) return false;
    rowsFilled_ = 0;
    uint32_t t = micros();
    if (interpreter_->Invoke() != kTfLiteOk) return false;
    invokeUs = micros() - t;
    history_[next_] = interpreter_->output(0)->data.uint8[0];
    trail_.push(history_[next_]);
    next_ = (next_ + 1) % historyLen_;
    if (skipRuns_ > 0) { skipRuns_--; return false; }
    uint32_t total = 0;
    for (int i = 0; i < historyLen_; i++) total += history_[i];
    meanRaw_ = (float)total / historyLen_;
    recent = meanRaw_ / 255.f;
    peakSum = max(peakSum, total);
    ++runs;
    return true;
  }
  // gapPct: how far the cutoff moves towards 255 (the echo guard); 0 normally.
  bool over_threshold(int gapPct) const { return meanRaw_ >= threshold + (255 - threshold) * gapPct / 100.f; }

  void log_loaded(size_t bytes) const {
    Serial.printf("[wake] slot %d: %u bytes, %d rows per run, arena %u of %u used, cutoff %u/255, window %d\n", slot,
                  (unsigned)bytes, rowsPerRun_, (unsigned)interpreter_->arena_used_bytes(), (unsigned)arenaBytes_,
                  threshold, historyLen_);
  }

 private:
  uint8_t* model_;                                // TFLM reads the flatbuffer for as long as the model runs
  uint8_t* arena_ = nullptr;
  uint8_t* stateArena_ = nullptr;
  size_t arenaBytes_ = 0;
  tflite::MicroInterpreter* interpreter_ = nullptr;
  int historyLen_;
  uint8_t history_[kHistoryMax] = {0};
  ScoreTrail trail_;
  int next_ = 0, rowsPerRun_ = 3, rowsFilled_ = 0, skipRuns_ = 0;
  float inScale_ = 1.f, meanRaw_ = 0;
  int inZeroPoint_ = 0;
};

// The operators microWakeWord's streaming models use.
const tflite::MicroOpResolver& op_resolver() {
  static tflite::MicroMutableOpResolver<20> ops;
  static bool filled = false;
  if (!filled) {
    ops.AddCallOnce(); ops.AddVarHandle(); ops.AddReadVariable(); ops.AddAssignVariable();
    ops.AddReshape(); ops.AddStridedSlice(); ops.AddConcatenation(); ops.AddPack(); ops.AddSplitV(); ops.AddPad();
    ops.AddConv2D(); ops.AddDepthwiseConv2D(); ops.AddFullyConnected(); ops.AddAveragePool2D(); ops.AddMaxPool2D();
    ops.AddMul(); ops.AddAdd(); ops.AddMean(); ops.AddLogistic(); ops.AddQuantize();
    filled = true;
  }
  return ops;
}

// Fill the frontend with pymicro-features' settings.
bool make_frontend(FrontendState* fe) {
  FrontendConfig cfg;
  FrontendFillConfigWithDefaults(&cfg);
  cfg.window.size_ms = 30;
  cfg.window.step_size_ms = 10;
  cfg.filterbank.num_channels = kMel;
  cfg.filterbank.lower_band_limit = 125.0;
  cfg.filterbank.upper_band_limit = 7500.0;
  cfg.noise_reduction.smoothing_bits = 10;
  cfg.noise_reduction.even_smoothing = 0.025;
  cfg.noise_reduction.odd_smoothing = 0.06;
  cfg.noise_reduction.min_signal_remaining = 0.05;
  cfg.pcan_gain_control.enable_pcan = 1;
  cfg.pcan_gain_control.strength = 0.95;
  cfg.pcan_gain_control.offset = 80.0;
  cfg.pcan_gain_control.gain_bits = 21;
  cfg.log_scale.enable_log = 1;
  cfg.log_scale.scale_shift = 6;
  return FrontendPopulateState(&cfg, fe, kRate) != 0;
}

// Shared by the wake task and the loop task (which adds, removes and tunes models).
struct {
  void (*onFire)(int slot) = nullptr;
  void (*onStop)() = nullptr;
  StreamBufferHandle_t pcm = nullptr;
  SemaphoreHandle_t lock = nullptr;               // guards `slots`
  Detector* slots[WAKE_MAX_MODELS + 1] = {nullptr};   // the bots' models, then the stop word's
  FrontendState frontend{};
  std::atomic<bool> listening{false};             // off during a turn; the app turns it back on
  std::atomic<bool> justResumed{false};
  std::atomic<bool> tuning{false};                // WAKETEST: never fire, print each word's peak instead
  uint32_t quietUntil = 0;
  std::atomic<bool> echo{false};                  // the device hears itself (audio.cpp)
  std::atomic<uint32_t> echoSince{0};             // millis() when it started
  std::atomic<uint32_t> echoHoldMs{WAKE_ECHO_HOLD_MS};
  std::atomic<int> echoGapPct{WAKE_ECHO_GAP_PCT};
  std::atomic<bool> stopOn{false};                // the stop word may fire (the device speaks, an alarm rings)
  std::atomic<bool> stopJustOn{false};
  std::atomic<int64_t> lastFeedUs{0};             // when the newest sample in `pcm` was fed
  std::atomic<int64_t> fireUs{0};                 // when the audio of the last detection was heard
  std::atomic<uint32_t> fireRiseMs{0};            // how long before it the firing model's score began to rise
} eng;

struct Locked {
  Locked() { xSemaphoreTake(eng.lock, portMAX_DELAY); }
  ~Locked() { xSemaphoreGive(eng.lock); }
};

// WAKETEST: one line per utterance and model with the highest mean it reached (from 0.10 up, done when it halves).
void tuning_report(const Detector& d) {
  static float peak[WAKE_MAX_MODELS + 1] = {0};
  float& p = peak[d.slot];
  p = max(p, d.recent);
  if (p >= 0.10f && d.recent < p * 0.5f) {
    Serial.printf("[wake] slot %d event peak %.3f%s\n", d.slot, p, eng.echo.load() ? " (while it speaks)" : "");
    p = 0;
  }
}

// Runs one feature row through every model; the slot that fires, or -1.
int run_models(const uint16_t* mel) {
  int fired = -1;
  bool mayFire = eng.listening.load() && !eng.tuning.load() && (int32_t)(millis() - eng.quietUntil) >= 0;
  bool echo = eng.echo.load();
  if (echo && millis() - eng.echoSince.load() < eng.echoHoldMs.load()) mayFire = false;
  int gap = echo ? eng.echoGapPct.load() : 0;
  for (Detector* d : eng.slots) {
    if (!d || (d->slot == kStopSlot && !eng.stopOn.load()) || !d->push(mel)) continue;
    if (eng.tuning.load()) tuning_report(*d);
    else if (fired < 0 && mayFire && d->over_threshold(gap)) fired = d->slot;
  }
  return fired;
}

void wake_task(void*) {
  int16_t block[160];                             // 10 ms
  for (;;) {
    size_t n = xStreamBufferReceive(eng.pcm, block, sizeof block, portMAX_DELAY) / sizeof(int16_t);
    int fired = -1;
    {
      Locked guard;
      if (eng.justResumed.exchange(false))
        for (Detector* d : eng.slots) if (d) d->settle();
      if (eng.stopJustOn.exchange(false) && eng.slots[kStopSlot]) eng.slots[kStopSlot]->settle();
      size_t used = 0;
      for (; used < n && fired < 0;) {
        size_t took = 0;
        FrontendOutput mel = FrontendProcessSamples(&eng.frontend, block + used, n - used, &took);
        used += took;
        if (mel.size) {
          const bool measure = bench::active;
          uint32_t start = measure ? micros() : 0;
          fired = run_models(mel.values);
          if (measure) {
            uint32_t elapsed = micros() - start;
            bench::record([&](BenchCounters& c) { ++c.wakeFrames; c.peak(c.wakeMax, elapsed); });
          }
        }
      }
      if (fired >= 0) {
        // The detection's place in the audio: the newest sample fed, less what is still waiting behind it.
        size_t behind = xStreamBufferBytesAvailable(eng.pcm) / sizeof(int16_t) + (n - used);
        eng.fireUs = eng.lastFeedUs.load() - (int64_t)behind * 1000000 / kRate;
        eng.fireRiseMs = eng.slots[fired]->rise_ms();
        Serial.printf("[wake] slot %d detected (rose %lu ms before)\n", fired, (unsigned long)eng.fireRiseMs.load());
        eng.quietUntil = millis() + kQuietAfterFireMs;
        eng.listening = false;                    // until the turn is over
        for (Detector* d : eng.slots) if (d) d->clear_history();
      }
    }
    if (fired == kStopSlot) {
      if (eng.onStop) eng.onStop();
    } else if (fired >= 0 && eng.onFire) {
      eng.onFire(fired);
    }
  }
}

}  // namespace

bool wake_engine_begin(void (*onFire)(int slot)) {
  eng.onFire = onFire;
  eng.lock = xSemaphoreCreateMutex();
  if (!eng.lock || !make_frontend(&eng.frontend)) return false;
  auto* storage = (uint8_t*)heap_caps_malloc(kPcmBufferBytes + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  auto* control = (StaticStreamBuffer_t*)heap_caps_malloc(sizeof(StaticStreamBuffer_t), MALLOC_CAP_INTERNAL);
  if (!storage || !control) return false;
  eng.pcm = xStreamBufferCreateStatic(kPcmBufferBytes + 1, sizeof(int16_t), storage, control);
  if (xTaskCreatePinnedToCore(wake_task, "wake", 8192, nullptr, 3, nullptr, 0) != pdPASS) return false;
  eng.listening = true;
  return true;
}

const char* wake_engine_add(int slot, uint8_t* data, size_t len, uint8_t cutoff, uint8_t window, uint32_t arenaBytes) {
  if (slot < 0 || slot > kStopSlot) { heap_caps_free(data); return "bad_slot"; }
  flatbuffers::Verifier check(data, len);
  if (!tflite::VerifyModelBuffer(check)) { heap_caps_free(data); return "bad_model"; }
  if (tflite::GetModel(data)->version() != TFLITE_SCHEMA_VERSION) { heap_caps_free(data); return "bad_schema"; }
  if (arenaBytes > SIZE_MAX - kArenaSlack) { heap_caps_free(data); return "no_arena"; }
  auto* d = new (std::nothrow) Detector(slot, data, cutoff, window);
  if (!d) { heap_caps_free(data); return "no_memory"; }
  if (const char* why = d->start(op_resolver(), arenaBytes ? arenaBytes + kArenaSlack : kArenaUnknown)) {
    delete d;
    return why;
  }
  d->log_loaded(len);
  Detector* replaced;
  {
    Locked guard;
    replaced = eng.slots[slot];
    eng.slots[slot] = d;
  }
  delete replaced;
  return nullptr;
}

void wake_engine_remove(int slot) {
  if (slot < 0 || slot > kStopSlot || !eng.lock) return;
  Detector* d;
  {
    Locked guard;
    d = eng.slots[slot];
    eng.slots[slot] = nullptr;
  }
  if (d) Serial.printf("[wake] slot %d removed\n", slot);
  delete d;
}

int wake_engine_count() {
  int n = 0;
  for (int i = 0; i < WAKE_MAX_MODELS; i++) n += eng.slots[i] != nullptr;
  return n;
}

void wake_engine_feed(const int16_t* mono, size_t n) {
  if (!eng.pcm || !eng.listening.load()) return;
  size_t sent = xStreamBufferSend(eng.pcm, mono, n * sizeof(int16_t), 0);
  if (sent < n * sizeof(int16_t))
    bench::record([&](BenchCounters& c) { c.wakeDrops += n - sent / sizeof(int16_t); });
  eng.lastFeedUs = esp_timer_get_time();
}

bool wake_engine_last_fire(int64_t* atUs, uint32_t* riseMs) {
  if (!eng.fireUs.load()) return false;
  *atUs = eng.fireUs.load();
  *riseMs = eng.fireRiseMs.load();
  return true;
}

void wake_engine_set_stop_callback(void (*onStop)()) { eng.onStop = onStop; }

void wake_engine_set_stop(bool on) {
  if (!on) eng.stopOn = false;
  else if (!eng.stopOn.exchange(true)) eng.stopJustOn = true;
}

bool wake_engine_has_stop() { return eng.slots[kStopSlot] != nullptr; }

void wake_engine_set_enabled(bool on) {
  if (!on) eng.listening = false;
  else if (!eng.listening.exchange(true)) eng.justResumed = true;
}

void wake_engine_set_echo(bool on) {
  if (!on) eng.echo = false;
  else if (!eng.echo.load()) {
    eng.echoSince = millis();
    eng.echo = true;
  }
}

void wake_engine_set_echo_guard(uint32_t holdMs, int gapPct) {
  eng.echoHoldMs = holdMs;
  eng.echoGapPct = constrain(gapPct, 0, 100);
}

void wake_engine_test_mode(bool on) {
  eng.tuning = on;
  eng.listening = true;
  Serial.printf("[wake] test mode %d\n", on);
}

void wake_engine_set_cutoff(int slot, uint8_t cutoff) {
  if (slot < 0 || slot > kStopSlot || !eng.lock) return;
  Locked guard;
  if (eng.slots[slot]) eng.slots[slot]->threshold = cutoff;
}

uint32_t wake_engine_fingerprint(uint32_t crc) {
  if (!eng.lock) return crc;
  Locked guard;
  uint32_t settings[] = {eng.echoHoldMs.load(), (uint32_t)eng.echoGapPct.load(), (uint32_t)eng.tuning.load()};
  crc = esp_rom_crc32_le(crc, (const uint8_t*)settings, sizeof settings);
  for (Detector* d : eng.slots) if (d) {
    uint32_t model[] = {(uint32_t)d->slot, d->threshold, d->scale()};
    crc = esp_rom_crc32_le(crc, (const uint8_t*)model, sizeof model);
  }
  return crc;
}

// WAKE?: per model the last and the highest mean since the last call, the cutoff and the last run's time.
void wake_engine_print_stats() {
  if (eng.lock) {
    Locked guard;
    for (Detector* d : eng.slots) {
      if (!d) continue;
      Serial.printf("[wake] slot %d last %.2f peak %.2f cutoff %.2f invoke %lu us raw %u/%u cutoff %u runs %lu\n",
                    d->slot, d->recent, d->peakSum / (float)d->scale(), d->threshold / 255.f, (unsigned long)d->invokeUs,
                    (unsigned)d->peakSum, d->scale(), d->threshold, (unsigned long)d->runs);
      d->peakSum = d->runs = 0;
    }
  }
  Serial.printf("[wake] %d models, PSRAM free %u, echo guard %lu ms then %d %% of the way to 1.0 (ECHOGUARD) board %s\n",
                wake_engine_count(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                (unsigned long)eng.echoHoldMs.load(), eng.echoGapPct.load(), BOARD_NAME);
}
#endif
