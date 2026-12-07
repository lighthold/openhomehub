// The AirPlay 2 receiver: mDNS announcement, the RTSP control connections (pairing, encryption, SETUP ...), the
// event channel, the audio streams (buffered TCP and realtime UDP), the PTP follower thread and the Player.
// Portable: POSIX sockets + std::thread; everything machine-specific goes through Platform (platform.h).
#pragma once
#include <stdint.h>
#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../ap_config.h"
#include "platform.h"
#include "player.h"
#include "../core/features.h"
#include "../core/pairing.h"
#include "../core/ptp.h"

namespace ap {

// FairPlay hook (SPEC 2.6, 9.3, QUESTIONS.md Q2). OpenHomeHub advertises bit 51 instead of bit 14 and ships no
// fp-setup reply tables. If a build ever needs the FairPlay feature set, set ReceiverConfig::fpSetupReply1 to a
// function that returns the 142-byte message-1 reply for `mode` (0..3) from a data file obtained legally, and
// set ReceiverConfig::features = kFeaturesFairPlay. Message 2 needs no tables and is always answered.
typedef bool (*FpSetupReply1)(uint8_t mode, uint8_t out[142]);

struct ReceiverConfig {
  std::string name = "Orb";            // shown in the speaker list
  std::string model = "OpenHomeHubOrb1,1";
  std::string deviceId;                // "AA:BB:CC:DD:EE:FF"; empty: random, stored under "devid"
  int controlPort = 7000;              // RTSP; if taken, any free port
  int ptpEventPort = 319, ptpGeneralPort = 320;
  bool ptp = true;
  size_t bufferedBytes = 4u << 20;     // audioBufferSize (SPEC 8.1): 4 MiB P4, 1 MiB minis
  size_t realtimeBytes = 512u << 10;
  size_t maxBody = 1u << 20;           // RTSP body limit: 1 MiB P4, 256 KB minis
  int maxConnections = 4;              // lwIP has 16 sockets in all
  uint64_t features = kFeaturesBit51;
  bool realtime = AIRPLAY_REALTIME;
  int outputLatencyMicros = 0;
  int sessionTimeoutSec = 30;          // SPEC 2.8: no request for this long on a session with audio -> end it
  FpSetupReply1 fpSetupReply1 = nullptr;
};

class Connection;
class Stream;

class Receiver {
 public:
  Receiver(Platform& plat, const ReceiverConfig& cfg);
  ~Receiver();
  bool start();
  void stop();

  // Speaker task: `frames` stereo frames at 48 kHz heard from local time localNs on. Returns frames with audio.
  size_t render(int16_t* out, size_t frames, int64_t localNs) { return player_.render(out, frames, localNs); }
  bool playing() const { return player_.active(); }
  void set_duck(float gain, int rampMs) { player_.set_duck(gain, rampMs); }
  std::string status();
  PlayerStats stats() { return player_.stats(); }
  int control_port() const { return port_; }
  const DeviceInfo& info() const { return info_; }
  double volume_db() const { return volumeDb_; }

 private:
  friend class Connection;
  friend class Stream;
  friend class BufferedStream;
  friend class RealtimeStream;
  friend class SinkStream;
  void load_identity();
  void accept_loop();
  void ptp_loop();
  void housekeeping();
  // Audio ownership (SPEC 2.10): the newest session with audio wins.
  void take_audio(Connection* c);
  void release_audio(Connection* c);
  bool owns_audio(Connection* c);
  template <class F> bool with_player(Connection* c, F f) {
    std::lock_guard<std::mutex> l(mu_);
    if (owner_ != c) return false;
    f(player_);
    return true;
  }
  void set_volume(double db);

  Platform& plat_;
  ReceiverConfig cfg_;
  DeviceInfo info_;
  Identity id_;
  PtpFollower ptpf_;
  Player player_;
  std::atomic<bool> running_{false};
  int listenFd_ = -1, port_ = 0;
  int ptpFd_[2] = {-1, -1};
  std::thread acceptThread_, ptpThread_;
  std::mutex mu_;                                  // conns_, owner_
  std::list<std::shared_ptr<Connection>> conns_;
  Connection* owner_ = nullptr;
  std::atomic<double> volumeDb_{-15.0};
  std::atomic<bool> volumeDirty_{false};
  int64_t volumeChangedNs_ = 0;
  int64_t lastStatsNs_ = 0;
  uint32_t connCounter_ = 0;
};

}  // namespace ap
