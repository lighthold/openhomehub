// The audio pipeline of the active session: decrypted packets -> store (compressed, PSRAM) -> decode thread ->
// PCM FIFO at the stream rate -> render() (called by the speaker task) -> resampler steered by the anchor and the
// PTP clock -> 48 kHz stereo with the AirPlay volume and the host's ducking applied.
#pragma once
#include <stdint.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "platform.h"
#include "../core/ptp.h"
#include "../core/resampler.h"
#include "../core/rtp.h"

namespace ap {

enum class StreamKind { None, Realtime, Buffered };

struct PlayerStats {
  uint32_t packets = 0, decoded = 0, decodeErrors = 0, lateDrops = 0, underrunFrames = 0, reseeks = 0, silenceGaps = 0;
  double lastErrorMs = 0, eps = 0;
  bool synced = false;   // anchor mapped through PTP (false: local fallback)
  size_t storeBytes = 0;
  uint32_t ssrc = 0;
};

class Player {
 public:
  Player(Platform& plat, PtpFollower& ptp, int outputRate = 48000);
  ~Player();
  void start();
  void stop();

  // Session control (RTSP thread). fmt: the realtime format (fixed); for buffered streams it comes from the SSRC.
  void begin_stream(StreamKind kind, const AudioFormat* fmt, int spf, size_t storeBytes);
  void end_stream();
  StreamKind kind() const { return kind_; }
  // A decrypted packet. Returns false if it was dropped (late or duplicate).
  bool add_packet(uint32_t seq, uint32_t ts, uint32_t ssrc, const uint8_t* payload, size_t len);
  // Buffered back-pressure: blocks until the store has room for `bytes` (or timeout / stream end). False on timeout.
  bool wait_space(size_t bytes, int timeoutMs);
  void set_anchor(const Anchor& a);      // SETRATEANCHORTIME with time, or a realtime 0xD7 announce
  void set_rate(bool playing);
  bool playing() const { return playing_; }
  // FLUSHBUFFERED. deferred = flushFrom given.
  void flush_buffered(bool deferred, uint32_t fromSeq, uint32_t untilSeq);
  void flush_realtime(uint32_t untilSeq);
  void set_volume_db(double db);
  void set_duck(float gain, int rampMs);   // host: assistant / alarm (SPEC 8.4)

  // Speaker side: fills `frames` stereo frames at the output rate that will be heard starting at local time
  // `localNs` (our monotonic clock). Returns the number of frames with AirPlay audio (0: all silence, out zeroed).
  size_t render(int16_t* out, size_t frames, int64_t localNs);
  bool active() const { return kind_ != StreamKind::None && playing_; }

  PlayerStats stats();

 private:
  struct Pkt { int64_t ext; uint32_t seq, ts, ssrc; std::vector<uint8_t> data; };
  class Fifo {
   public:
    void init(size_t capacityFrames);
    void clear() { count_ = 0; head_ = 0; }
    bool empty() const { return count_ == 0; }
    uint32_t start() const { return start_; }
    uint32_t end() const { return start_ + (uint32_t)count_; }
    size_t count() const { return count_; }
    void reset_at(uint32_t rtp) { clear(); start_ = rtp; }
    void append(const int16_t* st, size_t n);   // drops the oldest frames if full
    void append_silence(size_t n);
    void drop_front(size_t n);
    // Copies frames [rtp, rtp+n) that exist; returns how many were copied from rtp onward (contiguous).
    size_t read(uint32_t rtp, int16_t* out, size_t n) const;
   private:
    std::vector<int16_t> buf_;
    size_t cap_ = 0, head_ = 0, count_ = 0;
    uint32_t start_ = 0;
  };

  void decode_loop();
  bool decode_step(std::unique_lock<std::mutex>& lk);
  bool anchor_local(int64_t now, int64_t& anchorLocal);
  int64_t extend_seq(uint32_t seq);
  int seq_cmp(uint32_t a, uint32_t b) const;   // a - b in the stream's sequence space
  void drop_store_before(uint32_t untilSeq, bool all);
  void clear_pcm();

  Platform& plat_;
  PtpFollower& ptp_;
  const int outRate_;
  std::mutex mu_;
  std::condition_variable cv_, spaceCv_;
  std::thread thread_;
  bool running_ = false;

  StreamKind kind_ = StreamKind::None;
  const AudioFormat* rtFormat_ = nullptr;
  int spf_ = 352;
  size_t storeCap_ = 0, storeBytes_ = 0;
  std::deque<Pkt> store_;
  int64_t lastExt_ = -1;
  int64_t decodedExt_ = -1;   // highest packet ext seq taken by the decoder

  Anchor anchor_;
  int64_t anchorRecvLocal_ = 0;
  bool playing_ = false;
  bool flushPending_ = false;
  uint32_t flushFrom_ = 0, flushUntil_ = 0;

  // decoder (decode thread only)
  std::unique_ptr<AudioDecoder> dec_;
  uint32_t decSsrc_ = 0xFFFFFFFF;
  int decRate_ = 0;
  std::vector<int16_t> decBuf_;

  // PCM at the stream rate
  Fifo fifo_;
  int fifoRate_ = 44100;
  bool fifoValid_ = false;

  // render state
  bool started_ = false;
  uint32_t base_ = 0;         // rtp of resampler stream position 0
  uint32_t pushRtp_ = 0;      // next frame to push into the resampler
  uint32_t want_ = 0;         // where the decoder should be (pushRtp_, or the first desired frame)
  bool wantValid_ = false;
  Resampler rs_;
  DriftController drift_;
  std::vector<float> fbuf_;
  std::vector<int16_t> pullBuf_;
  uint32_t gen_ = 0;          // bumped by flushes: a decode in flight is discarded

  // gains (render only, targets set by others)
  std::atomic<float> volTarget_{1.0f}, duckTarget_{1.0f};
  std::atomic<int> duckRampMs_{100};
  float vol_ = 1.0f, duck_ = 1.0f;

  PlayerStats st_;
};

}  // namespace ap
