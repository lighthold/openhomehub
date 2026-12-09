// Sound in and out.
//
// Every board has the same audio chips: the ES7210 ADC digitises the two microphones and the ES8311 DAC drives the
// NS4150B amplifier; both share one I2S port at CODEC_RATE (48 kHz), pins in the board header.
// P4 boards: plain stereo I2S; the amplifier's enable is a GPIO (PIN_PA_EN). Everything played goes through the
// speaker chain of speaker_dsp.cpp (driver profile, box EQ, loudness, excursion and peak limits); the volume is a
// digital gain inside that chain while the DAC keeps a fixed level per profile (docs/sound.md). The ES7210's third
// input (the speaker loopback) only comes out in TDM mode and is not used there. The Music devices may carry a
// second amplifier on a 9 V rail (TAS2780, amp_tas2780.cpp): when it answers on I2C it gets the same I2S signals on
// three header pins and plays instead of the NS4150B, and the chain is staged for its volts and its measured supply.
// Minis (Waveshare ESP32-S3-CAM, AUDIO_ECHO_REF): the port runs in TDM mode with four 16-bit slots, so the ES7210 also
// delivers its third input, the DAC's output (the ES8311's OUTP/OUTN, which also feed the amplifier). Espressif's echo
// canceller (esp-sr's esp_aec, in the core's libraries) takes that reference out of the first microphone while
// something plays, so the wake word can be heard
// over the device's own voice; the whole esp-sr front end (beamforming, noise suppression, its own wake net) is not
// used: the bots' wake-word engine wants one clean channel, and the canceller alone costs far less of the S3.
// Speech gets a small fixed EQ for the 25 ml sealed box and a soft clipper; the volume is a gain after the clipper
// and the DAC keeps a fixed level. The amplifier's enable is on the board's I/O expander.
//
// Two tasks own the hardware. mic_task reads the microphone, brings it to MIC_RATE and hands it to the wake-word engine
// and, during a turn, to the relay ring; between turns it keeps the last PREROLL_MS in the pre-roll ring (preroll.h),
// which a wake-word turn sends first. play_task drains the speech ring (SPK_RATE mono from the relay, chimes),
// doubles its rate, mixes in AirPlay music where built in, and writes to I2S.
#include "config.h"
#if AUDIO_ES8311_ES7210
#include "audio.h"
#include <ESP_I2S.h>
#include <Preferences.h>
#include "freertos/ringbuf.h"
#include "esp_timer.h"
#include <atomic>
#include <math.h>
#include <new>
#include "preroll.h"
#include "src/airplay/airplay.h"
#if !WAKE_ESPSR
#include "wake_engine.h"
#endif
#if AUDIO_ECHO_REF
#include <Wire.h>
#include "io_expander.h"
extern "C" {
#include "esp_aec.h"
}
#endif
#if WAKE_ESPSR
extern "C" {
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_wn_iface.h"
#include "model_path.h"
}
#endif

// ==== volume and mute =================================================================================================
// Ten levels in NVS "audio"/"vol10" (the older "vol" key held five). Mute (Matter's Sound switch) silences speech and
// chimes and is kept in "audio"/"mute"; a ringing alarm or timer sets the bypass so it is still heard.
static constexpr int kLevels = 10;
static int volLevel = 5;
static bool muted = false, muteBypass = false;
static bool output_silenced() { return muted && !muteBypass; }

#include "codec_es.h"
static I2SClass i2s;
static es8311_handle_t dac = nullptr;
static es7210_dev_handle_t adc = nullptr;
#if CHIP_P4
#define SPEAKER_DSP 1
#include "speaker_dsp.h"
#include "esp_cpu.h"
#include "amp_tas2780.h"
#include "esp_private/gpio.h"                       // gpio_func_sel
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "soc/gpio_struct.h"
#include "soc/io_mux_reg.h"
static_assert(sizeof spk::VOLUME_DB / sizeof spk::VOLUME_DB[0] == kLevels, "speaker_dsp.h needs a gain per level");
static float spkDacGainDb = 0;                     // the DAC level the active speaker profile asks for
#else
// The minis' ten levels are sample gains 3 dB apart below a fixed DAC level (MINI_DAC_GAIN_DB): -27 dB up to the full
// output of the board's NS4150B amplifier (1.7 W into 8 ohm at 5 V and 10 % THD).
static const float kMiniLevelDb[kLevels] = { -27, -24, -21, -18, -15, -12, -9, -6, -3, 0 };
static volatile float miniGain = 1.0f;
static void apply_mini_gain() { miniGain = output_silenced() ? 0.f : powf(10.f, kMiniLevelDb[volLevel] / 20.f); }
static float spkDacGainDb = MINI_DAC_GAIN_DB;
#endif
// The ES7210 puts each input in its own slot of the frame (AUDIO_ECHO_REF: four slots), or the first two as left and
// right. Every block written to I2S has the same number of slots; the ES8311 plays the first.
#if AUDIO_ECHO_REF
static constexpr int kSlots = 4;
#else
static constexpr int kSlots = 2;
#endif

// ==== codecs ==========================================================================================================
// The DAC takes its master clock from the MCLK pin at 256 x fs; 16-bit samples in and out.
static bool start_dac() {
  dac = es8311_create(I2C_NUM_0, ES8311_ADDRRES_0);
  if (!dac) return false;
  es8311_clock_config_t clock = {};
  clock.mclk_from_mclk_pin = true;
  clock.mclk_frequency = CODEC_RATE * 256;
  clock.sample_frequency = CODEC_RATE;
  return es8311_init(dac, &clock, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) == ESP_OK &&
         es8311_dac_gain_db_set(dac, spkDacGainDb) == ESP_OK &&
         es8311_voice_mute(dac, output_silenced()) == ESP_OK &&
         es8311_microphone_config(dac, false) == ESP_OK;
}

// The ADC at I2C address 0x40, plain I2S or (AUDIO_ECHO_REF) TDM with all four inputs, 2.87 V mic bias. The 30 dB
// analogue gain is what the board maker's own firmware sets for these capsules; the digital volume stays at 0 dB (its
// valid range is -95..+32).
#if AUDIO_ECHO_REF
// The echo reference on MIC3 gets its own gain (register 0x45, written after the driver set all four to 30 dB). It is
// the DAC's output, and at 30 dB it would clip. The board comes in two versions [Waveshare's V1 and V1.1 schematics]:
//   ES8311 full scale: 0.9 x AVDD/3.3 Vrms = 0.9 Vrms at AVDD 3.3 V; the data sheet does not say whether per pin or
//     between OUTP and OUTN, so assume the worse, 1.8 Vrms differential = 2.55 V peak (volume 10, MINI_DAC_GAIN_DB 0).
//   ES7210 full scale: 2 x AVDD/3.3 Vrms differential = 2 Vrms = 2.83 V peak at 0 dB, divided by the gain.
//   V1: OUTP/OUTN reach MIC3 through 2.2k + 10k + 20k per leg and 4.3k across (R50-R57; R54 not fitted):
//     4.3 / (2 x 32.2 + 4.3) = 0.0626 = -24.1 dB, so 0.160 V peak. At 30 dB full scale is 0.089 V: 5 dB over.
//     At 18 dB full scale is 0.355 V: 6.9 dB to spare (12.9 dB if 0.9 Vrms is differential; with R54's 3.3k fitted,
//     -31.0 dB, 7 dB more). The ES7210's input impedance (6 kOhm from 15 dB) only lowers the level further.
//   V1.1: OUTP/OUTN reach MIC3 through 0 Ohm (R52, R57). Only 0 dB fits: 2.55 V against 2.83 V, 0.9 dB to spare
//     (6.9 dB if 0.9 Vrms is differential). On a V1 board 0 dB leaves the reference about 25 dB below full scale,
//     which the canceller still uses.
// The firmware cannot tell the versions apart, so 0 dB is the default; ECHO_REF_GAIN_DB 18 suits a V1 board.
// README_BUILD.md's first-boot checks measure the peak (AUDIO? after TONE and a reply at VOL 10).
#ifndef ECHO_REF_GAIN_DB
#define ECHO_REF_GAIN_DB 0
#endif
static_assert(ECHO_REF_GAIN_DB >= 0 && ECHO_REF_GAIN_DB <= 30 && ECHO_REF_GAIN_DB % 3 == 0, "ES7210 gain steps: 0..30 dB in 3 dB");
static bool set_echo_ref_gain() {
  Wire.beginTransmission(0x40);
  Wire.write(0x45);                                  // MIC3 gain
  Wire.write((uint8_t)(0x10 | (ECHO_REF_GAIN_DB / 3)));   // as es7210.c writes it: gain code | 0x10
  return Wire.endTransmission() == 0;
}
#endif
static bool start_adc() {
  es7210_i2c_config_t bus = {};
  bus.i2c_addr = 0x40;
  if (es7210_new_codec(&bus, &adc) != ESP_OK) return false;
  es7210_codec_config_t cfg = {};
  cfg.sample_rate_hz = CODEC_RATE;
  cfg.mclk_ratio = 256;
  cfg.i2s_format = ES7210_I2S_FMT_I2S;
  cfg.bit_width = ES7210_I2S_BITS_16B;
  cfg.mic_bias = ES7210_MIC_BIAS_2V87;
  cfg.mic_gain = ES7210_MIC_GAIN_30DB;
  cfg.flags.tdm_enable = kSlots == 4;
  bool ok = es7210_config_codec(adc, &cfg) == ESP_OK && es7210_config_volume(adc, 0) == ESP_OK;
#if AUDIO_ECHO_REF
  ok = ok && set_echo_ref_gain();
#endif
  return ok;
}

// ==== state shared by the tasks =======================================================================================
static RingbufHandle_t speechRing;                 // SPK_RATE mono PCM16 in PSRAM: relay speech and chimes
static RingbufHandle_t micRing;                    // MIC_RATE mono PCM16 for the relay, filled only during a turn
static constexpr size_t kMicRingBytes = 96 * 1024; // ~3 s: the 1.5 s pre-roll and what comes while it is sent
static constexpr size_t kPreRollSamples = MIC_RATE * PREROLL_MS / 1000;
static PreRollRing preRoll;                        // the last PREROLL_MS of the relay's channel, between turns
static SemaphoreHandle_t micLock;                  // the pre-roll ring and the switch to streaming
static volatile int64_t preRollEndUs = 0;          // when its newest sample was taken
static constexpr size_t kSpeechRingBytes = 1024 * 1024;   // ~21 s; the relay sends faster than real time
static std::atomic<int32_t> queuedBytes{0};        // in the speech ring, not yet taken by play_task
static std::atomic<uint32_t> i2sWritten{0};        // bytes handed to I2S, for AUDIO?
static std::atomic<uint32_t> gapCount{0};          // times a reply ran dry before its end
static volatile bool playBusy = false;
static volatile bool streamEnded = true;           // the relay finished: play out what is queued without waiting
static volatile bool micStreaming = false;
static volatile bool wakePaused = true;            // the wake engine gets no audio until wake_begin()
static volatile uint8_t outLevel = 0;
static void (*wakeCb)() = nullptr;
static void wake_feed(const int16_t* stereo, size_t frames);

// The relay's channel, 20 ms or one canceller chunk at a time: to the relay during a turn, else into the pre-roll.
static void mic_out(const int16_t* mono, size_t n) {
  xSemaphoreTake(micLock, portMAX_DELAY);
  if (micStreaming) {
    xRingbufferSend(micRing, mono, n * sizeof(int16_t), 0);   // dropped if the relay is more than ~3 s behind
  } else {
    preRoll.write(mono, n);
    preRollEndUs = esp_timer_get_time();
  }
  xSemaphoreGive(micLock);
}

// ==== resampling ======================================================================================================
// Windowed-sinc low-pass taps (Blackman window), normalised to unity gain at DC. cutoff is a fraction of the rate.
static void blackman_lowpass(float* taps, int count, float cutoff) {
  const float centre = (count - 1) * 0.5f;
  double total = 0;
  for (int i = 0; i < count; i++) {
    float t = i - centre, phase = 2 * (float)M_PI * i / (count - 1);
    float ideal = fabsf(t) < 1e-6f ? 2 * cutoff : sinf(2 * (float)M_PI * cutoff * t) / ((float)M_PI * t);
    float window = 0.42f - 0.5f * cosf(phase) + 0.08f * cosf(2 * phase);
    taps[i] = ideal * window;
    total += taps[i];
  }
  for (int i = 0; i < count; i++) taps[i] = (float)(taps[i] / total);
}

// Doubles the speech rate (SPK_RATE -> CODEC_RATE): a 48-tap low-pass at 11 kHz split into two 24-tap phases.
// Each input sample yields two output samples, in int16 units.
class Upsampler2x {
 public:
  void design() { blackman_lowpass(taps_, kTaps, 11000.f / CODEC_RATE); }
  void push(int16_t sample, float& first, float& second) {
    head_ = (head_ + kHalf - 1) % kHalf;
    recent_[head_] = recent_[head_ + kHalf] = sample;   // stored twice so the newest kHalf samples are contiguous
    const float* x = recent_ + head_;
    float a = 0, b = 0;
    for (int k = 0; k < kHalf; k++) {
      a += x[k] * taps_[2 * k];
      b += x[k] * taps_[2 * k + 1];
    }
    first = 2 * a;                                   // each phase holds half of the prototype's gain
    second = 2 * b;
  }

 private:
  static constexpr int kTaps = 48, kHalf = kTaps / 2;
  float taps_[kTaps] = {};
  float recent_[2 * kHalf] = {};
  int head_ = 0;
};
static Upsampler2x upsampler;

// Brings both microphones (or, on the minis, the first microphone and the echo reference) from CODEC_RATE to MIC_RATE: a 64-tap low-pass at 6 kHz (clear of the 8 kHz fold) and one
// output frame for every third input frame.
class Decimator3x {
 public:
  void design() { blackman_lowpass(taps_, kTaps, 6000.f / CODEC_RATE); }
  // Consumes `frames` interleaved stereo frames; writes up to `room` stereo frames to `out`, returns how many.
  size_t run(const int16_t* in, size_t frames, int16_t* out, size_t room) {
    size_t made = 0;
    for (size_t f = 0; f < frames && made < room; f++) {
      head_ = (head_ + kTaps - 1) % kTaps;
      left_[head_] = left_[head_ + kTaps] = in[2 * f];
      right_[head_] = right_[head_ + kTaps] = in[2 * f + 1];
      if (++skip_ < 3) continue;
      skip_ = 0;
      float l = 0, r = 0;
      for (int k = 0; k < kTaps; k++) {
        l += taps_[k] * left_[head_ + k];
        r += taps_[k] * right_[head_ + k];
      }
      out[2 * made] = clip16(l);
      out[2 * made + 1] = clip16(r);
      made++;
    }
    return made;
  }

 private:
  static int16_t clip16(float v) { return (int16_t)(v > 32767.f ? 32767.f : v < -32768.f ? -32768.f : v); }
  static constexpr int kTaps = 64;
  float taps_[kTaps] = {};
  float left_[2 * kTaps] = {}, right_[2 * kTaps] = {};
  int head_ = 0, skip_ = 0;
};
static Decimator3x decimator;

// ==== jitter buffer ===================================================================================================
// A reply starts once 500 ms are queued, 700 ms after its first sample arrived, or as soon as the relay says it is
// done. If it runs dry before the end, playback waits for 400 ms again. Shorter waits made speech choppy over Wi-Fi.
static constexpr int32_t kStartBytes = SPK_RATE * 2 / 2;          // 500 ms of 16-bit mono
static constexpr int32_t kRefillBytes = SPK_RATE * 2 * 4 / 10;    // 400 ms
static constexpr uint32_t kMaxPrimeMs = 700;

struct Primer {
  bool waiting = true;
  int32_t threshold = kStartBytes;
  uint32_t since = 0;

  // true once speech may be taken from the ring
  bool ready() {
    if (!waiting) return true;
    int32_t queued = queuedBytes.load();
    if (queued <= 0) {
      since = 0;
      outLevel = 0;
      playBusy = false;
      return false;
    }
    if (!since) since = millis();
    if (queued < threshold && !streamEnded && millis() - since < kMaxPrimeMs) return false;
    waiting = false;
    since = 0;
    return true;
  }
  void ran_dry() {
    if (playBusy && !streamEnded) gapCount++;
    waiting = true;
    threshold = kRefillBytes;
    playBusy = false;
    outLevel = 0;
  }
};

// Takes up to `maxSamples` speech samples from the ring; 0 when nothing came within `wait`.
static size_t take_speech(int16_t* dst, size_t maxSamples, TickType_t wait) {
  size_t bytes = 0;
  void* item = xRingbufferReceiveUpTo(speechRing, &bytes, wait, maxSamples * 2);
  if (!item) return 0;
  memcpy(dst, item, bytes);
  vRingbufferReturnItem(speechRing, item);
  queuedBytes -= (int32_t)bytes;
  playBusy = true;
  return bytes / 2;
}

// How long play_task waits for speech: with music to keep going, no wait before a reply and only a few ms inside one
// (a zero wait there would count every small hiccup of the stream as running dry).
static TickType_t speech_wait(bool music) { return !music ? pdMS_TO_TICKS(30) : playBusy ? pdMS_TO_TICKS(5) : 0; }

#if SPEAKER_DSP
// ---------------- P4 boards: speaker chain (speaker_dsp.cpp, docs/sound.md) ----------------
// Speech (relay, chimes, alarms) is upsampled to 48 kHz here; music (AirPlay, SPK TONE / SWEEP) arrives at 48 kHz. Both go
// into spk::Chain as separate sources, so each gets its own voicing (the presets switch by source, also while music
// plays ducked under a reply), then one protection stage for the shared speaker.
// Chain, designs and block buffers live in PSRAM (about 30 KB; internal RAM is kept for Wi-Fi, TLS and DMA). The
// working set is small enough to stay in the P4's cache.
struct SpkState {
  spk::Chain chain;
  spk::Design slot[2];                            // built by the loop task (SPK commands), applied by play_task
  spk::Design boot;
  float sp[960], mu[960], out[960], test[960];
  int16_t st[960 * 2];
};
static SpkState* S = nullptr;
static inline spk::Chain& dsp() { return S->chain; }
// Handing a new design from the loop task to play_task without a lock: two slots, each owned by one task at a time.
// Every change of owner is a compare-exchange on the slot's state, so play_task never reads a slot that is being
// written and the loop task never writes one that is being applied.
enum : uint8_t { SLOT_FREE, SLOT_WRITING, SLOT_READY, SLOT_APPLYING };
static std::atomic<uint8_t> slotState[2];
static std::atomic<uint32_t> slotSeq[2];         // publish order: the newer ready slot wins
static uint32_t slotCount = 0;                     // loop task only
// play_task: applies the newest ready design, if any.
static void spk_take_design() {
  int best = -1;
  for (int i = 0; i < 2; i++)
    if (slotState[i].load() == SLOT_READY && (best < 0 || slotSeq[i].load() > slotSeq[best].load())) best = i;
  if (best < 0) return;
  uint8_t r = SLOT_READY;
  if (!slotState[best].compare_exchange_strong(r, SLOT_APPLYING)) return;   // taken back by the loop task: next block
  dsp().apply(S->slot[best]);
  slotState[best] = SLOT_FREE;
  int o = 1 - best;
  r = SLOT_READY;
  if (slotSeq[o].load() < slotSeq[best].load()) slotState[o].compare_exchange_strong(r, SLOT_FREE);   // superseded
}
static spk::Overrides spkOv;
static char spkProfile[8] = "frs5x";
static volatile uint32_t dspCycAvg = 0, dspCycMax = 0;   // cycles per sample (x16 for the average), play_task
// test source for measurements (SPK TONE / SWEEP): a music-path signal at 48 kHz
static volatile bool testOn = false, testReq = false;   // SPK command sets testReq; play_task starts it
static volatile float testAmp = 0, testF0 = 1000, testF1 = 1000;
static volatile uint32_t testLen = 0;
static uint32_t testPos = 0; static double testPh = 0;
static bool test_block(float* m, size_t n) {
  if (testReq) { testPos = 0; testPh = 0; testOn = true; testReq = false; }
  if (!testOn) return false;
  double k = testF0 == testF1 ? 0 : log((double)testF1 / testF0) / testLen;
  for (size_t i = 0; i < n; i++) {
    m[i] = testPos < testLen ? testAmp * (float)sin(testPh) : 0.f;
    double f = testF0 * exp(k * testPos);           // exponential sweep (Farina); constant for a tone
    testPh += 2 * M_PI * f / CODEC_RATE;
    if (testPh > 2 * M_PI) testPh -= 2 * M_PI;
    testPos++;
  }
  if (testPos >= testLen) testOn = false;
  return true;
}
#if AIRPLAY_ENABLED
static int16_t apSt[960 * 2];
// A block handed to i2s.write() is heard after what the DMA still holds (about 1320 frames, see below) and after the
// chain's look-ahead (spk::LA_BASS + LA_PEAK samples).
static const int64_t I2S_QUEUE_NS = (1320LL + spk::LA_BASS + spk::LA_PEAK) * 1000000000LL / CODEC_RATE;
#endif
static bool music_block(float* mono, size_t frames) {   // frames <= 960; false: no music this block
  bool any = false;
#if AIRPLAY_ENABLED
  if (airplay_active() && airplay_render(apSt, frames, esp_timer_get_time() * 1000LL + I2S_QUEUE_NS)) {
    for (size_t i = 0; i < frames; i++) mono[i] = (0.5f / 32768.f) * ((float)apSt[2 * i] + (float)apSt[2 * i + 1]);
    any = true;
  }
#endif
  if (testOn || testReq) {
    float* t = S->test;
    if (test_block(t, frames)) {
      if (!any) memset(mono, 0, frames * sizeof(float));
      for (size_t i = 0; i < frames; i++) mono[i] += t[i];
      any = true;
    }
  }
  return any;
}
static bool music_wanted() {
#if AIRPLAY_ENABLED
  if (airplay_active()) return true;
#endif
  return testOn || testReq;
}
// Runs the chain over one block and hands it to I2S. Returns the summed |speech| (the eyes' level meter).
static float dsp_block(const float* sp, const float* mu, int n) {
  float* out = S->out;
  int16_t* st = S->st;
  spk_take_design();
  uint32_t c0 = esp_cpu_get_cycle_count();
  float acc = dsp().process(sp, mu, out, n);
  uint32_t cps = (esp_cpu_get_cycle_count() - c0) / (n ? n : 1);
  dspCycAvg = dspCycAvg + cps - dspCycAvg / 16;      // x16 running mean
  if (cps > dspCycMax) dspCycMax = cps;
  for (int i = 0; i < n; i++) { int16_t v = (int16_t)lrintf(out[i] * 32767.f); st[2 * i] = st[2 * i + 1] = v; }
  i2sWritten += i2s.write((uint8_t*)st, n * 4);
  return acc;
}
// After the last sound, a few silent blocks push the look-ahead delay and the filters' ring-out to the DAC, so a reply's
// last 6 ms are not held back until the next sound.
static const int TAIL_BLOCKS = 5;                 // 5 x 10 ms
// play_task on the P4 boards: speech blocks of up to 20 ms, upsampled into S->sp; between replies, 10 ms blocks of
// music (or silence while the chain's tail plays out).
static void play_task(void*) {
  static int16_t speech[SPK_RATE / 50];
  Primer primer;
  int tail = 0;
  auto quiet_block = [&](bool music) {
    bool any = music && music_block(S->mu, CODEC_RATE / 100);
    dsp_block(nullptr, any ? S->mu : nullptr, CODEC_RATE / 100);
    outLevel = 0;
    tail = any ? TAIL_BLOCKS : tail - 1;
  };
  for (;;) {
    spk_take_design();                               // SPK changes apply while idle too
    bool music = music_wanted();
    if (!primer.ready()) {
      if (music || tail > 0) quiet_block(music);
      else vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    size_t n = take_speech(speech, sizeof speech / 2, speech_wait(music));
    if (!n) {
      primer.ran_dry();
      continue;
    }
    for (size_t i = 0; i < n; i++) upsampler.push(speech[i], S->sp[2 * i], S->sp[2 * i + 1]);
    for (size_t i = 0; i < 2 * n; i++) S->sp[i] *= 1.0f / 32768.f;
    bool mixed = music && music_block(S->mu, 2 * n);
    float sum = dsp_block(S->sp, mixed ? S->mu : nullptr, 2 * n);
    outLevel = (uint8_t)min<int64_t>(255, (int64_t)(sum * 32768.f / (2 * n)) / 64);
    tail = TAIL_BLOCKS;
  }
}

// ---- amplifier in use (docs/sound.md, External amplifier) ----
// SPK AMP auto|int|ext is stored in NVS "spk"/"amp" (not per profile) and read once at start: auto and ext look for the
// TAS2780, int never does. Whatever goes wrong on the way, the board's own amplifier plays as it always did.
static char ampSetting[5] = "auto";                // as stored when the device started
static char ampStored[5] = "auto";                 // as stored now (SPK AMP changes apply at the next start)
static bool ampExt = false;                        // the TAS2780 plays; false: the board's NS4150B
static const char* ampWhy = "";                    // for SPK?: found, forced, not found
static float ampRailV = 0;                         // rail the profile is staged for, V; 0: never read, the nominal rail
static float ampRailRead = -1;                     // the last reading, V; below 0: the chip gave none
static uint16_t ampFaults = 0;                     // tas2780::Fault bits seen since the last SPK?
static uint32_t ampRecoveries = 0;                 // times the chip was restarted (a fault, or a lost set-up), since start
// Restarts back off and give up (amp_service): try n waits 3 s x 2^(n-2) after try n-1, and when the trouble is still
// there AMP_TRY_WAIT_MS << (AMP_MAX_TRIES - 1) after the last of AMP_MAX_TRIES tries, the chip stays in software
// shutdown (silent) until the next playback start or a power cycle. Ten minutes without trouble forget the tries.
static const uint8_t AMP_MAX_TRIES = 5;
static const uint32_t AMP_TRY_WAIT_MS = 3000, AMP_TRIES_FORGOTTEN_MS = 600000;
static uint8_t ampTries = 0;                       // tries in the current run of trouble
static uint32_t ampLastTry = 0;
static std::atomic<bool> ampNeedRestart{false};    // the chip is in shutdown or lost its set-up: amp_service restarts it
static std::atomic<bool> ampGaveUp{false};         // AMP_MAX_TRIES did not help: silent until the next playback start
static const spk::Amp& spk_amp() { return *spk::find_amp(ampExt ? "ext" : "int"); }

static void spk_store_load() {   // profile name + this profile's overrides from NVS
  Preferences p; p.begin("spk", true);
  String id = p.getString("profile", "frs5x");
  if (!spk::find_profile(BOARD_NAME, id.c_str())) id = spk::default_profile(BOARD_NAME)->id;
  strncpy(spkProfile, id.c_str(), sizeof spkProfile - 1);
  spkOv = spk::Overrides();
  String k = String(spkProfile) + ".";
  spkOv.fbHz = p.getFloat((k + "fb").c_str(), 0);
  spkOv.vbL = p.getFloat((k + "vb").c_str(), 0);
  spkOv.dacGainDb = p.getFloat((k + "dac").c_str(), -1000);
  struct { spk::Band b[6]; bool set[6]; } peq = {};
  if (p.getBytesLength((k + "peq").c_str()) == sizeof peq) {
    p.getBytes((k + "peq").c_str(), &peq, sizeof peq);
    for (int i = 0; i < 6; i++) { spkOv.peq[i] = peq.b[i]; spkOv.peqSet[i] = peq.set[i]; }
  }
  p.end();
  // A stored tuning the model refuses (SPK FB, SPK VB; an older firmware took it): play the built-in one instead.
  const spk::Profile& base = *spk::find_profile(BOARD_NAME, spkProfile);
  if (!spk::tuning_supported(spk::apply_overrides(base, spkOv))) {
    Serial.printf("[spk] stored box %.2f l tuned to %.1f Hz is outside what the model takes: using the built-in tuning\n",
                  spkOv.vbL > 0 ? spkOv.vbL : base.vbL, spkOv.fbHz > 0 ? spkOv.fbHz : base.fbHz);
    spkOv.fbHz = 0;
    if (!spk::tuning_supported(spk::apply_overrides(base, spkOv))) spkOv.vbL = 0;
  }
}
static void spk_store_save() {
  Preferences p; p.begin("spk", false);
  p.putString("profile", spkProfile);
  String k = String(spkProfile) + ".";
  if (spkOv.fbHz > 0) p.putFloat((k + "fb").c_str(), spkOv.fbHz); else p.remove((k + "fb").c_str());
  if (spkOv.vbL > 0) p.putFloat((k + "vb").c_str(), spkOv.vbL); else p.remove((k + "vb").c_str());
  if (spkOv.dacGainDb > -100) p.putFloat((k + "dac").c_str(), spkOv.dacGainDb); else p.remove((k + "dac").c_str());
  struct { spk::Band b[6]; bool set[6]; } peq = {};
  bool any = false;
  for (int i = 0; i < 6; i++) { peq.b[i] = spkOv.peq[i]; peq.set[i] = spkOv.peqSet[i]; any |= spkOv.peqSet[i]; }
  if (any) p.putBytes((k + "peq").c_str(), &peq, sizeof peq); else p.remove((k + "peq").c_str());
  p.end();
}
// Designs the chain for the stored profile and hands it over. boot: before play_task runs (applied directly).
static void spk_reload(bool boot) {
  spk::Profile p = spk::with_amp(spk::apply_overrides(*spk::find_profile(BOARD_NAME, spkProfile), spkOv), spk_amp(), ampRailV);
  if (boot) {
    spk::make_design(S->boot, p, CODEC_RATE);
    dsp().apply(S->boot);
  } else {
    // A free slot, else the one still waiting (superseded by this design). play_task applies at most one at a time,
    // so one of the two is free or waiting; a pass can still miss when play_task moves on in between, hence the retry.
    int w = -1;
    for (int tries = 0; w < 0 && tries < 50; tries++) {
      for (uint8_t from : { SLOT_FREE, SLOT_READY })
        for (int i = 0; i < 2 && w < 0; i++) { uint8_t f = from; if (slotState[i].compare_exchange_strong(f, SLOT_WRITING)) w = i; }
      if (w < 0) delay(1);
    }
    if (w < 0) {
      Serial.println("[spk] no free design slot, change not applied");
    } else {
      spk::make_design(S->slot[w], p, CODEC_RATE);
      slotSeq[w] = ++slotCount;
      slotState[w] = SLOT_READY;
    }
  }
  float g = p.dacGainDb;                             // the staged value: 0 dB when the ES8311 is not in the speaker's path
  if (g != spkDacGainDb || boot) { spkDacGainDb = g; if (dac) es8311_dac_gain_db_set(dac, g); }
}

// ---- external amplifier: start-up, supply rail, faults ----
static void amp_setting_load() {
  Preferences p; p.begin("spk", true);
  String v = p.getString("amp", "auto");
  p.end();
  if (v != "int" && v != "ext") v = "auto";
  strncpy(ampSetting, v.c_str(), sizeof ampSetting - 1);
  strncpy(ampStored, v.c_str(), sizeof ampStored - 1);
}

// Before I2S starts: look for the amplifier and write its registers. It stays in software shutdown (it must not leave
// that without clocks), but from here on the chain is staged for it.
static void amp_prepare() {
  ampExt = false;
  if (!strcmp(ampSetting, "int")) { ampWhy = "forced"; return; }
  bool forced = !strcmp(ampSetting, "ext");
  bool found = tas2780::probe(AMP_TAS2780_ADDR);
  if (!found && forced && tas2780::answers(AMP_TAS2780_ADDR)) {
    Serial.printf("[amp] SPK AMP ext: taking the device at 0x%02X for the TAS2780 although its registers read differently\n", AMP_TAS2780_ADDR);
    found = true;
  }
  if (!found) {
    ampWhy = "not found";
    if (forced) Serial.printf("[amp] SPK AMP ext, but no TAS2780 answers at 0x%02X: playing through the board's amplifier\n", AMP_TAS2780_ADDR);
    return;
  }
  if (!tas2780::begin(AMP_TAS2780_ADDR)) {
    ampWhy = "found, but its setup failed";
    Serial.printf("[amp] TAS2780 at 0x%02X did not take its setup: playing through the board's amplifier\n", AMP_TAS2780_ADDR);
    return;
  }
  ampExt = true;
  ampWhy = forced ? "forced, found" : "found";
}

// Puts the peripheral signal that drives pin `from` out on pin `to` as well: the GPIO matrix lets one output signal
// feed any number of pads (ESP32-P4 TRM, IO MUX and GPIO matrix). The signal number is read back from the pad I2S
// already drives instead of being assumed: in full duplex the driver connects the pins for TX and then for RX, and the
// RX side's clock signals are the ones left on BCK and WS. No pinMode() on `to` afterwards: it would hand the pad back
// to plain GPIO.
static bool mirror_output(int from, int to) {
  uint32_t signal = GPIO.func_out_sel_cfg[from].out_sel;
  if (signal >= SIG_GPIO_OUT_IDX) return false;      // `from` is a plain GPIO output: nothing to copy
  bool inverted = GPIO.func_out_sel_cfg[from].out_inv_sel;
  if (gpio_func_sel((gpio_num_t)to, PIN_FUNC_GPIO) != ESP_OK) return false;
  esp_rom_gpio_connect_out_signal(to, signal, inverted, false);
  return true;
}

// A reading the chip can be running on: it works from 3 V and must not see more than 26 V (datasheet 6.1, 6.3). Less
// means no supply on the amplifier's rail (the board alone on USB, say), not a rail to stage for.
static bool amp_rail_plausible(float volts) { return volts >= 2.5f && volts <= 26.0f; }
// The rail in the 0.5 V steps the staging uses. Above the amplifier's nominal rail nothing changes (the gain is fixed
// in volts), so everything from there up is the nominal value.
static float amp_rail_step(float volts) {
  float nominal = spk_amp().railNominalV, q = roundf(volts * 2) / 2;
  return q > nominal ? nominal : q;
}

// After I2S and the codecs run: the same bit clock, word clock and data on the amplifier's pins (sample-exact with the
// codec and the microphones, no second stream), out of shutdown but muted, one reading of the idle rail, then sound.
static void amp_start() {
  bool ok = mirror_output(PIN_I2S_BCK, PIN_AMP_BCK) && mirror_output(PIN_I2S_LRCK, PIN_AMP_LRCK) &&
            mirror_output(PIN_I2S_DOUT, PIN_AMP_DOUT);
  if (!ok) Serial.println("[amp] the I2S signals could not be put on the amplifier pins");
  if (ok) {
    delay(10);                                       // some hundred frames of clock before the amplifier looks at them
    ok = tas2780::start();
    if (!ok) Serial.println("[amp] TAS2780 did not leave shutdown");
  }
  if (!ok) {                                         // back to the board's amplifier, staged as always
    ampExt = false;
    ampWhy = "found, but it did not start";
    Serial.println("[amp] playing through the board's amplifier");
    spk_reload(true);
    digitalWrite(PIN_PA_EN, HIGH);
    return;
  }
  delay(30);                                         // the output stage settles and the SAR converter has run
  float v = 0;
  if (tas2780::read_pvdd(&v)) {
    ampRailRead = v;
    if (amp_rail_plausible(v)) {
      ampRailV = amp_rail_step(v);
      if (ampRailV < spk_amp().railNominalV) spk_reload(true);   // a weak supply: lower ceiling and gains before the first sound
    }
  }
  if (!tas2780::set_mute(output_silenced())) { Serial.println("[amp] TAS2780 did not take the mute state"); ampNeedRestart = true; }
  int bclk = 0, rate = 0;
  if (tas2780::read_clocks(&bclk, &rate) && (!bclk || !rate))
    Serial.println("[amp] TAS2780 sees no valid I2S clocks: check the BCLK and FSYNC wires");
  if (ampRailV > 0) Serial.printf("[amp] TAS2780 plays (%s), rail %.2f V, staged for %.1f V\n", ampWhy, ampRailRead, ampRailV);
  else if (ampRailRead >= 0) Serial.printf("[amp] TAS2780 plays (%s), but its rail reads %.2f V (no supply?): %.1f V assumed\n", ampWhy, ampRailRead, spk_amp().railNominalV);
  else Serial.printf("[amp] TAS2780 plays (%s), rail not readable: %.1f V assumed\n", ampWhy, spk_amp().railNominalV);
}

// From loop(), every 3 s. Faults are read at any time, and the set-up is read back (tas2780::config_ok): an AVDD dip
// resets every register without a fault bit to show for it (datasheet 8.6). Either way the chip is in software
// shutdown or would play with the wrong gain, so it is restarted: recover() after a stopping fault when the set-up
// still reads back (the chip itself waits 1.5 s after an over-current or over-temperature event before it lets that
// happen), else restore() (the whole set-up again). Restarts back off and give up (AMP_MAX_TRIES above); the next
// playback start tries again. The rail is read only after a second without sound: it sags under load, and a reading
// taken then would retune the device to its own music. A new 0.5 V step has to show in two readings in a row, and to
// be more than 0.35 V from the staged value (just past the rounding step, so a rail sitting on a step does not flip),
// before the chain is restaged.
static void amp_service() {
  if (!ampExt) return;
  static uint32_t lastSound = 0, lastPoll = 0;
  static float pending = 0;
  static int pendingCount = 0;
  static bool wasSounding = false;
  auto sounding = [] { return playBusy || queuedBytes.load() > 0 || music_wanted(); };
  uint32_t now = millis();
  bool s = sounding();
  if (s) lastSound = now;
  if (s && !wasSounding && ampGaveUp) {               // a playback start after giving up: one more run of tries
    Serial.println("[amp] playback starts: trying the TAS2780 again");
    ampGaveUp = false; ampTries = 0; ampNeedRestart = true; lastPoll = now - 3000;
  }
  wasSounding = s;
  if (ampGaveUp || now - lastPoll < 3000) return;
  lastPoll = now;
  uint16_t f = 0;
  bool read = tas2780::read_faults(&f, true);
  if (read && f) {
    if (f & ~ampFaults) { char buf[160]; Serial.printf("[amp] TAS2780 reports: %s\n", tas2780::fault_text(f, buf, sizeof buf)); }
    ampFaults |= f;
  }
  // Lost only when two reads in a row disagree with the set-up: one failed I2C transfer must not restart a playing chip.
  bool stopped = read && (f & tas2780::FAULTS_STOPPING), lost = !tas2780::config_ok() && !tas2780::config_ok();
  if (lost && !ampNeedRestart) Serial.println("[amp] TAS2780 lost its set-up (a register reset, or no answer on I2C)");
  if (stopped || lost || ampNeedRestart) {
    ampNeedRestart = true;
    if (ampTries && now - ampLastTry < (AMP_TRY_WAIT_MS << (ampTries - 1))) return;   // backing off
    if (ampTries >= AMP_MAX_TRIES) {
      tas2780::shutdown();
      ampGaveUp = true;
      Serial.printf("[amp] TAS2780 still fails after %u restarts: silent until the next playback start or a power cycle\n", AMP_MAX_TRIES);
      return;
    }
    ampTries++; ampLastTry = now; ampRecoveries++;
    bool ok = !lost && tas2780::recover();
    if (!ok) ok = tas2780::restore();
    if (ok) ok = tas2780::set_mute(output_silenced());   // the mute state may have changed while it was down
    ampNeedRestart = !ok;
    if (ok) tas2780::set_mute(output_silenced());      // once more: a mute that came in during the restart skipped the chip
    Serial.printf("[amp] TAS2780 restart %u of %u: %s\n", ampTries, AMP_MAX_TRIES, ok ? "plays again" : "failed");
    return;                                          // the rail right after a fault says nothing
  }
  if (ampTries && now - ampLastTry > AMP_TRIES_FORGOTTEN_MS) ampTries = 0;
  if (now - lastSound < 1000) return;
  float v = 0;
  if (!tas2780::read_pvdd(&v) || sounding()) return;
  ampRailRead = v;
  if (!amp_rail_plausible(v)) { pendingCount = 0; return; }
  float nominal = spk_amp().railNominalV, staged = ampRailV > 0 ? ampRailV : nominal, q = amp_rail_step(v);
  if (q == staged || fabsf((v > nominal ? nominal : v) - staged) <= 0.35f) { pendingCount = 0; return; }
  if (q == pending) pendingCount++; else { pending = q; pendingCount = 1; }
  if (pendingCount < 2) return;
  pendingCount = 0;
  ampRailV = q;
  spk_reload(false);
  Serial.printf("[amp] rail %.2f V: staged for %.1f V\n", v, q);
}

// ---- SPK serial commands (docs/sound.md) ----
static const char* band_name(spk::BandType t) {
  static const char* n[] = { "off", "pk", "ls", "hs", "lp", "hp", "ap", "bp" };
  return t <= spk::BAND_BANDPASS ? n[t] : "?";
}
static void spk_status() {
  const spk::Design& d = dsp().design();
  const spk::Profile& p = d.prof;
  float vfs = p.vfsPeak * powf(10, p.dacGainDb / 20), vc = vfs * d.ceiling;
  Serial.printf("[spk] board %s, profile %s (%s), mode %s; profiles: %s\n", BOARD_NAME, p.id, p.desc,
                dsp().get_mode() == spk::MODE_FULL ? "full" : dsp().get_mode() == spk::MODE_FLAT ? "flat" : "raw", spk::profile_ids());
  double added = spk::pr_added_mass_g(p);
  if (fabs(added) < 0.05) added = 0;                 // the bare radiators: no "-0.0 g"
  if (p.pr) Serial.printf("[spk] box %.2f l, %dx %s tuned to %.1f Hz (%.1f g added to each)\n", p.vbL, p.prCount, p.pr->name, p.fbHz, added);
  else Serial.printf("[spk] closed box %.2f l, %s\n", p.vbL, p.drv->name);
  Serial.printf("[spk] amplifier: %s (SPK AMP %s: %s)", spk_amp().name, ampSetting, ampWhy);
  if (strcmp(ampStored, ampSetting)) Serial.printf("; SPK AMP %s is stored and applies at the next start", ampStored);
  if (ampExt) {
    float t = 0;
    char buf[160];
    float stagedV = ampRailV > 0 ? ampRailV : spk_amp().railNominalV;
    if (ampRailRead < 0) Serial.printf("; rail not readable, %.1f V assumed", stagedV);
    else if (!amp_rail_plausible(ampRailRead)) Serial.printf("; rail reads %.2f V (no supply on the amplifier?), staged for %.1f V", ampRailRead, stagedV);
    else Serial.printf("; rail %.2f V measured, staged for %.1f V%s", ampRailRead, stagedV, ampRailV > 0 ? "" : " (assumed)");
    if (tas2780::read_temp(&t)) Serial.printf("; %.0f C", t);
    int bclk = 0, rate = 0;
    if (tas2780::read_clocks(&bclk, &rate)) {
      if (bclk && rate) Serial.printf("; it sees %d bit clocks per frame at %s kHz", bclk, rate == 48 ? "44.1/48" : "88.2/96");
      else Serial.printf("; it sees no valid I2S clocks");
    }
    Serial.printf("; faults since the last SPK?: %s (restarted %lu times since start)", tas2780::fault_text(ampFaults, buf, sizeof buf),
                  (unsigned long)ampRecoveries);
    if (ampGaveUp) Serial.printf("; GAVE UP after %u restarts: silent until the next playback start or a power cycle", AMP_MAX_TRIES);
    else if (ampNeedRestart) Serial.printf("; in shutdown, restart %u of %u pending", ampTries + 1, AMP_MAX_TRIES);
    else if (ampTries) Serial.printf("; %u of %u restarts used (forgotten after 10 min without trouble)", ampTries, AMP_MAX_TRIES);
    ampFaults = 0;
  }
  Serial.println();
  Serial.printf("[spk] gain staging: ");
  if (spk_amp().dacGain) Serial.printf("DAC volume %+.1f dB, ", p.dacGainDb);
  else Serial.printf("fixed amplifier gain (the DAC volume is not in this path), ");
  Serial.printf("full scale %.2f V peak at the speaker, ceiling %.1f dBFS = %.2f V peak (%.2f W sine into %.1f ohm; the model's passband: "
                "%.1f dB SPL at 1 m, half space), music %+.1f dB, speech %+.1f dB\n",
                vfs, p.ceilingDb, vc, vc * vc / 2 / p.drv->re, p.drv->re, spk::passband_spl_db(*p.drv, vc / sqrtf(2)), p.musicGainDb, p.speechGainDb);
  Serial.printf("[spk] protection: high-pass %.0f Hz (order %d), bass band below %.0f Hz limited to %.2f mm driver%s",
                p.hpHz, p.hpOrder, p.xoverHz, d.xLimD, d.hasPr ? "" : "\n");
  if (d.hasPr) Serial.printf(", %.2f mm radiator\n", d.xLimP);
  Serial.printf("[spk] excursion models:");
  for (int k = 0; k < d.exN; k++) Serial.printf(" %s%s", k ? "; " : "", spk::tolerance_name(d.exIdx[k]));
  Serial.printf(" (the tolerance set's worst box, as designed: %.0f %% of Xmax)\n", d.exWorst * 100);
  Serial.printf("[spk] music: box EQ fitted to %.0f Hz (rms %.2f dB): %s %.1f Hz Q %.2f %+.1f dB, %s %.1f Hz Q %.2f %+.1f dB; %+.1f dB; loudness %+.1f dB now (band %.0f Hz, max %+.0f)\n",
                p.targetHz, d.fitErrDb, band_name(d.musicEq[0].type), d.musicEq[0].hz, d.musicEq[0].q, d.musicEq[0].db,
                band_name(d.musicEq[1].type), d.musicEq[1].hz, d.musicEq[1].q, d.musicEq[1].db, p.musicGainDb, dsp().loud_db(), p.loudHz, p.loudMaxDb);
  Serial.printf("[spk] speech:");
  for (int i = 0; i < 3; i++) if (p.speech[i].type != spk::BAND_OFF) Serial.printf(" %s %.0f Hz Q %.2f %+.1f dB;", band_name(p.speech[i].type), p.speech[i].hz, p.speech[i].q, p.speech[i].db);
  Serial.printf(" %+.1f dB\n[spk] PEQ:", p.speechGainDb);
  int n = 0;
  for (int i = 0; i < 6; i++) if (p.peq[i].type != spk::BAND_OFF) { n++; Serial.printf(" %d: %s %.0f Hz Q %.2f %+.1f dB%s;", i + 1, band_name(p.peq[i].type), p.peq[i].hz, p.peq[i].q, p.peq[i].db, spkOv.peqSet[i] ? " (set)" : ""); }
  Serial.printf("%s\n", n ? "" : " none");
  float bg = dsp().bass_gain_min(), pg = dsp().peak_gain_min();
  uint32_t mhz = getCpuFrequencyMhz(), cyc = dspCycAvg / 16;
  Serial.printf("[spk] volume %.0f dB; least gain since the last SPK?: bass %.1f dB, peak %.1f dB; DSP %lu cycles/sample (max %lu) = %.1f %% of a %lu MHz core; latency %d samples (%.1f ms)\n",
                dsp().volume_db(), 20 * log10f(bg), 20 * log10f(pg), (unsigned long)cyc, (unsigned long)dspCycMax,
                cyc * (float)CODEC_RATE / (mhz * 1e4f), (unsigned long)mhz, dsp().latency(), dsp().latency() * 1000.f / CODEC_RATE);
  dspCycMax = 0;
  Serial.printf("[spk] model (dB, mm at full scale):");
  for (float f : { 40.f, 50.f, 63.f, 80.f, 100.f, 150.f, 200.f, 300.f, 500.f }) {
    spk::ModelPoint m = spk::model_at(p, f);
    Serial.printf(" %.0f Hz %+.1f/%.2f", f, m.splDb, m.xdMmPerV * vfs);
  }
  Serial.println();
}
static spk::BandType band_type(const char* s) {
  if (!strcmp(s, "pk")) return spk::BAND_PEAK;
  if (!strcmp(s, "ls")) return spk::BAND_LOWSHELF;
  if (!strcmp(s, "hs")) return spk::BAND_HIGHSHELF;
  if (!strcmp(s, "lp")) return spk::BAND_LOWPASS;
  if (!strcmp(s, "hp")) return spk::BAND_HIGHPASS;
  return spk::BAND_OFF;
}
static void spk_command(const String& c) {
  char a[16] = "", b[16] = "";
  float x = 0, y = 0, z = 0, w = 0;
  if (c == "SPK?" || c == "SPK") { spk_status(); return; }
  if (sscanf(c.c_str(), "SPK PROFILE %15s", a) == 1) {
    if (!spk::find_profile(BOARD_NAME, a)) { Serial.printf("[spk] ERR unknown profile %s (%s)\n", a, spk::profile_ids()); return; }
    { Preferences p; p.begin("spk", false); p.putString("profile", a); p.end(); }
    spk_store_load(); spk_reload(false);
    Serial.printf("[spk] OK profile %s: %s\n", spkProfile, spk::find_profile(BOARD_NAME, spkProfile)->desc);
  } else if (c == "SPK AMP" || sscanf(c.c_str(), "SPK AMP %15s", a) == 1) {
    if (*a) {
      if (strcmp(a, "auto") && strcmp(a, "int") && strcmp(a, "ext")) { Serial.println("[spk] ERR SPK AMP <auto|int|ext>"); return; }
      { Preferences p; p.begin("spk", false); p.putString("amp", a); p.end(); }
      strncpy(ampStored, a, sizeof ampStored - 1);
    }
    // Not switched while running: the amplifier is set up around the start of I2S, and the speaker hangs on one of the two.
    Serial.printf("[spk] OK amplifier %s stored, in use: %s (%s)%s\n", ampStored, spk_amp().name, ampWhy,
                  strcmp(ampStored, ampSetting) ? "; takes effect after a restart" : "");
  } else if (sscanf(c.c_str(), "SPK MODE %15s", a) == 1) {
    spk::Mode m = !strcmp(a, "flat") ? spk::MODE_FLAT : !strcmp(a, "raw") ? spk::MODE_RAW : spk::MODE_FULL;
    dsp().set_mode(m);
    Serial.printf("[spk] OK mode %s%s\n", m == spk::MODE_FULL ? "full" : m == spk::MODE_FLAT ? "flat (protection only)" : "raw (no protection, volume capped at -20 dB)",
                  " (until reboot)");
  } else if (sscanf(c.c_str(), "SPK FB %f", &x) == 1) {
    if (!spk::find_profile(BOARD_NAME, spkProfile)->pr) { Serial.println("[spk] ERR this profile is a closed box"); return; }
    if (x < 30 || x > 150) { Serial.println("[spk] ERR 30..150 Hz"); return; }
    spk::Overrides o = spkOv; o.fbHz = x;
    spk::Profile t = spk::apply_overrides(*spk::find_profile(BOARD_NAME, spkProfile), o);
    if (!spk::tuning_supported(t)) {
      Serial.printf("[spk] ERR above %.1f Hz in %.2f l: the bare radiators give %.1f Hz there, and the model takes their "
                    "suspensions as at most %.0fx the sheet's stiffness. Check the measurement; if the box has less air than "
                    "%.2f l, set SPK VB first\n", spk::max_tuning_hz(t), t.vbL, spk::bare_tuning_hz(t), spk::PR_STIFF_MAX, t.vbL);
      return;
    }
    spkOv.fbHz = x; spk_store_save(); spk_reload(false); Serial.printf("[spk] OK %s tuned to %.1f Hz\n", spkProfile, x);
  } else if (sscanf(c.c_str(), "SPK VB %f", &x) == 1) {
    if (x < 0.05f || x > 10) { Serial.println("[spk] ERR 0.05..10 litres"); return; }
    spk::Overrides o = spkOv; o.vbL = x;
    spk::Profile t = spk::apply_overrides(*spk::find_profile(BOARD_NAME, spkProfile), o);
    if (!spk::tuning_supported(t)) {
      Serial.printf("[spk] ERR %.2f l with the tuning at %.1f Hz: the model takes at most %.1f Hz in that volume\n", x, t.fbHz, spk::max_tuning_hz(t));
      return;
    }
    spkOv.vbL = x; spk_store_save(); spk_reload(false); Serial.printf("[spk] OK %s box %.2f l\n", spkProfile, x);
  } else if (sscanf(c.c_str(), "SPK DACGAIN %f", &x) == 1) {
    if (x < -24 || x > 12) { Serial.println("[spk] ERR -24..12 dB"); return; }
    spkOv.dacGainDb = x; spk_store_save(); spk_reload(false);
    Serial.printf("[spk] OK DAC volume %+.1f dB%s\n", x, spk_amp().dacGain ? "" : " stored; no effect with the external amplifier, which has a fixed gain");
  } else if (sscanf(c.c_str(), "SPK PEQ %f %15s %f %f %f", &x, a, &y, &z, &w) >= 2) {
    int i = (int)x - 1;
    if (i < 0 || i > 5) { Serial.println("[spk] ERR band 1..6"); return; }
    spk::BandType t = band_type(a);
    if (t != spk::BAND_OFF && (y < 20 || y > 20000 || z < 0.1f || z > 20 || w < -24 || w > 12)) {
      Serial.println("[spk] ERR SPK PEQ <1-6> <pk|ls|hs|lp|hp|off> <Hz 20-20000> <Q 0.1-20> <dB -24..12>"); return;
    }
    spkOv.peq[i] = { t, y, z, w }; spkOv.peqSet[i] = true;
    spk_store_save(); spk_reload(false); Serial.printf("[spk] OK PEQ %d %s\n", i + 1, band_name(t));
  } else if (c == "SPK RESET") {
    spkOv = spk::Overrides(); spk_store_save(); spk_reload(false); Serial.printf("[spk] OK %s back to its defaults\n", spkProfile);
  } else if (sscanf(c.c_str(), "SPK TONE %f %f %f", &x, &y, &z) >= 2) {
    if (z <= 0) z = 5;
    testOn = false; testF0 = testF1 = constrain(x, 10.f, 20000.f); testAmp = powf(10, constrain(y, -80.f, 0.f) / 20);
    testLen = (uint32_t)(constrain(z, 0.1f, 600.f) * CODEC_RATE); testReq = true;
    Serial.printf("[spk] tone %.0f Hz at %.1f dBFS for %.1f s (music path)\n", (float)testF0, y, z);
  } else if (sscanf(c.c_str(), "SPK SWEEP %f %f %f %f", &y, &z, &x, &w) >= 1) {
    if (z <= 0) z = 10;
    if (x <= 0) x = 20;
    if (w <= 0) w = 20000;
    testOn = false; testF0 = constrain(x, 10.f, 20000.f); testF1 = constrain(w, 10.f, 20000.f);
    testAmp = powf(10, constrain(y, -80.f, 0.f) / 20); testLen = (uint32_t)(constrain(z, 1.f, 120.f) * CODEC_RATE); testReq = true;
    Serial.printf("[spk] sweep %.0f-%.0f Hz at %.1f dBFS over %.1f s (music path)\n", (float)testF0, (float)testF1, y, z);
  } else if (c == "SPK STOP") {
    testOn = false; testReq = false; Serial.println("[spk] OK stopped");
  } else {
    Serial.println("[spk] commands: SPK? | SPK PROFILE <frs5x|nd65> | SPK AMP <auto|int|ext> | SPK MODE <full|flat|raw> | SPK FB <Hz> | SPK VB <l> | "
                   "SPK DACGAIN <dB> | SPK PEQ <1-6> <pk|ls|hs|lp|hp|off> <Hz> <Q> <dB> | SPK RESET | SPK TONE <Hz> <dBFS> [s] | "
                   "SPK SWEEP <dBFS> [s] [Hz from] [Hz to] | SPK STOP");
  }
  (void)b;
}
#endif  // SPEAKER_DSP

#if !SPEAKER_DSP
// ==== the minis' speech path ==========================================================================================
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

// The minis' 32 mm driver sits in a ~25 ml sealed box: resonance near 400 Hz with a Q around 1.7, so the response
// bulges ~5 dB at 440 Hz and falls away below ~270 Hz. A 200 Hz high-pass keeps the cone from what it cannot play, a
// -5 dB dip flattens the bulge, and +6 dB above 2.8 kHz keeps speech clear.
struct MiniVoicing {
  Biquad cut, bulge, presence;
  void design(float fs) {
    cut = Biquad::highpass(fs, 200, 0.7071f);
    bulge = Biquad::peak(fs, 440, 1.7f, -5);
    presence = Biquad::highshelf(fs, 2800, 6);
  }
  float speech(float x) { return presence.step(bulge.step(cut.step(x))) * 0.6f; }
  float music(float x) { return bulge.step(cut.step(x)); }   // no presence lift for music
};
static MiniVoicing speechEq, musicEq;              // separate filter state for each source

// Linear up to 24000, then a tanh knee towards full scale: loud peaks round off instead of clipping.
static int16_t soft_clip(float v) {
  constexpr float kKnee = 24000.f, kHeadroom = 32767.f - kKnee;
  float mag = fabsf(v);
  if (mag > kKnee) mag = kKnee + kHeadroom * tanhf((mag - kKnee) / kHeadroom);
  return (int16_t)(v < 0 ? -mag : mag);
}

// One output frame: the sample in every slot the DAC may read (the first of each half of the frame), zero elsewhere.
static inline void put_frame(int16_t* frame, int16_t v) {
  for (int k = 0; k < kSlots; k++) frame[k] = (kSlots == 2 || k % 2 == 0) ? v : 0;
}

#if AIRPLAY_ENABLED
// AirPlay music on the minis: mono like the speech, with the protective high-pass and the box dip but not the presence
// lift. The relay's speech ducks it (airplay_duck() in the main loop); the AirPlay volume is the receiver's, the device
// level applies to everything.
static int16_t musicFrames[960 * 2];
// A block written now is heard after what the I2S DMA still holds: up to 6 descriptors of 240 frames (the write waits
// for a free one), so about 1320 frames.
static constexpr int64_t kI2sDelayNs = 1320LL * 1000000000LL / CODEC_RATE;
static bool mini_music(float* mono, size_t frames) {
  bool have = airplay_render(musicFrames, frames, esp_timer_get_time() * 1000LL + kI2sDelayNs);
  for (size_t i = 0; i < frames; i++) {
    float x = have ? 0.5f * ((float)musicFrames[2 * i] + (float)musicFrames[2 * i + 1]) : 0.f;
    mono[i] = musicEq.music(x);                      // run the filters on silence too, so they settle
  }
  return have;
}
static void mini_music_block() {                   // 10 ms of music while no speech plays
  static float mono[CODEC_RATE / 100];
  static int16_t frames[CODEC_RATE / 100 * kSlots];
  mini_music(mono, CODEC_RATE / 100);
  for (int i = 0; i < CODEC_RATE / 100; i++) put_frame(frames + kSlots * i, (int16_t)(soft_clip(mono[i]) * miniGain));
  outLevel = 0;
  i2sWritten += i2s.write((uint8_t*)frames, sizeof frames);
}
#endif

static void play_task(void*) {
  static int16_t speech[SPK_RATE / 50];
  static int16_t frames[SPK_RATE / 50 * 2 * kSlots];   // 20 ms at CODEC_RATE, kSlots samples a frame
#if AIRPLAY_ENABLED
  static float music[SPK_RATE / 50 * 2];
#endif
  Primer primer;
  for (;;) {
    bool musicOn = airplay_active();
    if (!primer.ready()) {
#if AIRPLAY_ENABLED
      if (musicOn) { mini_music_block(); continue; }
#endif
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    size_t n = take_speech(speech, sizeof speech / 2, speech_wait(musicOn));
    if (!n) {
      primer.ran_dry();
      continue;
    }
#if AIRPLAY_ENABLED
    bool mixed = musicOn && mini_music(music, 2 * n);
#endif
    int64_t sum = 0;
    for (size_t i = 0; i < n; i++) {
      float pair[2];
      upsampler.push(speech[i], pair[0], pair[1]);
      for (int j = 0; j < 2; j++) {
        float y = speechEq.speech(pair[j]);
#if AIRPLAY_ENABLED
        if (mixed) y += music[2 * i + j];
#endif
        int16_t v = soft_clip(y);
        sum += abs(v);                               // the eyes follow the speech, not the volume
        put_frame(frames + kSlots * (2 * i + j), (int16_t)(v * miniGain));
      }
    }
    outLevel = (uint8_t)min<int64_t>(255, sum / (int64_t)(2 * n) / 64);
    i2sWritten += i2s.write((uint8_t*)frames, n * 2 * kSlots * sizeof(int16_t));
  }
}
#endif  // !SPEAKER_DSP

// ==== microphone ======================================================================================================
#if !AUDIO_ECHO_REF
// 20 ms of stereo at CODEC_RATE in, 20 ms at MIC_RATE out. The wake engine gets both mics; the relay gets MIC1 (left).
static void mic_task(void*) {
  static int16_t raw[CODEC_RATE / 50 * 2];
  static int16_t pair[MIC_RATE / 50 * 2];
  static int16_t left[MIC_RATE / 50];
  for (;;) {
    size_t frames = i2s.readBytes((char*)raw, sizeof raw) / 4;
    if (!frames) continue;
    size_t n = decimator.run(raw, frames, pair, MIC_RATE / 50);
    if (!n) {
      vTaskDelay(1);
      continue;
    }
    if (!wakePaused) wake_feed(pair, n);
    for (size_t i = 0; i < n; i++) left[i] = pair[2 * i];
    mic_out(left, n);
  }
}
#else
// The minis: 20 ms of four TDM slots at CODEC_RATE in. The first microphone and the reference (the DAC's output, what
// the amplifier is given) are brought to MIC_RATE together, collected into the echo canceller's chunks and, while something plays or
// has just played, cancelled; the result goes to the wake engine and, during a turn, to the relay.
static aec_handle_t* aec = nullptr;
static volatile uint32_t aecChunks = 0;            // chunks the canceller has processed, for AUDIO?
static volatile uint16_t micLevel = 0, refLevel = 0;   // mean |x| of the last chunk, for AUDIO?
static volatile uint16_t refPeak = 0;              // highest |x| of the reference since the last AUDIO? (clipping check)
static volatile uint32_t micStackFree = 0;         // bytes of mic_task's stack never used, once measured
// mic_task's stack: the decimator, the chunk loop and the wake feed need little (their buffers are static), but
// aec_process() runs Espressif's canceller on this stack and its use is not documented; esp-sr's own examples give
// the task that feeds its front end 8 KB. 8 KB in internal RAM, and the unused part is logged once the canceller has
// run (and shown by AUDIO?), so the first hardware run shows the margin.
static constexpr uint32_t kMicStackBytes = 8192;
static bool echo_expected() {
  static uint32_t lastPlayed = 0;
  bool playing = playBusy || queuedBytes.load() > 0;
#if AIRPLAY_ENABLED
  playing = playing || airplay_active();
#endif
  if (playing) lastPlayed = millis();
  return playing || millis() - lastPlayed < 500;     // the room still rings for a moment
}
static void mic_task(void*) {
  static int16_t raw[CODEC_RATE / 50 * kSlots];
  static int16_t two[CODEC_RATE / 50 * 2];           // microphone, reference
  static int16_t pair[MIC_RATE / 50 * 2];
  static int16_t feed[MIC_RATE / 50 * 2];
  int chunk = aec ? aec_get_chunksize(aec) : MIC_RATE / 50;
  // esp_aec.h asks for input, reference and output from heap_caps_aligned_alloc() with 16-byte alignment.
  const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  int16_t* micIn = (int16_t*)heap_caps_aligned_alloc(16, chunk * sizeof(int16_t), caps);
  int16_t* refIn = (int16_t*)heap_caps_aligned_alloc(16, chunk * sizeof(int16_t), caps);
  int16_t* clean = (int16_t*)heap_caps_aligned_alloc(16, chunk * sizeof(int16_t), caps);
  if (!micIn || !refIn || !clean) {
    Serial.println("[audio] no memory for the microphone buffers");
    vTaskDelete(nullptr);
  }
  int filled = 0;
  for (;;) {
    size_t frames = i2s.readBytes((char*)raw, sizeof raw) / (kSlots * sizeof(int16_t));
    if (!frames) continue;
    int peak = refPeak;                              // on the ADC's own samples, before the decimator's filter
    for (size_t f = 0; f < frames; f++) {
      two[2 * f] = raw[kSlots * f + TDM_SLOT_MIC];
      two[2 * f + 1] = raw[kSlots * f + TDM_SLOT_REF];
      peak = max(peak, abs((int)two[2 * f + 1]));
    }
    refPeak = (uint16_t)min(peak, 65535);
    size_t n = decimator.run(two, frames, pair, MIC_RATE / 50);
    if (!n) {
      vTaskDelay(1);
      continue;
    }
    for (size_t i = 0; i < n; i++) {
      micIn[filled] = pair[2 * i];
      refIn[filled] = pair[2 * i + 1];
      if (++filled < chunk) continue;
      filled = 0;
      int64_t m = 0, r = 0;
      for (int k = 0; k < chunk; k++) { m += abs(micIn[k]); r += abs(refIn[k]); }
      micLevel = (uint16_t)min<int64_t>(65535, m / chunk);
      refLevel = (uint16_t)min<int64_t>(65535, r / chunk);
      bool echo = echo_expected();
#if !WAKE_ESPSR
      wake_engine_set_echo(echo);                    // the wake engine is stricter while the device hears itself
#endif
      if (aec && echo) {
        aec_process(aec, micIn, refIn, clean);
        if (++aecChunks == 100) {                    // the canceller has run: its stack use is in the high-water mark
          micStackFree = uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
          Serial.printf("[audio] mic task: %lu of %lu stack bytes never used\n", (unsigned long)micStackFree,
                        (unsigned long)kMicStackBytes);
        }
      } else {
        memcpy(clean, micIn, chunk * sizeof(int16_t));
      }
      for (int at = 0; at < chunk; at += MIC_RATE / 50) {      // the wake engine takes 20 ms at a time, as stereo
        int count = min(chunk - at, MIC_RATE / 50);
        for (int k = 0; k < count; k++) feed[2 * k] = feed[2 * k + 1] = clean[at + k];
        if (!wakePaused) wake_feed(feed, count);
      }
      mic_out(clean, chunk);
    }
  }
}
#endif

// ==== volume API ======================================================================================================
static void (*volumeListener)() = nullptr;

static float level_db(int level) {
#if SPEAKER_DSP
  return spk::VOLUME_DB[level];
#else
  return kMiniLevelDb[level];
#endif
}

static void push_output_state() {
#if SPEAKER_DSP
  if (S) dsp().set_volume_db(spk::VOLUME_DB[volLevel]);
  // A chip that is restarting or was given up on stays in shutdown (set_mute would take it out); a chip that refuses
  // the mute state has lost its set-up, and amp_service restarts it.
  if (ampExt && !ampGaveUp && !ampNeedRestart && !tas2780::set_mute(output_silenced())) ampNeedRestart = true;
#else
  apply_mini_gain();
#endif
  if (dac) es8311_voice_mute(dac, output_silenced());
}

static void save_audio_prefs() {
  Preferences nvs;
  nvs.begin("audio", false);
  nvs.putUChar("vol10", (uint8_t)volLevel);
  nvs.putBool("mute", muted);
  nvs.end();
}

void audio_on_volume_change(void (*cb)()) { volumeListener = cb; }
int audio_volume_level() { return volLevel; }
int audio_volume_levels() { return kLevels; }
bool audio_muted() { return muted; }

void audio_set_volume_level(int level, bool chime, bool unmute) {
  volLevel = constrain(level, 0, kLevels - 1);
  if (unmute) muted = false;
  push_output_state();
  save_audio_prefs();
  Serial.printf("[audio] volume %d of %d (%.0f dB)%s\n", volLevel + 1, kLevels, level_db(volLevel), muted ? ", muted" : "");
  if (chime && !output_silenced()) audio_chime(2);
  if (volumeListener) volumeListener();
}

void audio_set_muted(bool on) {
  if (on == muted) return;
  muted = on;
  push_output_state();
  save_audio_prefs();
  Serial.printf("[audio] %s\n", muted ? "muted" : "unmuted");
  if (volumeListener) volumeListener();
}

void audio_mute_bypass(bool on) {
  if (on == muteBypass) return;
  muteBypass = on;
  push_output_state();
}

// ==== start-up ========================================================================================================
static void load_audio_prefs() {
  Preferences nvs;
  nvs.begin("audio", true);
  volLevel = constrain((int)nvs.getUChar("vol10", 5), 0, kLevels - 1);
  muted = nvs.getBool("mute", false);
  nvs.end();
}

void audio_init() {
  load_audio_prefs();
  upsampler.design();
  decimator.design();
#if SPEAKER_DSP
  void* mem = heap_caps_calloc(1, sizeof(SpkState), MALLOC_CAP_SPIRAM);
  if (!mem) mem = heap_caps_calloc(1, sizeof(SpkState), MALLOC_CAP_8BIT);
  S = new (mem) SpkState();
  spk_store_load();
  amp_setting_load();
  amp_prepare();                                     // an external amplifier, if one answers: decides the staging
  spk_reload(true);                                  // fits the box EQ (a few ms) and picks the DAC level used below
  dsp().set_volume_db(spk::VOLUME_DB[volLevel]);
  Serial.printf("[spk] profile %s: %s; amplifier: %s\n", spkProfile, dsp().design().prof.desc, spk_amp().name);
#else
  speechEq.design(CODEC_RATE);
  musicEq.design(CODEC_RATE);
  apply_mini_gain();
#endif
#if AUDIO_ECHO_REF
  // One microphone, MIC_RATE, the low-cost mode Espressif recommends for speech recognition; filter length 4 as in
  // esp-sr's own front end.
  aec = aec_create(MIC_RATE, 4, 1, AEC_MODE_SR_LOW_COST);
  if (!aec) Serial.println("[audio] echo canceller not created: the wake word will not be heard while it speaks");
#else
  pinMode(PIN_PA_EN, OUTPUT);
  digitalWrite(PIN_PA_EN, LOW);                      // off until the DAC is running (below)
#endif
  i2s.setPins(PIN_I2S_BCK, PIN_I2S_LRCK, PIN_I2S_DOUT, PIN_I2S_DIN, PIN_I2S_MCLK);
  bool port = kSlots == 4
      ? i2s.begin(I2S_MODE_TDM, CODEC_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, 0x0F)   // slots 0 to 3
      : i2s.begin(I2S_MODE_STD, CODEC_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  if (!port) Serial.println("[audio] I2S did not start");
  if (!start_adc()) Serial.println("[audio] ES7210 microphone ADC did not start");
  if (!start_dac()) Serial.println("[audio] ES8311 speaker DAC did not start");
  // The amplifier comes on last: with the clocks running and the DAC set up and settled, so the DAC's start-up (its
  // reference and output stage charging) is not played as a pop.
  delay(50);
#if AUDIO_ECHO_REF
  expander_write(EXIO_PA_EN, true);
#elif SPEAKER_DSP
  if (ampExt) amp_start();                           // the NS4150B stays off; amp_start turns it on if the TAS2780 does not start
  else digitalWrite(PIN_PA_EN, HIGH);
#else
  digitalWrite(PIN_PA_EN, HIGH);
#endif
  speechRing = xRingbufferCreateWithCaps(kSpeechRingBytes, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_SPIRAM);
  micRing = xRingbufferCreateWithCaps(kMicRingBytes, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_SPIRAM);
  micLock = xSemaphoreCreateMutex();
  auto* preBuf = (int16_t*)heap_caps_malloc(kPreRollSamples * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (preBuf) preRoll.attach(preBuf, kPreRollSamples);
  else Serial.println("[audio] no memory for the pre-roll: wake-word turns start at the detection");
  xTaskCreatePinnedToCore(play_task, "play", 6144, nullptr, 5, nullptr, 0);
#if AUDIO_ECHO_REF
  xTaskCreatePinnedToCore(mic_task, "mic", kMicStackBytes, nullptr, 4, nullptr, 1);
#else
  xTaskCreatePinnedToCore(mic_task, "mic", 6144, nullptr, 4, nullptr, 1);   // decimator and wake feed only
#endif
}

void audio_loop() {
#if SPEAKER_DSP
  amp_service();
#endif
}

// ==== streams =========================================================================================================
static void drain(RingbufHandle_t ring) {
  size_t n;
  while (void* item = xRingbufferReceive(ring, &n, 0)) vRingbufferReturnItem(ring, item);
}

size_t audio_read_mic(int16_t* out, size_t maxSamples, uint32_t timeoutMs) {
  size_t bytes = 0;
  void* item = xRingbufferReceiveUpTo(micRing, &bytes, pdMS_TO_TICKS(timeoutMs), maxSamples * 2);
  if (!item) return 0;
  memcpy(out, item, bytes);
  vRingbufferReturnItem(micRing, item);
  return bytes / 2;
}

size_t audio_mic_stream(bool on, bool withPreRoll, int64_t* endUs) {
  xSemaphoreTake(micLock, portMAX_DELAY);
  size_t sent = 0;
  if (on) drain(micRing);                            // a new turn starts with fresh audio
  if (on && !micStreaming) {
    if (withPreRoll) {
      sent = preRoll.read([](const int16_t* p, size_t n) { xRingbufferSend(micRing, p, n * sizeof(int16_t), 0); });
      if (endUs) *endUs = preRollEndUs;
    }
  }
  if (!on) preRoll.clear();                          // the next pre-roll holds nothing of this turn
  micStreaming = on;
  xSemaphoreGive(micLock);
  return sent;
}

void audio_play(const int16_t* samples, size_t count) {
  if (xRingbufferSend(speechRing, samples, count * 2, pdMS_TO_TICKS(20)) == pdTRUE) queuedBytes += (int32_t)(count * 2);
  else Serial.println("[audio] speech ring full, samples dropped");
}

void audio_stream_begin() {
  streamEnded = false;
  gapCount = 0;
}

void audio_stream_end() {
  streamEnded = true;
  if (uint32_t gaps = gapCount.load()) Serial.printf("[audio] the reply ran dry %lu times\n", (unsigned long)gaps);
}

void audio_flush_playback() {
  drain(speechRing);
  queuedBytes = 0;
  streamEnded = true;
}

bool audio_playing() { return playBusy || queuedBytes.load() > 0; }
uint8_t audio_out_level() { return outLevel; }

// ==== chimes ==========================================================================================================
// Short bell notes rendered at SPK_RATE into the speech ring, so they take the same path as speech. Each note is a
// sine plus a quarter of its octave, with a 5 ms fade-in and an exponential decay.
struct Note { float hz; uint16_t ms; };

static size_t render_note(const Note& note, float amplitude, int16_t* out) {
  size_t count = (size_t)SPK_RATE * note.ms / 1000;
  const float w = 2 * (float)M_PI * note.hz / SPK_RATE;
  for (size_t i = 0; i < count; i++) {
    float fade = i < 120 ? i / 120.f : 1.f;
    float decay = expf(-4.0f * i / count);
    out[i] = (int16_t)(amplitude * fade * decay * (sinf(w * i) + 0.25f * sinf(2 * w * i)));
  }
  return count;
}

void audio_chime(int kind) {
  static const Note kReady[] = { {1046.5f, 160}, {1568.0f, 300} };               // C6 then G6
  static const Note kAlarm[] = { {1318.5f, 180}, {1568.0f, 180}, {2093.0f, 320} };   // E6 G6 C7
  static const Note kTick[] = { {1760.0f, 140} };                                // A6
  static int16_t* pcm = (int16_t*)heap_caps_malloc(SPK_RATE * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
  if (!pcm) return;
  const Note* notes = kReady;
  size_t count = 2;
  float amplitude = 7000;
  if (kind == 1) { notes = kAlarm; count = 3; amplitude = 9000; }
  else if (kind == 2) { notes = kTick; count = 1; amplitude = 8000; }
  size_t len = 0;
  for (size_t i = 0; i < count; i++) len += render_note(notes[i], amplitude, pcm + len);
  memset(pcm + len, 0, SPK_RATE / 8 * sizeof(int16_t));   // 125 ms of silence after the last note
  len += SPK_RATE / 8;
  streamEnded = true;                                // nothing more is coming: no jitter wait
  audio_play(pcm, len);
}

// ==== wake word glue ==================================================================================================
#if !WAKE_ESPSR
// The bots' own microWakeWord models (wake_store.cpp loads them, wake_tflm.cpp runs them) on the left microphone.
#include "wake_engine.h"
#include "wake_store.h"
static bool modelsLoaded = false;

static void on_engine_wake() {
  wakePaused = true;                                 // the turn resumes it when it is over
  if (wakeCb) wakeCb();
}

static void wake_feed(const int16_t* stereo, size_t frames) {
  static int16_t left[MIC_RATE / 50];
  if (!modelsLoaded) return;
  if (frames > MIC_RATE / 50) frames = MIC_RATE / 50;
  for (size_t i = 0; i < frames; i++) left[i] = stereo[2 * i];
  wake_engine_feed(left, frames);
}

bool wake_begin(void (*cb)()) {
  wakeCb = cb;
  modelsLoaded = wake_store_begin(on_engine_wake);
  if (modelsLoaded) wakePaused = false;
  return modelsLoaded;
}

void wake_pause() {
  wakePaused = true;
  if (modelsLoaded) wake_engine_set_enabled(false);
}

void wake_resume() {
  if (!modelsLoaded) return;
  wake_engine_set_enabled(true);
  wakePaused = false;
}

const char* wake_last_bot() { return modelsLoaded ? wake_store_last_bot() : ""; }

bool wake_last_detection(int64_t* atUs, uint32_t* riseMs) { return modelsLoaded && wake_engine_last_fire(atUs, riseMs); }

#if STOP_WORD
#include "stop_model.h"
#endif
bool wake_stop_begin(void (*onStop)()) {
#if STOP_WORD
  if (!modelsLoaded) return false;                   // the engine runs only with the bots' models
  auto* copy = (uint8_t*)heap_caps_aligned_alloc(16, sizeof kStopModel, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!copy) return false;
  memcpy(copy, kStopModel, sizeof kStopModel);
  wake_engine_set_stop_callback(onStop);
  const char* why = wake_engine_add(WAKE_MAX_MODELS, copy, sizeof kStopModel, kStopCutoff, kStopWindow, kStopArena);
  Serial.printf("[wake] stop word %s\n", why ? why : "loaded");
  return !why;
#else
  (void)onStop;
  return false;
#endif
}

void wake_stop_listen(bool on) {
#if STOP_WORD
  if (modelsLoaded) wake_engine_set_stop(on);
#else
  (void)on;
#endif
}
#else
// Build option WAKE_ESPSR=1: Espressif's WakeNet ("Hi ESP") from the srmodels partition, through the esp-sr audio
// front end with every other stage (echo cancelling, noise suppression, VAD, AGC) switched off.
namespace espsr {
const esp_afe_sr_iface_t* api = nullptr;
esp_afe_sr_data_t* session = nullptr;
int16_t* chunk = nullptr;
int chunkFrames = 0, channels = 0, filled = 0;

volatile int64_t detectedUs = 0;

void detect_task(void*) {
  for (;;) {
    afe_fetch_result_t* res = api->fetch_with_delay(session, pdMS_TO_TICKS(500));
    if (!res || res->ret_value == ESP_FAIL || res->wakeup_state != WAKENET_DETECTED || wakePaused) continue;
    detectedUs = esp_timer_get_time();
    Serial.println("[wake] Hi ESP");
    wakePaused = true;
    if (wakeCb) wakeCb();
  }
}
}  // namespace espsr

static void wake_feed(const int16_t* stereo, size_t frames) {
  using namespace espsr;
  if (!session) return;
  for (size_t f = 0; f < frames; f++) {
    for (int c = 0; c < channels; c++) chunk[filled * channels + c] = stereo[2 * f + (c < 2 ? c : 0)];
    if (++filled < chunkFrames) continue;
    api->feed(session, chunk);
    filled = 0;
  }
}

bool wake_begin(void (*cb)()) {
  using namespace espsr;
  wakeCb = cb;
  srmodel_list_t* models = esp_srmodel_init("model");
  if (!models) {
    Serial.println("[wake] no srmodels partition");
    return false;
  }
  const char* mics = "MM";                           // two channels, no playback reference (the minis feed the
                                                     // echo-cancelled microphone twice)
  afe_config_t* cfg = afe_config_init(mics, models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
  if (!cfg) {
    Serial.println("[wake] esp-sr rejected the configuration");
    return false;
  }
  cfg->aec_init = cfg->se_init = cfg->ns_init = cfg->vad_init = cfg->agc_init = false;
  cfg->wakenet_init = true;
  cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
  cfg->afe_perferred_core = 1;
  Serial.printf("[wake] WakeNet model %s\n", cfg->wakenet_model_name ? cfg->wakenet_model_name : "none");
  api = esp_afe_handle_from_config(cfg);
  session = api ? api->create_from_config(cfg) : nullptr;
  afe_config_free(cfg);
  if (!session) {
    Serial.println("[wake] esp-sr front end not created");
    return false;
  }
  chunkFrames = api->get_feed_chunksize(session);
  channels = api->get_feed_channel_num(session);
  chunk = (int16_t*)heap_caps_malloc(chunkFrames * channels * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!chunk) {
    Serial.println("[wake] no memory for the feed chunk");
    return false;
  }
  xTaskCreatePinnedToCore(detect_task, "wake", 6144, nullptr, 5, nullptr, 1);
  Serial.printf("[wake] WakeNet listening: %d frames x %d channels per chunk\n", chunkFrames, channels);
  wakePaused = false;
  return true;
}

void wake_pause() {
  wakePaused = true;
  espsr::filled = 0;
}

void wake_resume() {
  if (!espsr::session) return;
  espsr::api->reset_buffer(espsr::session);
  wakePaused = false;
}

const char* wake_last_bot() { return ""; }

bool wake_last_detection(int64_t* atUs, uint32_t* riseMs) {   // WakeNet says nothing about its score
  if (!espsr::detectedUs) return false;
  *atUs = espsr::detectedUs;
  *riseMs = UINT32_MAX;
  return true;
}
bool wake_stop_begin(void (*)()) { return false; }
void wake_stop_listen(bool) {}
#endif

// ==== serial diagnostics ==============================================================================================
// TONE: 1 s at 1 kHz through the speech path. MIC: 2 s of level statistics. MICDUMP: 3 s of the uplink as hex lines
// ("[dump] begin 16000", "[dump] <hex>", "[dump] end N"). AUDIO?: counters. VOL n, CHIME, SPK ..., and the wake tests.
static void diag_tone() {
  static int16_t* pcm = (int16_t*)heap_caps_malloc(SPK_RATE * sizeof(int16_t), MALLOC_CAP_SPIRAM);
  if (!pcm) return;
  for (int i = 0; i < SPK_RATE; i++) pcm[i] = (int16_t)(8000 * sinf(2 * (float)M_PI * 1000 * i / SPK_RATE));
  uint32_t before = i2sWritten, start = millis();
  streamEnded = true;
  audio_play(pcm, SPK_RATE);
  while (audio_playing() && millis() - start < 3000) delay(10);
  Serial.printf("[audio] TONE took %lu ms, %lu bytes to I2S, %ld still queued", (unsigned long)(millis() - start),
                (unsigned long)(i2sWritten - before), (long)queuedBytes.load());
#if SPEAKER_DSP
  Serial.printf(", amplifier %s, board amplifier enable %d", ampExt ? "TAS2780" : "NS4150B", digitalRead(PIN_PA_EN));
#elif defined(PIN_PA_EN)
  Serial.printf(", amplifier enable %d", digitalRead(PIN_PA_EN));
#endif
  Serial.println();
}

static void diag_mic_level() {
  static int16_t block[MIC_RATE / 50];
  size_t total = 0;
  int64_t magnitude = 0;
  int peak = 0;
  audio_mic_stream(true);
  for (uint32_t start = millis(); millis() - start < 2000;) {
    size_t n = audio_read_mic(block, MIC_RATE / 50, 50);
    total += n;
    for (size_t i = 0; i < n; i++) {
      int a = abs(block[i]);
      magnitude += a;
      if (a > peak) peak = a;
    }
  }
  audio_mic_stream(false);
  Serial.printf("[audio] MIC: %u samples in 2 s (about %d expected), mean |x| %ld, peak %d\n", (unsigned)total, MIC_RATE * 2,
                (long)(total ? magnitude / (int64_t)total : 0), peak);
}

static void diag_mic_dump() {
  static int16_t block[MIC_RATE / 50];
  size_t total = 0;
  audio_mic_stream(true);
  Serial.printf("[dump] begin %d\n", MIC_RATE);
  for (uint32_t start = millis(); millis() - start < 3000;) {
    size_t n = audio_read_mic(block, MIC_RATE / 50, 50);
    if (!n) continue;
    total += n;
    Serial.print("[dump] ");
    for (size_t i = 0; i < n; i++) Serial.printf("%04x", (uint16_t)block[i]);
    Serial.println();
  }
  audio_mic_stream(false);
  Serial.printf("[dump] end %u\n", (unsigned)total);
}

void audio_debug_command(const String& c) {
  if (c == "TONE") diag_tone();
  else if (c == "MIC") diag_mic_level();
  else if (c == "MICDUMP") diag_mic_dump();
  else if (c.startsWith("VOL ")) audio_set_volume_level(c.substring(4).toInt() - 1, true);
  else if (c == "CHIME") audio_chime(0);
#if !WAKE_ESPSR
  else if (c.startsWith("CUTOFF ") || c.startsWith("ECHOGUARD ") || c == "WAKE?" || c == "WAKETEST OFF") wake_store_debug(c);
  else if (c == "WAKETEST ON") {
    wake_store_debug(c);
    wakePaused = false;
  }
#endif
#if SPEAKER_DSP
  else if (c.startsWith("SPK")) spk_command(c);
#endif
  else if (c == "AUDIO?") {
    Serial.printf("[audio] %lu bytes to I2S, %ld queued, %s", (unsigned long)i2sWritten.load(), (long)queuedBytes.load(),
                  playBusy ? "playing" : "idle");
#if SPEAKER_DSP
    Serial.printf(", amplifier %s, board amplifier enable %d, speaker profile %s", spk_amp().name, digitalRead(PIN_PA_EN), spkProfile);
#endif
#if AUDIO_ECHO_REF
    Serial.printf(", echo canceller %s, %lu chunks cancelled, last chunk mean |x| microphone %u, reference %u, "
                  "reference peak %u since the last AUDIO? (MIC3 gain %d dB), mic task stack unused %lu bytes",
                  aec ? "on" : "missing", (unsigned long)aecChunks, (unsigned)micLevel, (unsigned)refLevel,
                  (unsigned)refPeak, ECHO_REF_GAIN_DB, (unsigned long)micStackFree);
    refPeak = 0;
#endif
    Serial.println();
  }
}

#endif  // AUDIO_ES8311_ES7210
