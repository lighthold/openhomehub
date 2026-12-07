// AirPlay 2 receiver on the ESP32-P4 (orb, cube) and ESP32-S3 (minis): the Platform for the portable engine
// (threads per SPEC 8.2, NVS storage, mDNS, AAC-LC through esp_audio_codec; ALAC is our own engine/alac_decoder.cpp) and the sketch API in ../airplay.h.
// Written clean-room from docs/airplay2/SPEC.md.
#include "../ap_config.h"
#if AIRPLAY_ENABLED && defined(ARDUINO)
#include "../airplay.h"
#include "../engine/receiver.h"
#include "../core/crypto.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_pthread.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <mdns.h>
#include <stdarg.h>
#if AIRPLAY_AAC
extern "C" {
#include "esp_aac_dec.h"
}
#endif

using namespace ap;

namespace {

#if AIRPLAY_AAC
// Raw AAC-LC access units (no ADTS: the stream format fixes rate and channels, SPEC 4.3), stereo int16 out.
class EspAacDecoder : public AudioDecoder {
 public:
  ~EspAacDecoder() override { if (h_) esp_aac_dec_close(h_); }
  bool init(int rate) {
    esp_aac_dec_cfg_t cfg = {};
    cfg.sample_rate = rate;
    cfg.channel = 2;
    cfg.bits_per_sample = 16;
    cfg.no_adts_header = true;
    cfg.aac_plus_enable = false;   // LC only (SPEC 8.6 step 1: no SBR/PS)
    return esp_aac_dec_open(&cfg, sizeof cfg, &h_) == ESP_AUDIO_ERR_OK && h_;
  }
  int decode(const uint8_t* in, size_t len, int16_t* out, size_t maxFrames) override {
    esp_audio_dec_in_raw_t raw = {};
    raw.buffer = const_cast<uint8_t*>(in);
    raw.len = (uint32_t)len;
    esp_audio_dec_out_frame_t fr = {};
    fr.buffer = (uint8_t*)out;
    fr.len = (uint32_t)(maxFrames * 4);
    esp_audio_dec_info_t info = {};
    if (esp_aac_dec_decode(h_, &raw, &fr, &info) != ESP_AUDIO_ERR_OK) return -1;
    if (info.channel == 1) {   // mono stream: spread to both channels, back to front
      size_t n = fr.decoded_size / 2;
      if (n > maxFrames) n = maxFrames;
      for (size_t i = n; i-- > 0;) out[2 * i] = out[2 * i + 1] = out[i];
      return (int)n;
    }
    return (int)(fr.decoded_size / 4);
  }
 private:
  void* h_ = nullptr;
};
#endif

class EspPlatform : public Platform {
 public:
  int64_t now_ns() override { return esp_timer_get_time() * 1000LL; }
  void log(const char* line) override { Serial.printf("%s\n", line); }

  // SPEC 8.2. Stacks of threads that never write flash live in PSRAM (internal RAM is for Wi-Fi, TLS and ESP-SR);
  // "ap_accept" saves the volume to NVS, so its stack stays internal (a PSRAM stack is unusable while flash writes).
  void before_thread(ThreadRole role, const char* name) override {
    esp_pthread_cfg_t c = esp_pthread_get_default_config();
    c.thread_name = name;
    c.inherit_cfg = false;
    c.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    switch (role) {
      case ThreadRole::Ptp:     c.pin_to_core = 0; c.prio = 10; c.stack_size = 6144;
                                c.stack_alloc_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT; break;   // timestamps
      case ThreadRole::AudioRx: c.pin_to_core = 1; c.prio = 7;  c.stack_size = 8192; break;
      case ThreadRole::Decode:  c.pin_to_core = 1; c.prio = 6;  c.stack_size = 24576; break;
      case ThreadRole::Control: c.pin_to_core = 1; c.prio = 3;  c.stack_size = 16384; break;   // SRP, Ed25519
      case ThreadRole::Event:   c.pin_to_core = 1; c.prio = 3;  c.stack_size = 6144; break;
    }
    if (!strcmp(name, "ap_accept")) { c.stack_size = 6144; c.stack_alloc_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT; }
    esp_pthread_set_cfg(&c);
  }

  bool load(const char* key, std::vector<uint8_t>& out) override {
    Preferences p;
    if (!p.begin("airplay", true)) return false;
    size_t n = p.isKey(key) ? p.getBytesLength(key) : 0;
    bool ok = n > 0;
    if (ok) { out.resize(n); ok = p.getBytes(key, out.data(), n) == n; }
    p.end();
    return ok;
  }
  void save(const char* key, const uint8_t* data, size_t len) override {
    Preferences p;
    if (!p.begin("airplay", false)) return;
    p.putBytes(key, data, len);
    p.end();
  }
  void random(uint8_t* out, size_t n) override { esp_fill_random(out, n); }

  AudioDecoder* make_aac_decoder(int rate) override {
#if AIRPLAY_AAC
    EspAacDecoder* d = new EspAacDecoder;
    if (!d->init(rate)) { delete d; return nullptr; }
    return d;
#else
    return nullptr;
#endif
  }

  bool mdns_publish(const std::string& name, const std::string& raopName, int port, const TxtRecord& airplay,
                    const TxtRecord& raop) override {
    // The mdns component may be up already (Matter starts it first and owns its _matter* services and the host name):
    // ESP_ERR_INVALID_STATE means "already initialised". Only a fresh mdns_init() sets our host name, and only our own
    // services are ever removed (never mdns_service_remove_all / mdns_free, which would take Matter's with them).
    esp_err_t e = mdns_init();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    if (e == ESP_OK) mdns_hostname_set(hostname_.c_str());
    remove_own();
    return add("_airplay", name, port, airplay) && add("_raop", raopName, port, raop);
  }
  void mdns_stop() override { remove_own(); }

  std::vector<std::string> local_addresses() override {
    std::vector<std::string> v;
    IPAddress ip = WiFi.localIP();
    if (ip != IPAddress(0, 0, 0, 0)) v.push_back(ip.toString().c_str());
    return v;
  }
  void on_playing(bool playing) override { Serial.printf("[airplay] %s\n", playing ? "playing" : "stopped"); }

  std::string hostname_ = "orb";

 private:
  static void remove_own() {
    while (mdns_service_exists("_airplay", "_tcp", NULL)) mdns_service_remove("_airplay", "_tcp");
    while (mdns_service_exists("_raop", "_tcp", NULL)) mdns_service_remove("_raop", "_tcp");
  }
  static bool add(const char* type, const std::string& inst, int port, const TxtRecord& t) {
    std::vector<mdns_txt_item_t> items(t.size());
    for (size_t i = 0; i < t.size(); i++) items[i] = {t[i].first.c_str(), t[i].second.c_str()};
    return mdns_service_add(inst.c_str(), type, "_tcp", (uint16_t)port, items.data(), items.size()) == ESP_OK;
  }
};

EspPlatform* gPlat = nullptr;
Receiver* gRx = nullptr;
float gDuck = 1.0f;

const char* model_name() {
#if defined(BOARD_CUBE)
  return "OpenHomeHubCube1,1";
#elif defined(BOARD_ORB_MINI)
  return "OpenHomeHubOrb2,1";
#elif defined(BOARD_CUBE_MINI)
  return "OpenHomeHubCube2,1";
#else
  return "OpenHomeHubOrb1,1";
#endif
}

}  // namespace

void airplay_begin() {
  if (gRx) return;
  crypto_init();
  gPlat = new EspPlatform;
  ReceiverConfig cfg;
  cfg.name = ASSISTANT_NAME;
  cfg.model = model_name();
  uint8_t mac[6] = {0};
  WiFi.macAddress(mac);
  if (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) {
    char b[18];
    snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    cfg.deviceId = b;
  }
  // mDNS host name: the assistant name in DNS letters plus the end of the MAC, so two orbs never collide.
  std::string host;
  for (const char* p = ASSISTANT_NAME; *p; p++)
    if (isalnum((unsigned char)*p)) host += (char)tolower((unsigned char)*p);
  char suffix[8];
  snprintf(suffix, sizeof suffix, "-%02x%02x%02x", mac[3], mac[4], mac[5]);
  gPlat->hostname_ = (host.empty() ? std::string("orb") : host) + suffix;
#if defined(BOARD_ORB_MINI) || defined(BOARD_CUBE_MINI)
  cfg.bufferedBytes = 1u << 20;   // SPEC 8.1 mini column
  cfg.realtimeBytes = 400u << 10;
  cfg.maxBody = 256u << 10;
  cfg.maxConnections = 3;
#endif
  gRx = new Receiver(*gPlat, cfg);
  size_t ib = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), pb = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  bool ok = gRx->start();
  Serial.printf("[airplay] %s \"%s\" (%s) on port %d, internal RAM %u -> %u, PSRAM %u -> %u\n",
                ok ? "receiver up:" : "receiver FAILED to start:", ASSISTANT_NAME, cfg.model.c_str(), gRx->control_port(),
                (unsigned)ib, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)pb,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

bool airplay_active() { return gRx && gRx->playing(); }

size_t airplay_render(int16_t* stereo, size_t frames, int64_t heardAtNs) {
  if (!gRx) { memset(stereo, 0, frames * 4); return 0; }
  return gRx->render(stereo, frames, heardAtNs);
}

void airplay_duck(float gain, int rampMs) {
  if (!gRx || gain == gDuck) return;
  gDuck = gain;
  gRx->set_duck(gain, rampMs);
}

void airplay_serial_command(const String& c) {
  if (c != "AIRPLAY?") return;
  if (!gRx) { Serial.println("[airplay] not started (needs Wi-Fi)"); return; }
  Serial.printf("[airplay] %s, duck %.2f\n", gRx->status().c_str(), gDuck);
}

#endif
