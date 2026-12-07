// What the receiver engine needs from the machine it runs on. The engine itself uses POSIX sockets and std::thread,
// which exist on macOS and on ESP-IDF (lwIP + pthreads); everything else goes through this interface:
// esp/airplay_esp.cpp implements it on the ESP32s, airplay_host/receiver_mac.cpp on macOS.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include "../core/features.h"

namespace ap {

class AudioDecoder {
 public:
  virtual ~AudioDecoder() {}
  // Decodes one access unit / frame into interleaved stereo int16. Returns frames written, or -1 on error.
  virtual int decode(const uint8_t* in, size_t len, int16_t* out, size_t maxFrames) = 0;
  // Why the last decode() failed, for the log; nullptr if the decoder cannot say.
  virtual const char* error() const { return nullptr; }
};

enum class ThreadRole { Ptp, AudioRx, Decode, Control, Event };

class Platform {
 public:
  virtual ~Platform() {}
  virtual int64_t now_ns() = 0;                         // monotonic clock (the PTP follower's "local time")
  virtual void log(const char* line) = 0;               // one line, no newline
  // Called right before the engine creates a thread (ESP: core, priority, stack size and stack memory).
  virtual void before_thread(ThreadRole role, const char* name) {}
  // Small persistent key/value blobs (identity keys, last volume).
  virtual bool load(const char* key, std::vector<uint8_t>& out) = 0;
  virtual void save(const char* key, const uint8_t* data, size_t len) = 0;
  virtual void random(uint8_t* out, size_t n) = 0;
  // AAC-LC decoder for raw access units (no ADTS) at this rate, stereo; nullptr if not available.
  virtual AudioDecoder* make_aac_decoder(int sampleRate) = 0;
  // (ALAC needs nothing from the Platform: engine/alac_decoder.cpp is our own decoder.)
  // DNS-SD: announce _airplay._tcp (name) and _raop._tcp (raopName) on `port` with these TXT records.
  virtual bool mdns_publish(const std::string& name, const std::string& raopName, int port, const TxtRecord& airplay,
                            const TxtRecord& raop) = 0;
  virtual void mdns_stop() {}
  // Our IPv4 address(es) for timingPeerInfo.
  virtual std::vector<std::string> local_addresses() = 0;
  // A sender started (true) or stopped (false) playing; for the UI.
  virtual void on_playing(bool playing) {}
  // Whether listening sockets should be IPv6 dual-stack (accepting IPv4 too). macOS yes, lwIP: IPv4 only.
  virtual bool dual_stack() { return false; }
};

// printf-style logging through Platform::log.
void ap_log(Platform& p, const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

}  // namespace ap
