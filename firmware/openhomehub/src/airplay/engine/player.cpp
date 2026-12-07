#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "player.h"
#include "alac_decoder.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ap {

static const double kReseekSec = 0.020;      // SPEC 5.5: re-seek only beyond 20 ms
static const double kAheadSec = 0.5;         // decode this far ahead of the play position
static const double kKeepBehindSec = 0.1;    // PCM kept behind the play position (for small re-seeks)
static const double kRetransmitWaitSec = 0.05;
static const int64_t kAnnounceTimeoutNs = 7000000000LL;   // SPEC 4.2.2: realtime anchor lost after 7 s

// ---------------- Fifo ----------------
void Player::Fifo::init(size_t cap) { buf_.assign(cap * 2, 0); cap_ = cap; clear(); }
void Player::Fifo::append(const int16_t* st, size_t n) {
  if (n > cap_) { st += 2 * (n - cap_); start_ += (uint32_t)(n - cap_); n = cap_; }
  if (count_ + n > cap_) drop_front(count_ + n - cap_);
  for (size_t i = 0; i < n; i++) {
    size_t at = (head_ + count_ + i) % cap_;
    buf_[2 * at] = st[2 * i];
    buf_[2 * at + 1] = st[2 * i + 1];
  }
  count_ += n;
}
void Player::Fifo::append_silence(size_t n) {
  static const int16_t z[2 * 256] = {0};
  while (n) { size_t k = n > 256 ? 256 : n; append(z, k); n -= k; }
}
void Player::Fifo::drop_front(size_t n) {
  if (n > count_) n = count_;
  head_ = (head_ + n) % (cap_ ? cap_ : 1);
  count_ -= n;
  start_ += (uint32_t)n;
}
size_t Player::Fifo::read(uint32_t rtp, int16_t* out, size_t n) const {
  int32_t off = ts_diff(rtp, start_);
  if (off < 0 || (size_t)off >= count_) return 0;
  size_t k = count_ - (size_t)off < n ? count_ - (size_t)off : n;
  for (size_t i = 0; i < k; i++) {
    size_t at = (head_ + (size_t)off + i) % cap_;
    out[2 * i] = buf_[2 * at];
    out[2 * i + 1] = buf_[2 * at + 1];
  }
  return k;
}

// ---------------- Player ----------------
Player::Player(Platform& plat, PtpFollower& ptp, int outputRate) : plat_(plat), ptp_(ptp), outRate_(outputRate) {
  fifo_.init(2 * 48000);   // 2 s at the highest stream rate
  decBuf_.resize(2 * 4096);
  pullBuf_.resize(2 * 512);
}
Player::~Player() { stop(); }

void Player::start() {
  std::lock_guard<std::mutex> l(mu_);
  if (running_) return;
  running_ = true;
  plat_.before_thread(ThreadRole::Decode, "ap_decode");
  thread_ = std::thread([this] { decode_loop(); });
}
void Player::stop() {
  { std::lock_guard<std::mutex> l(mu_); if (!running_) return; running_ = false; }
  cv_.notify_all();
  spaceCv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void Player::clear_pcm() {
  fifo_.clear();
  fifoValid_ = false;
  started_ = false;
  wantValid_ = false;
  gen_++;
}

void Player::begin_stream(StreamKind kind, const AudioFormat* fmt, int spf, size_t storeBytes) {
  std::lock_guard<std::mutex> l(mu_);
  kind_ = kind;
  rtFormat_ = fmt;
  spf_ = spf > 0 ? spf : 352;
  storeCap_ = storeBytes;
  store_.clear();
  storeBytes_ = 0;
  lastExt_ = decodedExt_ = -1;
  flushPending_ = false;
  clear_pcm();
  decSsrc_ = 0xFFFFFFFF;
  st_ = PlayerStats();
  cv_.notify_all();
}

void Player::end_stream() {
  std::lock_guard<std::mutex> l(mu_);
  kind_ = StreamKind::None;
  store_.clear();
  storeBytes_ = 0;
  anchor_.valid = false;
  if (playing_) plat_.on_playing(false);
  playing_ = false;
  flushPending_ = false;
  clear_pcm();
  spaceCv_.notify_all();
}

int Player::seq_cmp(uint32_t a, uint32_t b) const {
  return kind_ == StreamKind::Buffered ? seq23_diff(a, b) : seq16_diff(a, b);
}
int64_t Player::extend_seq(uint32_t seq) {
  if (lastExt_ < 0) { lastExt_ = seq; return seq; }
  uint32_t mask = kind_ == StreamKind::Buffered ? 0x7FFFFF : 0xFFFF;
  int64_t ext = lastExt_ + seq_cmp(seq, (uint32_t)(lastExt_ & mask));
  if (ext > lastExt_) lastExt_ = ext;
  return ext;
}

bool Player::add_packet(uint32_t seq, uint32_t ts, uint32_t ssrc, const uint8_t* payload, size_t len) {
  std::lock_guard<std::mutex> l(mu_);
  if (kind_ == StreamKind::None) return false;
  int64_t ext = extend_seq(seq);
  if (decodedExt_ >= 0 && ext <= decodedExt_) { st_.lateDrops++; return false; }
  Pkt p{ext, seq, ts, ssrc, std::vector<uint8_t>(payload, payload + len)};
  if (store_.empty() || ext > store_.back().ext) store_.push_back(std::move(p));
  else {
    auto it = store_.begin();
    while (it != store_.end() && it->ext < ext) ++it;
    if (it != store_.end() && it->ext == ext) return false;   // duplicate (e.g. a retransmit that crossed)
    store_.insert(it, std::move(p));
  }
  storeBytes_ += len;
  st_.packets++;
  st_.ssrc = ssrc;
  if (kind_ == StreamKind::Realtime)
    while (storeBytes_ > storeCap_ && store_.size() > 1) { storeBytes_ -= store_.front().data.size(); store_.pop_front(); st_.lateDrops++; }
  cv_.notify_one();
  return true;
}

bool Player::wait_space(size_t bytes, int timeoutMs) {
  std::unique_lock<std::mutex> lk(mu_);
  return spaceCv_.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] {
    return kind_ == StreamKind::None || !running_ || store_.empty() || storeBytes_ + bytes <= storeCap_;
  });
}

void Player::set_anchor(const Anchor& a) {
  std::lock_guard<std::mutex> l(mu_);
  bool moved = !anchor_.valid || a.rtp != anchor_.rtp || a.masterNs != anchor_.masterNs || a.clockId != anchor_.clockId;
  anchor_ = a;
  anchor_.valid = true;
  if (moved) anchorRecvLocal_ = plat_.now_ns();
  cv_.notify_all();
}

void Player::set_rate(bool playing) {
  std::lock_guard<std::mutex> l(mu_);
  if (playing_ != playing) plat_.on_playing(playing);
  playing_ = playing;
  if (!playing) started_ = false;   // pause: stop output at once, keep buffer and anchor (SPEC 2.8)
  cv_.notify_all();
}

void Player::drop_store_before(uint32_t untilSeq, bool all) {
  while (!store_.empty() && (all || seq_cmp(store_.front().seq, untilSeq) < 0)) {
    storeBytes_ -= store_.front().data.size();
    store_.pop_front();
  }
  if (all) { /* also packets out of order behind a newer one */ }
  else {
    for (auto it = store_.begin(); it != store_.end();) {
      if (seq_cmp(it->seq, untilSeq) < 0) { storeBytes_ -= it->data.size(); it = store_.erase(it); } else ++it;
    }
  }
  spaceCv_.notify_all();
}

void Player::flush_buffered(bool deferred, uint32_t fromSeq, uint32_t untilSeq) {
  std::lock_guard<std::mutex> l(mu_);
  if (deferred) {   // keep playing until fromSeq, then skip to untilSeq (next track already buffered)
    flushPending_ = true;
    flushFrom_ = fromSeq;
    flushUntil_ = untilSeq;
    plat_.log("[airplay] deferred flush armed");
    return;
  }
  // "until 0" means everything (SPEC 2.8 quirk)
  drop_store_before(untilSeq, untilSeq == 0);
  decodedExt_ = -1;
  lastExt_ = store_.empty() ? -1 : store_.back().ext;
  anchor_.valid = false;   // wait for a new anchor
  clear_pcm();
  decSsrc_ = 0xFFFFFFFF;   // fresh decoder state after a seek
  cv_.notify_all();
}

void Player::flush_realtime(uint32_t untilSeq) {
  std::lock_guard<std::mutex> l(mu_);
  drop_store_before(untilSeq, false);
  decodedExt_ = -1;
  lastExt_ = store_.empty() ? -1 : store_.back().ext;
  anchor_.valid = false;   // until the next 0xD7
  clear_pcm();
  cv_.notify_all();
}

void Player::set_volume_db(double db) {
  float g = db <= -144.0 ? 0.0f : (float)pow(10.0, (db < -30 ? -30 : db > 0 ? 0 : db) / 20.0);
  volTarget_ = g;
}
void Player::set_duck(float gain, int rampMs) { duckRampMs_ = rampMs > 1 ? rampMs : 1; duckTarget_ = gain; }

bool Player::anchor_local(int64_t now, int64_t& al) {
  if (!anchor_.valid) return false;
  if (kind_ == StreamKind::Realtime && now - anchorRecvLocal_ > kAnnounceTimeoutNs) return false;
  if (anchor_.clockId && ptp_.master_to_local(anchor_.clockId, (int64_t)anchor_.masterNs, now, al)) { st_.synced = true; return true; }
  // No usable PTP clock (yet): play against our own clock from when the anchor arrived (SPEC 8.5 phase 4).
  st_.synced = false;
  al = anchorRecvLocal_;
  return true;
}

// ---------------- decode thread ----------------
void Player::decode_loop() {
  std::unique_lock<std::mutex> lk(mu_);
  while (running_) {
    if (!decode_step(lk)) cv_.wait_for(lk, std::chrono::milliseconds(20));
  }
}

bool Player::decode_step(std::unique_lock<std::mutex>& lk) {
  if (kind_ == StreamKind::None || store_.empty() || !anchor_.valid || !playing_) return false;
  Pkt& p = store_.front();
  if (flushPending_ && seq_cmp(p.seq, flushFrom_) >= 0) {
    drop_store_before(flushUntil_, false);
    flushPending_ = false;
    plat_.log("[airplay] deferred flush done");
    return true;
  }
  const AudioFormat* fmt = kind_ == StreamKind::Realtime ? rtFormat_ : format_from_ssrc(p.ssrc);
  if (!fmt) {   // filler (SSRC 0) or a format we never advertised: skip; its time is covered by the gap logic
    if (p.ssrc && st_.decodeErrors++ < 3) plat_.log("[airplay] packet with unsupported SSRC, skipped");
    storeBytes_ -= p.data.size();
    store_.pop_front();
    spaceCv_.notify_all();
    return true;
  }
  int rate = fmt->rate;
  int frames = fmt->codec == Codec::AAC ? 1024 : spf_;
  // Where playback is (or should start).
  uint32_t target;
  if (wantValid_ && fifoValid_ && rate == fifoRate_) target = want_;
  else {
    int64_t now = plat_.now_ns(), al;
    if (!anchor_local(now, al)) return false;
    target = anchor_.rtp + (int32_t)floor((double)(now - al) * rate / 1e9);
  }
  if (fifoValid_ && rate != fifoRate_) {   // format change to another rate (e.g. AAC 44.1k -> ALAC 48k)
    fifo_.reset_at(p.ts);
    fifoRate_ = rate;
    started_ = false;
  }
  if (ts_diff(p.ts + (uint32_t)frames, target) <= 0) {   // entirely in the past
    storeBytes_ -= p.data.size();
    decodedExt_ = p.ext;
    store_.pop_front();
    st_.lateDrops++;
    spaceCv_.notify_all();
    return true;
  }
  if (fifoValid_ && !fifo_.empty()) {
    int32_t gap = ts_diff(p.ts, fifo_.end());
    if (gap > 0) {
      if (gap > 2 * rate) fifo_.reset_at(p.ts);
      else {
        // Realtime: a missing packet may still come as a retransmit; wait while 50 ms of audio is decoded ahead.
        if (kind_ == StreamKind::Realtime && ts_diff(fifo_.end(), target) > (int32_t)(rate * kRetransmitWaitSec)) return false;
        fifo_.append_silence((size_t)gap);
        st_.silenceGaps++;
      }
    }
  } else {
    fifo_.reset_at(p.ts);
    fifoRate_ = rate;
    fifoValid_ = true;
  }
  if (ts_diff(fifo_.end(), target) > (int32_t)(rate * kAheadSec)) return false;   // enough decoded

  Pkt pk = std::move(store_.front());
  store_.pop_front();
  storeBytes_ -= pk.data.size();
  decodedExt_ = pk.ext;
  spaceCv_.notify_all();
  uint32_t gen = gen_;
  uint32_t ssrcKey = kind_ == StreamKind::Realtime ? 1 : pk.ssrc;
  lk.unlock();

  if (!dec_ || ssrcKey != decSsrc_) {
    if (fmt->codec == Codec::ALAC) dec_.reset(make_alac_decoder((uint32_t)spf_, fmt->bits, fmt->rate));
    else dec_.reset(plat_.make_aac_decoder(fmt->rate));
    decSsrc_ = ssrcKey;
    decRate_ = fmt->rate;
    if (!dec_) plat_.log("[airplay] no decoder for this format");
  }
  int n = dec_ ? dec_->decode(pk.data.data(), pk.data.size(), decBuf_.data(), decBuf_.size() / 2) : -1;

  lk.lock();
  if (gen != gen_ || kind_ == StreamKind::None) return true;   // flushed meanwhile
  if (n < 0) {
    if (st_.decodeErrors++ < 5) {
      const char* why = dec_ ? dec_->error() : nullptr;
      ap_log(plat_, "[airplay] decode error%s%s", why ? ": " : "", why ? why : "");
    }
    n = 0;
  } else st_.decoded++;
  if (!fifoValid_) { fifo_.reset_at(pk.ts); fifoRate_ = rate; fifoValid_ = true; }
  int32_t skip = -ts_diff(pk.ts, fifo_.end());   // overlap with what we have
  if (fifo_.empty()) { fifo_.reset_at(pk.ts); skip = 0; }
  if (skip < 0) skip = 0;
  if (skip < n) fifo_.append(decBuf_.data() + 2 * skip, (size_t)(n - skip));
  return true;
}

// ---------------- render (speaker task) ----------------
size_t Player::render(int16_t* out, size_t frames, int64_t T) {
  memset(out, 0, frames * 4);
  if (fbuf_.size() < frames * 2) fbuf_.resize(frames * 2);
  size_t produced = 0;
  {
    std::lock_guard<std::mutex> l(mu_);
    int64_t al;
    if (kind_ == StreamKind::None || !playing_ || !fifoValid_ || !anchor_local(T, al)) {
      started_ = false;
      vol_ = volTarget_;   // no ramp needed across silence
      duck_ = duckTarget_;
      return 0;
    }
    int rate = fifoRate_;
    double ftRel = (double)(T - al) * rate / 1e9;   // frames after the anchor frame that should be heard at T
    if (!started_) {   // (re)start: position the resampler exactly on the frame due at T (SPEC 5.5)
      uint32_t FT = anchor_.rtp + (int32_t)floor(ftRel);
      want_ = FT;
      wantValid_ = true;
      cv_.notify_all();
      if (fifo_.empty() || ts_diff(fifo_.end(), FT) <= 0) return 0;   // the decoder has not reached it yet
      rs_.reset();
      drift_.reset();
      base_ = pushRtp_ = FT;
      started_ = true;
      st_.reseeks++;
    }
    double actual = (double)ts_diff(base_, anchor_.rtp) + rs_.read_position();
    double e = (ftRel - actual) / rate;   // > 0: we are behind
    st_.lastErrorMs = e * 1e3;
    if (fabs(e) > kReseekSec) {
      if (st_.reseeks < 50 || st_.reseeks % 100 == 0) {
        char b[96];
        snprintf(b, sizeof b, "[airplay] re-seek: off by %.1f ms", e * 1e3);
        plat_.log(b);
      }
      started_ = false;
      return 0;   // next block starts at the right frame
    }
    double eps = drift_.update(e, (double)frames / outRate_);
    st_.eps = eps;
    rs_.set_step((double)rate / outRate_ * (1 + eps));
    while (produced < frames) {
      size_t k = rs_.produce(&fbuf_[2 * produced], frames - produced);
      produced += k;
      if (produced >= frames) break;
      size_t want = pullBuf_.size() / 2;
      int32_t before = ts_diff(fifo_.start(), pushRtp_);
      if (before > 0) {   // the stream starts later than the play position: lead-in silence
        size_t n = (size_t)before < want ? (size_t)before : want;
        rs_.push_silence(n);
        pushRtp_ += (uint32_t)n;
        continue;
      }
      size_t got = fifo_.read(pushRtp_, pullBuf_.data(), want);
      if (got) { rs_.push(pullBuf_.data(), got); pushRtp_ += (uint32_t)got; }
      else { rs_.push_silence(256); pushRtp_ += 256; st_.underrunFrames += 256; }
    }
    want_ = pushRtp_;
    // keep a little PCM behind the play position, drop the rest
    int32_t behind = ts_diff(pushRtp_, fifo_.start()) - (int32_t)(rate * kKeepBehindSec);
    if (behind > 0) fifo_.drop_front((size_t)behind);
  }
  cv_.notify_all();
  // gains: AirPlay volume (20 ms ramp) and host ducking (its own ramp), then float -> int16
  float vt = volTarget_, dt = duckTarget_;
  float vstep = 1.0f / (0.020f * outRate_), dstep = 1.0f / (duckRampMs_ * 0.001f * outRate_);
  for (size_t i = 0; i < produced; i++) {
    if (vol_ != vt) vol_ = fabsf(vt - vol_) <= vstep ? vt : vol_ + (vt > vol_ ? vstep : -vstep);
    if (duck_ != dt) duck_ = fabsf(dt - duck_) <= dstep ? dt : duck_ + (dt > duck_ ? dstep : -dstep);
    float g = vol_ * duck_;
    for (int c = 0; c < 2; c++) {
      float v = fbuf_[2 * i + c] * g;
      out[2 * i + c] = (int16_t)(v > 32767.f ? 32767 : v < -32768.f ? -32768 : v);
    }
  }
  return produced;
}

PlayerStats Player::stats() {
  std::lock_guard<std::mutex> l(mu_);
  PlayerStats s = st_;
  s.storeBytes = storeBytes_;
  return s;
}

}  // namespace ap
#endif
