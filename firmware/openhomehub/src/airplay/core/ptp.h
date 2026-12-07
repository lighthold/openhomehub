// PTP (IEEE 1588-2008) follower, passive: Sync + Follow_Up only, no Delay_Req (SPEC 5.2, 5.3).
// One ClockTrack per master clock identity; the player asks for the clock named in the current anchor.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <mutex>
#include <vector>

namespace ap {

enum PtpType : uint8_t { kPtpSync = 0x0, kPtpDelayReq = 0x1, kPtpFollowUp = 0x8, kPtpDelayResp = 0x9,
                         kPtpAnnounce = 0xB, kPtpSignaling = 0xC };

struct PtpMessage {
  uint8_t type = 0;
  uint16_t length = 0;
  uint16_t flags = 0;
  int64_t correctionNs16 = 0;   // ns * 2^16
  uint64_t clockId = 0;         // sourcePortIdentity clockIdentity
  uint16_t port = 0;
  uint16_t sequenceId = 0;
  int8_t logInterval = 0;
  // Sync / Follow_Up / Announce body timestamp (originTimestamp / preciseOriginTimestamp)
  uint64_t tsSeconds = 0;       // 48-bit
  uint32_t tsNanos = 0;
  // Announce
  uint8_t priority1 = 0, priority2 = 0;
  uint64_t grandmaster = 0;
  bool two_step() const { return flags & 0x0200; }
  int64_t timestamp_ns() const { return (int64_t)tsSeconds * 1000000000LL + tsNanos; }
};
bool ptp_parse(const uint8_t* p, size_t len, PtpMessage& m);

// Offset filter and drift estimate for one master clock. All times in ns; "local" is our monotonic clock.
class ClockTrack {
 public:
  explicit ClockTrack(uint64_t id = 0) : id_(id) {}
  // One Sync/Follow_Up pair: masterNs = precise origin + correction, localRxNs = when the Sync arrived.
  void add_sample(int64_t masterNs, int64_t localRxNs);
  bool valid() const { return samples_ > 0; }
  // Trusted once it has sent Syncs for at least 400 ms (SPEC 5.3).
  bool trusted(int64_t localNow) const { return samples_ >= 3 && localNow - firstLocal_ >= 400000000LL; }
  int64_t offset_at(int64_t localNs) const;   // master - local at a local time (with drift extrapolation)
  double rate_ppm() const { return rate_ * 1e6; }
  uint64_t id() const { return id_; }
  int64_t last_local() const { return lastLocal_; }
  uint32_t samples() const { return samples_; }
  // Diagnostics: spread of raw samples below the floor (network delay jitter).
  int64_t last_delay_ns() const { return lastDelay_; }

 private:
  void fit_rate();
  uint64_t id_;
  uint32_t samples_ = 0;
  int64_t firstLocal_ = 0, lastLocal_ = 0;
  int64_t offset_ = 0, refLocal_ = 0;   // offset at refLocal_
  double rate_ = 0;                      // d(offset)/d(local)
  int lowerCount_ = 0;
  int64_t lowerBest_ = 0;                // smallest deficit (prediction - sample) in the current lower window
  int64_t lastDelay_ = 0;
  struct Pt { int64_t local, offset; };
  std::vector<Pt> hist_;                 // accepted floor points, last ~60 s
};

// All clocks heard on the PTP ports. Thread-safe (PTP task writes, player reads).
class PtpFollower {
 public:
  void on_message(const PtpMessage& m, int64_t localRxNs);
  // Converts a master time on clock `clockId` to local time. False if that clock is unknown or not trusted yet.
  bool master_to_local(uint64_t clockId, int64_t masterNs, int64_t localNow, int64_t& localNs);
  bool local_to_master(uint64_t clockId, int64_t localNs, int64_t& masterNs);
  bool has_clock(uint64_t clockId, int64_t localNow);
  uint64_t any_clock(int64_t localNow);   // a trusted clock (most samples), 0 if none
  void forget_all();
  struct Stats { uint64_t clockId; uint32_t samples; double ppm; int64_t offset; };
  std::vector<Stats> stats(int64_t localNow);

 private:
  ClockTrack* find(uint64_t id);
  std::mutex mu_;
  std::vector<ClockTrack> clocks_;
  struct PendingSync { uint64_t clockId; uint16_t seq; int64_t rx; };
  PendingSync pending_[8] = {};
  int pendingNext_ = 0;
};

}  // namespace ap
