#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "ptp.h"
#include <string.h>

namespace ap {

static uint64_t be(const uint8_t* p, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }

bool ptp_parse(const uint8_t* p, size_t len, PtpMessage& m) {
  if (len < 34) return false;
  if ((p[1] & 0x0F) != 2) return false;   // PTPv2
  m = PtpMessage();
  m.type = p[0] & 0x0F;
  m.length = (uint16_t)be(p + 2, 2);
  m.flags = (uint16_t)be(p + 6, 2);
  m.correctionNs16 = (int64_t)be(p + 8, 8);
  m.clockId = be(p + 20, 8);
  m.port = (uint16_t)be(p + 28, 2);
  m.sequenceId = (uint16_t)be(p + 30, 2);
  m.logInterval = (int8_t)p[33];
  if (m.type == kPtpSync || m.type == kPtpFollowUp || m.type == kPtpAnnounce) {
    if (len < 44) return false;
    m.tsSeconds = be(p + 34, 6);
    m.tsNanos = (uint32_t)be(p + 40, 4);
  }
  if (m.type == kPtpAnnounce) {
    // originTimestamp(10) currentUtcOffset(2) reserved(1) priority1(1) clockQuality(4) priority2(1) grandmaster(8)
    if (len < 64) return false;
    m.priority1 = p[47];
    m.priority2 = p[52];
    m.grandmaster = be(p + 53, 8);
  }
  return true;
}

// ---- ClockTrack ----
// SPEC 5.3: a sample = master - local (at Sync arrival). A sample above the prediction (a faster path than seen so
// far) is taken at once. Samples below it are delayed packets; the estimate is only lowered when a whole window of
// them (2 s at 8 Syncs/s) stays below, and then by half the smallest deficit, at most 2.5 ms per step. That tracks the
// minimum-delay floor without following the jitter. The drift is a least-squares line through the floor points of
// the last 60 s.
static const int64_t kMaxLowerStep = 2500000;   // 2.5 ms
static const int kLowerWindow = 16;
static const int64_t kHistoryNs = 60000000000LL;
static const double kMaxRate = 500e-6;

int64_t ClockTrack::offset_at(int64_t localNs) const {
  return offset_ + (int64_t)(rate_ * (double)(localNs - refLocal_));
}

void ClockTrack::add_sample(int64_t masterNs, int64_t localRxNs) {
  int64_t sample = masterNs - localRxNs;
  if (samples_ == 0) {
    offset_ = sample; refLocal_ = localRxNs; firstLocal_ = localRxNs;
    hist_.push_back({localRxNs, sample});
  } else {
    int64_t pred = offset_at(localRxNs);
    lastDelay_ = pred - sample;
    if (sample >= pred) {
      offset_ = sample; refLocal_ = localRxNs; lowerCount_ = 0;
      hist_.push_back({localRxNs, sample});
    } else {
      int64_t deficit = pred - sample;
      if (lowerCount_ == 0 || deficit < lowerBest_) lowerBest_ = deficit;
      offset_ = pred; refLocal_ = localRxNs;
      if (++lowerCount_ >= kLowerWindow) {
        int64_t step = lowerBest_ / 2;
        if (step > kMaxLowerStep) step = kMaxLowerStep;
        offset_ = pred - step;
        lowerCount_ = 0;
        hist_.push_back({localRxNs, offset_});
      }
    }
  }
  samples_++;
  lastLocal_ = localRxNs;
  while (!hist_.empty() && localRxNs - hist_.front().local > kHistoryNs) hist_.erase(hist_.begin());
  if (hist_.size() > 600) hist_.erase(hist_.begin());
  fit_rate();
}

void ClockTrack::fit_rate() {
  if (hist_.size() < 8) return;
  if (hist_.back().local - hist_.front().local < 5000000000LL) return;   // need >= 5 s of history
  double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
  int64_t x0 = hist_.front().local, y0 = hist_.front().offset;
  for (auto& p : hist_) {
    double x = (double)(p.local - x0) * 1e-9, y = (double)(p.offset - y0) * 1e-9;
    n++; sx += x; sy += y; sxx += x * x; sxy += x * y;
  }
  double den = n * sxx - sx * sx;
  if (den <= 0) return;
  double r = (n * sxy - sx * sy) / den;
  if (r > kMaxRate) r = kMaxRate;
  if (r < -kMaxRate) r = -kMaxRate;
  rate_ = r;
}

// ---- PtpFollower ----
ClockTrack* PtpFollower::find(uint64_t id) {
  for (auto& c : clocks_) if (c.id() == id) return &c;
  return nullptr;
}

void PtpFollower::on_message(const PtpMessage& m, int64_t rx) {
  std::lock_guard<std::mutex> l(mu_);
  if (m.type == kPtpSync) {
    if (!m.two_step()) {   // one-step: the Sync carries the time itself
      ClockTrack* c = find(m.clockId);
      if (!c) { if (clocks_.size() >= 8) clocks_.erase(clocks_.begin()); clocks_.emplace_back(m.clockId); c = &clocks_.back(); }
      c->add_sample(m.timestamp_ns() + (m.correctionNs16 >> 16), rx);
      return;
    }
    pending_[pendingNext_] = {m.clockId, m.sequenceId, rx};
    pendingNext_ = (pendingNext_ + 1) % 8;
  } else if (m.type == kPtpFollowUp) {
    for (auto& p : pending_) {
      if (p.rx && p.clockId == m.clockId && p.seq == m.sequenceId) {
        ClockTrack* c = find(m.clockId);
        if (!c) { if (clocks_.size() >= 8) clocks_.erase(clocks_.begin()); clocks_.emplace_back(m.clockId); c = &clocks_.back(); }
        c->add_sample(m.timestamp_ns() + (m.correctionNs16 >> 16), p.rx);
        p.rx = 0;
        break;
      }
    }
  }
}

bool PtpFollower::master_to_local(uint64_t clockId, int64_t masterNs, int64_t localNow, int64_t& localNs) {
  std::lock_guard<std::mutex> l(mu_);
  ClockTrack* c = find(clockId);
  if (!c || !c->trusted(localNow)) return false;
  // local = master - offset(local); offset changes by ppm, so evaluating it at "now" is precise enough for
  // anchors within seconds of now.
  localNs = masterNs - c->offset_at(localNow);
  return true;
}
bool PtpFollower::local_to_master(uint64_t clockId, int64_t localNs, int64_t& masterNs) {
  std::lock_guard<std::mutex> l(mu_);
  ClockTrack* c = find(clockId);
  if (!c || !c->valid()) return false;
  masterNs = localNs + c->offset_at(localNs);
  return true;
}
bool PtpFollower::has_clock(uint64_t clockId, int64_t localNow) {
  std::lock_guard<std::mutex> l(mu_);
  ClockTrack* c = find(clockId);
  return c && c->trusted(localNow);
}
uint64_t PtpFollower::any_clock(int64_t localNow) {
  std::lock_guard<std::mutex> l(mu_);
  ClockTrack* best = nullptr;
  for (auto& c : clocks_)
    if (c.trusted(localNow) && localNow - c.last_local() < 5000000000LL && (!best || c.samples() > best->samples())) best = &c;
  return best ? best->id() : 0;
}
void PtpFollower::forget_all() {
  std::lock_guard<std::mutex> l(mu_);
  clocks_.clear();
}
std::vector<PtpFollower::Stats> PtpFollower::stats(int64_t localNow) {
  std::lock_guard<std::mutex> l(mu_);
  std::vector<Stats> s;
  for (auto& c : clocks_) s.push_back({c.id(), c.samples(), c.rate_ppm(), c.offset_at(localNow)});
  return s;
}

}  // namespace ap
#endif
