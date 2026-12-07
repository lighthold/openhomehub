// macOS host build of the OpenHomeHub AirPlay 2 receiver, for interop tests with a real sender (Music, Control Centre,
// an iPhone) without flashing a board. Same engine as the firmware; this file only supplies the Platform:
// dns-sd (Bonjour) for the announcement, AudioToolbox for AAC-LC, and either CoreAudio output or a WAV file. ALAC is
// decoded by our own engine/alac_decoder.cpp, as on the device.
//
//   out/airplay_receiver [--name "Orb Test"] [--wav out.wav | --null] [--port 7000] [--state DIR] [--quiet]
//
// Port 7000 is taken by macOS's own AirPlay receiver (ControlCenter); the engine then picks a free port, which the
// mDNS announcement carries, so senders find it anyway.
#include "engine/receiver.h"
#include "core/crypto.h"
#include <AudioToolbox/AudioToolbox.h>
#include <dns_sd.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <math.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace ap;

static std::atomic<bool> gStop{false};
static bool gQuiet = false;

static int64_t mono_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ------------------------------------------------------------------------------------------- AAC (AudioToolbox)
class MacAacDecoder : public AudioDecoder {
 public:
  bool init(int rate) {
    AudioStreamBasicDescription in = {}, out = {};
    in.mSampleRate = rate;
    in.mFormatID = kAudioFormatMPEG4AAC;
    in.mFormatFlags = kMPEG4Object_AAC_LC;
    in.mFramesPerPacket = 1024;
    in.mChannelsPerFrame = 2;
    out.mSampleRate = rate;
    out.mFormatID = kAudioFormatLinearPCM;
    out.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    out.mBytesPerPacket = 4;
    out.mFramesPerPacket = 1;
    out.mBytesPerFrame = 4;
    out.mChannelsPerFrame = 2;
    out.mBitsPerChannel = 16;
    if (AudioConverterNew(&in, &out, &conv_) != noErr) return false;
    // SPEC 4.3.4: AudioSpecificConfig 44.1 kHz stereo = 12 10, 48 kHz = 11 90, given to the converter as the
    // decompression cookie (an ES descriptor wrapping the DecoderSpecificInfo).
    uint8_t asc[2] = {(uint8_t)(rate == 48000 ? 0x11 : 0x12), (uint8_t)(rate == 48000 ? 0x90 : 0x10)};
    std::vector<uint8_t> esds = {0x03, 0x19, 0x00, 0x00, 0x00,                              // ES_Descriptor
                                 0x04, 0x11, 0x40, 0x15, 0x00, 0x00, 0x00,                  // DecoderConfig
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                 0x05, 0x02, asc[0], asc[1],                                 // DecoderSpecificInfo
                                 0x06, 0x01, 0x02};
    AudioConverterSetProperty(conv_, kAudioConverterDecompressionMagicCookie, (UInt32)esds.size(), esds.data());
    return true;
  }
  ~MacAacDecoder() override { if (conv_) AudioConverterDispose(conv_); }
  int decode(const uint8_t* in, size_t len, int16_t* out, size_t maxFrames) override {
    cur_ = in;
    curLen_ = len;
    given_ = false;
    AudioBufferList abl;
    abl.mNumberBuffers = 1;
    abl.mBuffers[0].mNumberChannels = 2;
    abl.mBuffers[0].mDataByteSize = (UInt32)(maxFrames * 4);
    abl.mBuffers[0].mData = out;
    UInt32 frames = (UInt32)maxFrames;
    OSStatus st = AudioConverterFillComplexBuffer(conv_, input_proc, this, &frames, &abl, nullptr);
    if (st != noErr && st != kNoMoreData) return -1;
    return (int)frames;
  }

 private:
  static const OSStatus kNoMoreData = 'nomo';
  static OSStatus input_proc(AudioConverterRef, UInt32* ioPackets, AudioBufferList* io, AudioStreamPacketDescription** desc,
                             void* user) {
    MacAacDecoder* d = (MacAacDecoder*)user;
    if (d->given_) { *ioPackets = 0; return kNoMoreData; }
    d->given_ = true;
    io->mNumberBuffers = 1;
    io->mBuffers[0].mData = (void*)d->cur_;
    io->mBuffers[0].mDataByteSize = (UInt32)d->curLen_;
    io->mBuffers[0].mNumberChannels = 2;
    d->pd_.mStartOffset = 0;
    d->pd_.mVariableFramesInPacket = 0;
    d->pd_.mDataByteSize = (UInt32)d->curLen_;
    if (desc) *desc = &d->pd_;
    *ioPackets = 1;
    return noErr;
  }
  AudioConverterRef conv_ = nullptr;
  const uint8_t* cur_ = nullptr;
  size_t curLen_ = 0;
  bool given_ = false;
  AudioStreamPacketDescription pd_;
};

// ------------------------------------------------------------------------------------------- Platform
class MacPlatform : public Platform {
 public:
  explicit MacPlatform(const std::string& stateDir) : dir_(stateDir) { mkdir(dir_.c_str(), 0700); }
  ~MacPlatform() override { mdns_stop(); }
  int64_t now_ns() override { return mono_ns(); }
  void log(const char* line) override {
    std::lock_guard<std::mutex> l(logMu_);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    printf("%02d:%02d:%02d.%03ld %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, ts.tv_nsec / 1000000, line);
    fflush(stdout);
  }
  bool load(const char* key, std::vector<uint8_t>& out) override {
    FILE* f = fopen((dir_ + "/" + key).c_str(), "rb");
    if (!f) return false;
    out.clear();
    uint8_t b[256];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) out.insert(out.end(), b, b + n);
    fclose(f);
    return true;
  }
  void save(const char* key, const uint8_t* data, size_t len) override {
    std::string p = dir_ + "/" + key, tmp = p + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    fwrite(data, 1, len, f);
    fclose(f);
    chmod(tmp.c_str(), 0600);
    rename(tmp.c_str(), p.c_str());
  }
  void random(uint8_t* out, size_t n) override { random_bytes(out, n); }
  AudioDecoder* make_aac_decoder(int rate) override {
    MacAacDecoder* d = new MacAacDecoder;
    if (!d->init(rate)) { delete d; return nullptr; }
    return d;
  }
  bool mdns_publish(const std::string& name, const std::string& raopName, int port, const TxtRecord& airplay,
                    const TxtRecord& raop) override {
    std::vector<uint8_t> t1 = txt_rdata(airplay), t2 = txt_rdata(raop);
    DNSServiceErrorType e1 = DNSServiceRegister(&ap_, 0, 0, name.c_str(), "_airplay._tcp", nullptr, nullptr,
                                                htons((uint16_t)port), (uint16_t)t1.size(), t1.data(), reg_cb, this);
    DNSServiceErrorType e2 = DNSServiceRegister(&raop_, 0, 0, raopName.c_str(), "_raop._tcp", nullptr, nullptr,
                                                htons((uint16_t)port), (uint16_t)t2.size(), t2.data(), reg_cb, this);
    if (e1 != kDNSServiceErr_NoError || e2 != kDNSServiceErr_NoError) return false;
    mdnsRun_ = true;
    mdnsTh_ = std::thread([this] {
      while (mdnsRun_) {
        int a = DNSServiceRefSockFD(ap_), b = DNSServiceRefSockFD(raop_);
        fd_set rs;
        FD_ZERO(&rs);
        FD_SET(a, &rs);
        FD_SET(b, &rs);
        struct timeval tv = {0, 200000};
        if (select((a > b ? a : b) + 1, &rs, nullptr, nullptr, &tv) <= 0) continue;
        if (FD_ISSET(a, &rs)) DNSServiceProcessResult(ap_);
        if (FD_ISSET(b, &rs)) DNSServiceProcessResult(raop_);
      }
    });
    return true;
  }
  void mdns_stop() override {
    if (!mdnsRun_.exchange(false)) return;
    if (mdnsTh_.joinable()) mdnsTh_.join();
    DNSServiceRefDeallocate(ap_);
    DNSServiceRefDeallocate(raop_);
  }
  std::vector<std::string> local_addresses() override {
    std::vector<std::string> out;
    struct ifaddrs* ifs = nullptr;
    if (getifaddrs(&ifs) != 0) return out;
    for (struct ifaddrs* i = ifs; i; i = i->ifa_next) {
      if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
      if (!(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
      if (strncmp(i->ifa_name, "en", 2) != 0) continue;   // Wi-Fi / Ethernet, not VPN or bridge interfaces
      char b[INET_ADDRSTRLEN];
      inet_ntop(AF_INET, &((struct sockaddr_in*)i->ifa_addr)->sin_addr, b, sizeof b);
      out.push_back(b);
    }
    freeifaddrs(ifs);
    return out;
  }
  void on_playing(bool playing) override { ap_log(*this, "[host] sender %s playback", playing ? "started" : "stopped"); }
  bool dual_stack() override { return true; }

 private:
  static void reg_cb(DNSServiceRef, DNSServiceFlags, DNSServiceErrorType err, const char* name, const char* type,
                     const char*, void* ctx) {
    MacPlatform* p = (MacPlatform*)ctx;
    if (err) ap_log(*p, "[host] mDNS registration of %s failed: %d", type, (int)err);
    else ap_log(*p, "[host] mDNS: registered \"%s\" %s", name, type);
  }
  std::string dir_;
  std::mutex logMu_;
  DNSServiceRef ap_ = nullptr, raop_ = nullptr;
  std::atomic<bool> mdnsRun_{false};
  std::thread mdnsTh_;
};

// ------------------------------------------------------------------------------------------- audio sinks
struct Meter {   // logs every 5 s how much AirPlay audio came out and how loud
  Platform& p;
  uint64_t frames = 0, audible = 0;
  double sumSq = 0;
  int64_t last = 0;
  explicit Meter(Platform& pl) : p(pl) {}
  void add(const int16_t* s, size_t n, size_t withAudio) {
    frames += n;
    audible += withAudio;
    for (size_t i = 0; i < 2 * n; i++) sumSq += (double)s[i] * s[i];
    int64_t now = mono_ns();
    if (now - last > 5000000000LL) {
      if (audible) {
        double rms = sqrt(sumSq / (2.0 * (double)frames)) / 32768.0;
        ap_log(p, "[host] output: %.1f s of AirPlay audio in the last %.1f s, level %.1f dBFS", audible / 48000.0,
               frames / 48000.0, rms > 0 ? 20 * log10(rms) : -120.0);
      }
      frames = audible = 0;
      sumSq = 0;
      last = now;
    }
  }
};

class CoreAudioSink {
 public:
  CoreAudioSink(Receiver& r, Platform& p) : r_(r), meter_(p) {}
  bool start() {
    AudioStreamBasicDescription f = {};
    f.mSampleRate = 48000;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    f.mBytesPerPacket = 4;
    f.mFramesPerPacket = 1;
    f.mBytesPerFrame = 4;
    f.mChannelsPerFrame = 2;
    f.mBitsPerChannel = 16;
    if (AudioQueueNewOutput(&f, cb, this, nullptr, nullptr, 0, &q_) != noErr) return false;
    for (int i = 0; i < kBuffers; i++) {
      AudioQueueBufferRef b;
      AudioQueueAllocateBuffer(q_, kFrames * 4, &b);
      fill(b);
      AudioQueueEnqueueBuffer(q_, b, 0, nullptr);
    }
    return AudioQueueStart(q_, nullptr) == noErr;
  }
  void stop() { if (q_) { AudioQueueStop(q_, true); AudioQueueDispose(q_, true); q_ = nullptr; } }

 private:
  static const int kFrames = 1024, kBuffers = 3;
  static void cb(void* user, AudioQueueRef q, AudioQueueBufferRef b) {
    CoreAudioSink* s = (CoreAudioSink*)user;
    s->fill(b);
    AudioQueueEnqueueBuffer(q, b, 0, nullptr);
  }
  void fill(AudioQueueBufferRef b) {
    // This buffer is heard after the ones already queued: about (kBuffers - 1) buffers from now, plus the device.
    // Only a rough figure (the host build is for protocol tests, not for multi-room sync measurements).
    int64_t T = mono_ns() + (int64_t)(kBuffers - 1) * kFrames * 1000000000LL / 48000 + 10000000LL;
    int16_t* pcm = (int16_t*)b->mAudioData;
    size_t got = r_.render(pcm, kFrames, T);
    meter_.add(pcm, kFrames, got);
    b->mAudioDataByteSize = kFrames * 4;
  }
  Receiver& r_;
  Meter meter_;
  AudioQueueRef q_ = nullptr;
};

class WavSink {   // renders in real time into a 48 kHz stereo WAV file (no sound on the Mac)
 public:
  WavSink(Receiver& r, Platform& p, const std::string& path, bool keep) : r_(r), meter_(p), path_(path), keep_(keep) {}
  bool start() {
    if (keep_) {
      f_ = fopen(path_.c_str(), "wb");
      if (!f_) return false;
      uint8_t hdr[44] = {0};
      fwrite(hdr, 1, 44, f_);
    }
    run_ = true;
    th_ = std::thread([this] {
      int16_t buf[480 * 2];
      int64_t T = mono_ns() + 20000000LL;
      while (run_) {
        std::this_thread::sleep_until(std::chrono::steady_clock::time_point(std::chrono::nanoseconds(T - 15000000LL)));
        size_t got = r_.render(buf, 480, T);
        meter_.add(buf, 480, got);
        if (f_) { fwrite(buf, 4, 480, f_); bytes_ += 480 * 4; }
        T += 10000000LL;
      }
    });
    return true;
  }
  void stop() {
    run_ = false;
    if (th_.joinable()) th_.join();
    if (!f_) return;
    uint8_t h[44];
    auto le32 = [](uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; };
    memcpy(h, "RIFF", 4);
    le32(h + 4, 36 + bytes_);
    memcpy(h + 8, "WAVEfmt ", 8);
    le32(h + 16, 16);
    h[20] = 1; h[21] = 0; h[22] = 2; h[23] = 0;
    le32(h + 24, 48000);
    le32(h + 28, 48000 * 4);
    h[32] = 4; h[33] = 0; h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    le32(h + 40, bytes_);
    fseek(f_, 0, SEEK_SET);
    fwrite(h, 1, 44, f_);
    fclose(f_);
    f_ = nullptr;
  }

 private:
  Receiver& r_;
  Meter meter_;
  std::string path_;
  bool keep_;
  FILE* f_ = nullptr;
  uint32_t bytes_ = 0;
  std::atomic<bool> run_{false};
  std::thread th_;
};

static void on_signal(int) { gStop = true; }

// --selftest: AudioToolbox encodes a 1 kHz sine to raw AAC-LC packets (what a sender puts in buffered packets) and
// the decoder above must give the tone back.
static int aac_selftest() {
  int fails = 0;
  for (int rate : {44100, 48000}) {
    AudioStreamBasicDescription pcm = {}, aac = {};
    pcm.mSampleRate = rate;
    pcm.mFormatID = kAudioFormatLinearPCM;
    pcm.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    pcm.mBytesPerPacket = 4; pcm.mFramesPerPacket = 1; pcm.mBytesPerFrame = 4; pcm.mChannelsPerFrame = 2; pcm.mBitsPerChannel = 16;
    aac.mSampleRate = rate;
    aac.mFormatID = kAudioFormatMPEG4AAC;
    aac.mFormatFlags = kMPEG4Object_AAC_LC;
    aac.mFramesPerPacket = 1024;
    aac.mChannelsPerFrame = 2;
    AudioConverterRef enc;
    if (AudioConverterNew(&pcm, &aac, &enc) != noErr) { printf("aac encoder unavailable\n"); return 1; }
    struct Src { std::vector<int16_t> s; size_t pos = 0; } src;
    int total = rate * 2;
    for (int i = 0; i < total; i++) { int16_t v = (int16_t)lrint(8000 * sin(2 * M_PI * 1000.0 * i / rate)); src.s.push_back(v); src.s.push_back(v); }
    MacAacDecoder dec;
    if (!dec.init(rate)) { printf("decoder init failed\n"); return 1; }
    std::vector<int16_t> out;
    std::vector<int16_t> frame(2 * 2048);
    int errors = 0;
    for (;;) {
      uint8_t pkt[1536];
      AudioBufferList abl;
      abl.mNumberBuffers = 1;
      abl.mBuffers[0].mNumberChannels = 2;
      abl.mBuffers[0].mDataByteSize = sizeof pkt;
      abl.mBuffers[0].mData = pkt;
      AudioStreamPacketDescription pd;
      UInt32 n = 1;
      OSStatus st = AudioConverterFillComplexBuffer(enc, [](AudioConverterRef, UInt32* io, AudioBufferList* b,
                                                            AudioStreamPacketDescription**, void* u) -> OSStatus {
        Src* s = (Src*)u;
        size_t left = (s->s.size() - s->pos) / 2;
        if (!left) { *io = 0; return 'done'; }
        UInt32 k = *io < left ? *io : (UInt32)left;
        b->mBuffers[0].mData = &s->s[s->pos];
        b->mBuffers[0].mDataByteSize = k * 4;
        b->mBuffers[0].mNumberChannels = 2;
        s->pos += 2 * k;
        *io = k;
        return noErr;
      }, &src, &n, &abl, &pd);
      if (n == 0) break;
      int got = dec.decode(pkt, pd.mDataByteSize, frame.data(), 2048);
      if (got < 0) errors++;
      else out.insert(out.end(), frame.begin(), frame.begin() + 2 * got);
      if (st != noErr) break;
    }
    AudioConverterDispose(enc);
    // tone check on the middle second
    size_t a = (size_t)rate / 2, b = a + (size_t)rate;
    int crossings = 0, peak = 0;
    for (size_t i = a + 1; i < b && i < out.size() / 2; i++) {
      if ((out[2 * (i - 1)] < 0) != (out[2 * i] < 0)) crossings++;
      peak = std::max(peak, abs((int)out[2 * i]));
    }
    bool ok = errors == 0 && out.size() / 2 >= b && abs(crossings - 2000) <= 4 && peak > 7000 && peak < 9000;
    printf("AAC-LC %d Hz: %zu frames decoded, %d errors, %d zero crossings/s (2000 expected), peak %d: %s\n", rate,
           out.size() / 2, errors, crossings, peak, ok ? "ok" : "FAIL");
    if (!ok) fails++;
  }
  return fails ? 1 : 0;
}

int main(int argc, char** argv) {
  std::string name = "OpenHomeHub test", wav, stateDir;
  bool nullSink = false;
  int port = 7000;
  uint64_t features = 0;   // 0: the engine default (SPEC 1.5 bit-51 set)
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--name") name = next();
    else if (a == "--wav") wav = next();
    else if (a == "--null") nullSink = true;
    else if (a == "--port") port = atoi(next().c_str());
    else if (a == "--state") stateDir = next();
    else if (a == "--quiet") gQuiet = true;
    else if (a == "--features") features = strtoull(next().c_str(), nullptr, 16);
    else if (a == "--selftest") return aac_selftest();
    else { fprintf(stderr, "usage: %s [--name N] [--wav FILE | --null] [--port P] [--state DIR]\n", argv[0]); return 2; }
  }
  if (stateDir.empty()) {
    const char* home = getenv("HOME");
    stateDir = std::string(home ? home : "/tmp") + "/.openhomehub-airplay-host";
  }
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  crypto_init();
  MacPlatform plat(stateDir);
  ReceiverConfig cfg;
  cfg.name = name;
  cfg.model = "OpenHomeHubOrb1,1";
  cfg.controlPort = port;
  if (features) cfg.features = features;   // for interop experiments only
  Receiver r(plat, cfg);
  if (!r.start()) return 1;
  CoreAudioSink ca(r, plat);
  WavSink ws(r, plat, wav, !wav.empty());
  bool useWav = !wav.empty() || nullSink;
  if (useWav ? !ws.start() : !ca.start()) { fprintf(stderr, "audio output failed\n"); return 1; }
  ap_log(plat, "[host] output: %s", wav.empty() ? (nullSink ? "none (rendered and discarded)" : "CoreAudio") : wav.c_str());
  int64_t lastStatus = mono_ns();
  while (!gStop) {
    usleep(200000);
    if (!gQuiet && mono_ns() - lastStatus > 30000000000LL) {
      lastStatus = mono_ns();
      ap_log(plat, "[host] %s", r.status().c_str());
    }
  }
  ap_log(plat, "[host] stopping");
  if (useWav) ws.stop(); else ca.stop();
  r.stop();
  return 0;
}
