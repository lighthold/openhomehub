// Loopback session tests: a test sender written from SPEC.md drives the real Receiver over 127.0.0.1 -- transient
// pairing, encrypted RTSP, session and stream SETUP, buffered and realtime ALAC audio, a fake PTP master, anchors,
// volume, flush, retransmit and takeover -- and the audio coming out of render() is checked for timing and content.
#include "test.h"
#include "engine/receiver.h"
#include "engine/net.h"
#include "core/bplist.h"
#include "core/cipher_channel.h"
#include "core/crypto.h"
#include "core/rtp.h"
#include "core/rtsp.h"
#include "core/srp.h"
#include "core/tlv8.h"
#include "ff_alac.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

using namespace ap;

static int64_t mono_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static void sleep_until_ns(int64_t t) {
  int64_t d = t - mono_ns();
  if (d > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(d));
}

struct TestPlatform : Platform {
  std::map<std::string, std::vector<uint8_t>> store;
  std::mutex mu;
  std::vector<std::string> logs;
  int64_t now_ns() override { return mono_ns(); }
  void log(const char* line) override {
    std::lock_guard<std::mutex> l(mu);
    logs.push_back(line);
    if (getenv("AP_VERBOSE")) printf("      %s\n", line);
  }
  bool load(const char* key, std::vector<uint8_t>& out) override {
    std::lock_guard<std::mutex> l(mu);
    auto it = store.find(key);
    if (it == store.end()) return false;
    out = it->second;
    return true;
  }
  void save(const char* key, const uint8_t* d, size_t n) override {
    std::lock_guard<std::mutex> l(mu);
    store[key].assign(d, d + n);
  }
  void random(uint8_t* out, size_t n) override { random_bytes(out, n); }
  AudioDecoder* make_aac_decoder(int) override { return nullptr; }
  bool mdns_publish(const std::string&, const std::string&, int, const TxtRecord&, const TxtRecord&) override { return true; }
  std::vector<std::string> local_addresses() override { return {"127.0.0.1"}; }
  bool logged(const char* needle) {
    std::lock_guard<std::mutex> l(mu);
    for (auto& s : logs) if (s.find(needle) != std::string::npos) return true;
    return false;
  }
};

static int tcp_connect(int port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, (struct sockaddr*)&a, sizeof a) != 0) { close(fd); return -1; }
  return fd;
}
static void udp_send(int fd, int port, const uint8_t* d, size_t n) {
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  sendto(fd, d, n, 0, (struct sockaddr*)&a, sizeof a);
}

// ---------------------------------------------------------------------------------------------- test sender
struct Sender {
  int fd = -1;
  bool enc = false;
  FrameEncryptor e;
  FrameDecryptor d;
  RtspParser parser{1 << 20};
  int cseq = 0;
  uint8_t K[64];

  ~Sender() { if (fd >= 0) close(fd); }
  bool connect_to(int port) { fd = tcp_connect(port); return fd >= 0; }
  bool request(const std::string& method, const std::string& uri, const std::vector<uint8_t>& body, const char* ctype,
               RtspMessage& resp, std::vector<std::pair<std::string, std::string>> headers = {}) {
    std::vector<uint8_t> raw = rtsp_request(method, uri, ++cseq, headers, body, ctype);
    std::vector<uint8_t> out;
    if (enc) e.encrypt(raw.data(), raw.size(), out); else out = raw;
    if (!send_all(fd, out.data(), out.size())) return false;
    int64_t deadline = mono_ns() + 5000000000LL;
    std::vector<uint8_t> buf(8192), plain;
    while (mono_ns() < deadline) {
      if (parser.next(resp)) return true;
      if (wait_readable(fd, 100) <= 0) continue;
      ssize_t k = recv(fd, buf.data(), buf.size(), 0);
      if (k <= 0) return false;
      if (enc) {
        plain.clear();
        if (!d.feed(buf.data(), (size_t)k, plain)) return false;
        parser.feed(plain.data(), plain.size());
      } else {
        parser.feed(buf.data(), (size_t)k);
      }
    }
    return false;
  }
  bool request_plist(const std::string& method, const std::string& uri, const Plist& body, RtspMessage& resp, Plist* out) {
    if (!request(method, uri, bplist_write(body), "application/x-apple-binary-plist", resp)) return false;
    if (out && !resp.body.empty() && !bplist_parse(resp.body.data(), resp.body.size(), *out)) return false;
    return true;
  }
  bool pair(const char* pin = "3939") {
    RtspMessage r;
    Tlv8Writer m1;
    m1.add_u8(kTlvState, 1);
    m1.add_u8(kTlvMethod, 0);
    m1.add_u8(kTlvFlags, 0x10);
    if (!request("POST", "/pair-setup", m1.bytes(), "application/octet-stream", r) || r.status != 200) return false;
    std::vector<Tlv8Item> items;
    if (!tlv8_parse(r.body.data(), r.body.size(), items)) return false;
    const std::vector<uint8_t>* salt = tlv8_find(items, kTlvSalt);
    const std::vector<uint8_t>* B = tlv8_find(items, kTlvPublicKey);
    if (!salt || !B || tlv8_int(items, kTlvState) != 2) return false;
    SrpClient c;
    uint8_t a[32];
    random_bytes(a, 32);
    if (!c.begin("Pair-Setup", pin, a, 32) || !c.set_salt_B(salt->data(), salt->size(), B->data(), B->size())) return false;
    Tlv8Writer m3;
    m3.add_u8(kTlvState, 3);
    m3.add(kTlvPublicKey, c.A_padded());
    m3.add(kTlvProof, c.M1(), 64);
    if (!request("POST", "/pair-setup", m3.bytes(), "application/octet-stream", r) || r.status != 200) return false;
    items.clear();
    tlv8_parse(r.body.data(), r.body.size(), items);
    const std::vector<uint8_t>* proof = tlv8_find(items, kTlvProof);
    if (tlv8_int(items, kTlvState) != 4 || !proof || proof->size() != 64 || memcmp(proof->data(), c.M2(), 64) != 0) return false;
    memcpy(K, c.K(), 64);
    ChannelKeys keys;
    derive_channel_keys(K, ChannelKind::Control, keys, false);
    e.set_key(keys.encrypt);
    d.set_key(keys.decrypt);
    enc = true;
    return true;
  }
  // Session SETUP; returns the event port (0 on failure) and connects to it.
  int event_fd = -1;
  int setup_session(Plist* reply = nullptr) {
    Plist req = Plist::dict();
    req.set("timingProtocol", Plist::string("PTP"));
    req.set("name", Plist::string("loopback test"));
    req.set("model", Plist::string("Test1,1"));
    Plist tpi = Plist::dict(), addrs = Plist::array();
    addrs.push(Plist::string("127.0.0.1"));
    tpi.set("Addresses", addrs);
    tpi.set("ID", Plist::string("127.0.0.1"));
    req.set("timingPeerInfo", tpi);
    RtspMessage r;
    Plist out;
    if (!request_plist("SETUP", "rtsp://127.0.0.1/1234", req, r, &out) || r.status != 200) return 0;
    if (reply) *reply = out;
    int port = (int)out.get("eventPort").as_int(0);
    if (port > 0) event_fd = tcp_connect(port);
    return port;
  }
};

// --------------------------------------------------------------------------------------------- fake PTP master
static const int kPtpEvent = 31319, kPtpGeneral = 31320;
static const int64_t kMasterOffset = 1000000LL * 1000000000LL + 123456789;   // master = local + this
static const uint64_t kClockId = 0x0011223344556677ull;

static std::vector<uint8_t> ptp_msg(uint8_t type, uint16_t seq, int64_t tsNs) {
  std::vector<uint8_t> m(44, 0);
  m[0] = (uint8_t)(0x10 | type);
  m[1] = 0x02;
  m[3] = 44;
  if (type == 0) m[6] = 0x02;   // twoStepFlag
  for (int i = 0; i < 8; i++) m[20 + i] = (uint8_t)(kClockId >> (56 - 8 * i));
  m[29] = 1;
  m[30] = (uint8_t)(seq >> 8);
  m[31] = (uint8_t)seq;
  m[32] = type == 0 ? 0 : 2;
  m[33] = (uint8_t)(int8_t)-3;
  uint64_t s = (uint64_t)(tsNs / 1000000000LL);
  uint32_t ns = (uint32_t)(tsNs % 1000000000LL);
  for (int i = 0; i < 6; i++) m[34 + i] = (uint8_t)(s >> (40 - 8 * i));
  for (int i = 0; i < 4; i++) m[40 + i] = (uint8_t)(ns >> (24 - 8 * i));
  return m;
}

struct FakeMaster {
  std::atomic<bool> run{true};
  std::thread th;
  FakeMaster() {
    th = std::thread([this] {
      int fd = socket(AF_INET, SOCK_DGRAM, 0);
      uint16_t seq = 0;
      while (run) {
        int64_t t = mono_ns();
        std::vector<uint8_t> sync = ptp_msg(0, seq, 0);
        udp_send(fd, kPtpEvent, sync.data(), sync.size());
        std::vector<uint8_t> fu = ptp_msg(8, seq, t + kMasterOffset);
        udp_send(fd, kPtpGeneral, fu.data(), fu.size());
        seq++;
        sleep_ms(125);
      }
      close(fd);
    });
  }
  ~FakeMaster() { run = false; th.join(); }
};

// --------------------------------------------------------------------------------------------- audio helpers
struct AlacSource {   // test audio, encoded with libavcodec's ALAC encoder (ff_alac.h)
  FfAlacEncoder enc;
  int rate;
  double freq, amp;
  uint64_t frame = 0;
  AlacSource(int rate_, double f, double a) : enc(rate_), rate(rate_), freq(f), amp(a) {}
  std::vector<uint8_t> next() {   // one 352-frame ALAC packet of a sine starting at phase 0 at frame 0
    int16_t pcm[2 * 352];
    for (int i = 0; i < 352; i++) {
      double v = amp * sin(2 * M_PI * freq * (double)(frame + i) / rate);
      pcm[2 * i] = pcm[2 * i + 1] = (int16_t)lrint(v);
    }
    frame += 352;
    return enc.encode(pcm, 352);
  }
};

static void put32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static std::vector<uint8_t> buffered_packet(const uint8_t key[32], uint32_t seq, uint32_t ts, uint32_t ssrc,
                                            const std::vector<uint8_t>& payload) {
  uint8_t hdr[12];
  put32(hdr, 0x80000000u | (seq & 0x7FFFFF));
  put32(hdr + 4, ts);
  put32(hdr + 8, ssrc);
  uint8_t nonce[8];
  random_bytes(nonce, 8);
  std::vector<uint8_t> body;
  audio_encrypt(key, hdr, payload.data(), payload.size(), nonce, body);
  size_t total = 2 + 12 + body.size();
  std::vector<uint8_t> p;
  p.push_back((uint8_t)(total >> 8));
  p.push_back((uint8_t)total);
  p.insert(p.end(), hdr, hdr + 12);
  p.insert(p.end(), body.begin(), body.end());
  return p;
}

static std::vector<uint8_t> realtime_packet(const uint8_t key[32], uint16_t seq, uint32_t ts, bool marker,
                                            const std::vector<uint8_t>& payload) {
  uint8_t hdr[12];
  hdr[0] = 0x80;
  hdr[1] = marker ? 0xE0 : 0x60;
  hdr[2] = (uint8_t)(seq >> 8);
  hdr[3] = (uint8_t)seq;
  put32(hdr + 4, ts);
  put32(hdr + 8, 0x12345678);
  uint8_t nonce[8];
  random_bytes(nonce, 8);
  std::vector<uint8_t> p(hdr, hdr + 12);
  audio_encrypt(key, hdr, payload.data(), payload.size(), nonce, p);
  return p;
}

// Plays like a speaker: renders 10 ms blocks at 48 kHz, each 15 ms before it is "heard".
struct Speaker {
  Receiver& r;
  std::vector<int16_t> pcm;   // stereo
  int64_t T0;
  std::thread th;
  Speaker(Receiver& rx, int64_t start, int blocks) : r(rx), T0(start) {
    pcm.resize((size_t)blocks * 480 * 2);
    th = std::thread([this, blocks] {
      for (int i = 0; i < blocks; i++) {
        int64_t T = T0 + (int64_t)i * 10000000LL;
        sleep_until_ns(T - 15000000LL);
        r.render(&pcm[(size_t)i * 960], 480, T);
      }
    });
  }
  void join() { th.join(); }
  // local time of the first sample with |value| > thr, or -1
  int64_t first_sound(int thr = 100) const {
    for (size_t i = 0; i < pcm.size() / 2; i++)
      if (abs(pcm[2 * i]) > thr) return T0 + (int64_t)((double)i * 1e9 / 48000);
    return -1;
  }
  size_t index_at(int64_t t) const { return t <= T0 ? 0 : (size_t)((double)(t - T0) * 48000 / 1e9); }
  int peak(int64_t from, int64_t to) const {
    int p = 0;
    for (size_t i = index_at(from); i < index_at(to) && i < pcm.size() / 2; i++) p = std::max(p, abs((int)pcm[2 * i]));
    return p;
  }
  double freq(int64_t from, int64_t to) const {   // zero crossings of the left channel
    size_t a = index_at(from), b = std::min(index_at(to), pcm.size() / 2);
    int crossings = 0;
    for (size_t i = a + 1; i < b; i++) if ((pcm[2 * (i - 1)] < 0) != (pcm[2 * i] < 0)) crossings++;
    return crossings / 2.0 / ((double)(b - a) / 48000);
  }
};

static ReceiverConfig test_config() {
  ReceiverConfig c;
  c.name = "Loopback";
  c.controlPort = 0;
  c.ptpEventPort = kPtpEvent;
  c.ptpGeneralPort = kPtpGeneral;
  return c;
}

// ================================================================================================== tests
TEST(plain_connection_rules) {
  TestPlatform P;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender s;
  CHECK(s.connect_to(r.control_port()));
  RtspMessage m;
  // GET /info with the qualifier (SPEC 2.4)
  Plist q = Plist::dict(), qa = Plist::array();
  qa.push(Plist::string("txtAirPlay"));
  q.set("qualifier", qa);
  Plist info;
  CHECK(s.request_plist("GET", "/info", q, m, &info));
  CHECK_EQ(m.status, 200);
  CHECK_EQ(info.get("name").str(), std::string("Loopback"));
  CHECK_EQ(info.get("features").as_uint(), kFeaturesBit51);
  CHECK_EQ(info.get("pk").str().size(), (size_t)32);
  CHECK_EQ(m.header_or("Server"), std::string("AirTunes/366.0"));
  // a qualifier we do not understand -> 400
  Plist bad = Plist::dict();
  bad.set("qualifier", Plist::string("nope"));
  CHECK(s.request_plist("GET", "/info", bad, m, nullptr));
  CHECK_EQ(m.status, 400);
  // OPTIONS
  CHECK(s.request("OPTIONS", "*", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  CHECK(m.header("Public") && m.header("Public")->find("SETRATEANCHORTIME") == std::string::npos &&
        m.header("Public")->find("FLUSHBUFFERED") != std::string::npos);
  // SETUP before pairing -> 470
  CHECK(s.request_plist("SETUP", "rtsp://127.0.0.1/1", Plist::dict(), m, nullptr));
  CHECK_EQ(m.status, 470);
  // wrong PIN: M4 carries an error and the receiver closes the connection
  CHECK(!s.pair("1234"));
  r.stop();
}

TEST(encrypted_control_requests) {
  TestPlatform P;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender s;
  CHECK(s.connect_to(r.control_port()));
  CHECK(s.pair());
  RtspMessage m;
  Plist info;
  CHECK(s.request("GET", "/info", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  CHECK(bplist_parse(m.body.data(), m.body.size(), info) && info.get("deviceID").str() == r.info().deviceId);
  // fp-setup: message 1 has no tables (501), message 2 is header + last 20 bytes
  std::vector<uint8_t> fp1 = {0x46, 0x50, 0x4c, 0x59, 3, 1, 1, 0, 0, 0, 0, 4, 2, 0, 2, 0xbb};
  CHECK(s.request("POST", "/fp-setup", fp1, "application/octet-stream", m));
  CHECK_EQ(m.status, 501);
  std::vector<uint8_t> fp2(164, 0x11);
  memcpy(fp2.data(), "FPLY", 4);
  fp2[4] = 3; fp2[5] = 1; fp2[6] = 3;
  for (int i = 0; i < 20; i++) fp2[144 + i] = (uint8_t)i;
  CHECK(s.request("POST", "/fp-setup", fp2, "application/octet-stream", m));
  CHECK_EQ(m.status, 200);
  CHECK_EQ(m.body.size(), (size_t)32);
  if (m.body.size() == 32) { CHECK_EQ(m.body[11], (uint8_t)0x14); CHECK_EQ(m.body[12], (uint8_t)0); CHECK_EQ(m.body[31], (uint8_t)19); }
  // session SETUP gives an event port that accepts
  Plist rep;
  int ev = s.setup_session(&rep);
  CHECK(ev > 0);
  CHECK(s.event_fd >= 0);
  CHECK_EQ(rep.get("timingPort").as_int(-1), (int64_t)0);
  CHECK_EQ(rep.get("timingPeerInfo").get("ID").str(), std::string("127.0.0.1"));
  // volume
  CHECK(s.request("SET_PARAMETER", "rtsp://127.0.0.1/1", {}, nullptr, m));
  std::string v = "volume: -12.500000\r\n";
  CHECK(s.request("SET_PARAMETER", "rtsp://127.0.0.1/1", std::vector<uint8_t>(v.begin(), v.end()), "text/parameters", m));
  CHECK_EQ(m.status, 200);
  std::string g = "volume\r\n";
  CHECK(s.request("GET_PARAMETER", "rtsp://127.0.0.1/1", std::vector<uint8_t>(g.begin(), g.end()), "text/parameters", m));
  CHECK_EQ(std::string(m.body.begin(), m.body.end()), std::string("volume: -12.500000\r\n"));
  // unknown things
  CHECK(s.request("POST", "/pair-add", {}, nullptr, m));
  CHECK_EQ(m.status, 501);
  CHECK(s.request("POST", "/feedback", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  CHECK(s.request("FOOBAR", "rtsp://127.0.0.1/1", {}, nullptr, m));
  CHECK_EQ(m.status, 501);
  // big body over the limit is read and dropped without breaking the connection
  std::vector<uint8_t> art((1 << 20) + 5000, 0xAB);
  CHECK(s.request("SET_PARAMETER", "rtsp://127.0.0.1/1", art, "image/jpeg", m));
  CHECK_EQ(m.status, 200);
  CHECK(s.request("OPTIONS", "*", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  CHECK(s.request_plist("TEARDOWN", "rtsp://127.0.0.1/1", Plist::dict(), m, nullptr));
  CHECK_EQ(m.status, 200);
  r.stop();
  // the volume was stored
  std::vector<uint8_t> vol;
  CHECK(P.load("vol", vol) && atof(std::string(vol.begin(), vol.end()).c_str()) == -12.5);
}

TEST(buffered_alac_synced_playback) {
  TestPlatform P;
  FakeMaster master;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender s;
  CHECK(s.connect_to(r.control_port()));
  CHECK(s.pair());
  CHECK(s.setup_session() > 0);
  // stream SETUP: buffered, ALAC 48000/16
  uint8_t shk[32];
  random_bytes(shk, 32);
  Plist st = Plist::dict();
  st.set("type", Plist::integer(103));
  st.set("audioFormat", Plist::integer(0x100000));
  st.set("spf", Plist::integer(352));
  st.set("sr", Plist::integer(48000));
  st.set("shk", Plist::data(shk, 32));
  st.set("supportsDynamicStreamID", Plist::boolean(true));
  Plist req = Plist::dict(), arr = Plist::array();
  arr.push(st);
  req.set("streams", arr);
  RtspMessage m;
  Plist rep;
  CHECK(s.request_plist("SETUP", "rtsp://127.0.0.1/1", req, m, &rep));
  CHECK_EQ(m.status, 200);
  const Plist& o = rep.get("streams").at(0);
  CHECK_EQ(o.get("type").as_int(), (int64_t)103);
  CHECK_EQ(o.get("audioBufferSize").as_int(), (int64_t)(4 << 20));
  CHECK(o.has("streamID"));
  int dataPort = (int)o.get("dataPort").as_int(0);
  CHECK(dataPort > 0);
  int dfd = tcp_connect(dataPort);
  CHECK(dfd >= 0);
  // 3 s of a 1 kHz sine, plus one filler packet (SSRC 0) that must be skipped
  AlacSource src(48000, 1000.0, 10000.0);
  const uint32_t ts0 = 4000000000u;   // wraps during the stream: checks the serial arithmetic
  const uint32_t seq0 = 0x7FFF00;     // 23-bit sequence wraps too
  std::vector<uint8_t> all;
  for (int i = 0; i < 410; i++) {
    std::vector<uint8_t> p = buffered_packet(shk, seq0 + i, ts0 + 352u * i, 0x14000000, src.next());
    all.insert(all.end(), p.begin(), p.end());
  }
  CHECK(send_all(dfd, all.data(), all.size()));
  sleep_ms(600);   // PTP clock must be trusted (>= 400 ms of Syncs)
  // anchor: frame ts0 is heard 400 ms from now
  int64_t anchorLocal = mono_ns() + 400000000LL;
  int64_t anchorMaster = anchorLocal + kMasterOffset;
  Plist a = Plist::dict();
  a.set("rate", Plist::integer(1));
  a.set("rtpTime", Plist::uinteger(ts0));
  a.set("networkTimeSecs", Plist::integer(anchorMaster / 1000000000LL));
  uint64_t frac = (uint64_t)((double)(anchorMaster % 1000000000LL) / 1e9 * 18446744073709551616.0);
  a.set("networkTimeFrac", Plist::uinteger(frac));
  a.set("networkTimeTimelineID", Plist::uinteger(kClockId));
  std::string v0 = "volume: 0.0\r\n";   // the stored default is -15 dB (SPEC 7.1)
  CHECK(s.request("SET_PARAMETER", "rtsp://127.0.0.1/1", std::vector<uint8_t>(v0.begin(), v0.end()), "text/parameters", m));
  Speaker spk(r, mono_ns() + 50000000LL, 150);   // 1.5 s of output
  CHECK(s.request_plist("SETRATEANCHORTIME", "rtsp://127.0.0.1/1", a, m, nullptr));
  CHECK_EQ(m.status, 200);
  sleep_ms(1100);
  std::string vol = "volume: -6.0206\r\n";
  CHECK(s.request("SET_PARAMETER", "rtsp://127.0.0.1/1", std::vector<uint8_t>(vol.begin(), vol.end()), "text/parameters", m));
  spk.join();
  PlayerStats ps = r.stats();
  CHECK(ps.synced);
  int64_t first = spk.first_sound();
  double startErrMs = (first - anchorLocal) / 1e6;
  printf("    start error %.3f ms, final sync error %.3f ms, underrun %u frames, %u decoded, %u re-seeks\n", startErrMs,
         ps.lastErrorMs, ps.underrunFrames, ps.decoded, ps.reseeks);
  CHECK(first > 0);
  CHECK(fabs(startErrMs) < 1.0);
  CHECK(fabs(ps.lastErrorMs) < 1.0);
  double f = spk.freq(anchorLocal + 100000000LL, anchorLocal + 600000000LL);
  int p1 = spk.peak(anchorLocal + 100000000LL, anchorLocal + 600000000LL);
  int p2 = spk.peak(spk.T0 + 1300000000LL, spk.T0 + 1500000000LL);
  printf("    tone %.1f Hz, peak %d at 0 dB, %d at -6 dB\n", f, p1, p2);
  CHECK(fabs(f - 1000.0) < 5.0);
  CHECK(p1 > 9500 && p1 < 10500);
  CHECK(p2 > 4750 && p2 < 5250);
  CHECK_EQ(ps.decodeErrors, 0u);
  CHECK_EQ(ps.underrunFrames, 0u);
  // flush now (until 0 = everything): output stops
  Plist fl = Plist::dict();
  fl.set("flushUntilSeq", Plist::integer(0));
  fl.set("flushUntilTS", Plist::integer(0));
  CHECK(s.request_plist("FLUSHBUFFERED", "rtsp://127.0.0.1/1", fl, m, nullptr));
  CHECK_EQ(m.status, 200);
  int16_t blk[960];
  CHECK_EQ(r.render(blk, 480, mono_ns() + 15000000LL), (size_t)0);
  // stream teardown, then session teardown
  Plist td = Plist::dict(), tds = Plist::array(), one = Plist::dict();
  one.set("type", Plist::integer(103));
  tds.push(one);
  td.set("streams", tds);
  CHECK(s.request_plist("TEARDOWN", "rtsp://127.0.0.1/1", td, m, nullptr));
  CHECK_EQ(m.status, 200);
  CHECK(s.request_plist("TEARDOWN", "rtsp://127.0.0.1/1", Plist::dict(), m, nullptr));
  close(dfd);
  r.stop();
}

TEST(buffered_pause_and_deferred_flush) {
  TestPlatform P;
  FakeMaster master;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender s;
  CHECK(s.connect_to(r.control_port()) && s.pair() && s.setup_session() > 0);
  uint8_t shk[32];
  random_bytes(shk, 32);
  Plist st = Plist::dict();
  st.set("type", Plist::integer(103));
  st.set("audioFormat", Plist::integer(0x40000));
  st.set("spf", Plist::integer(352));
  st.set("shk", Plist::data(shk, 32));
  Plist req = Plist::dict(), arr = Plist::array();
  arr.push(st);
  req.set("streams", arr);
  RtspMessage m;
  Plist rep;
  CHECK(s.request_plist("SETUP", "rtsp://127.0.0.1/1", req, m, &rep));
  int dfd = tcp_connect((int)rep.get("streams").at(0).get("dataPort").as_int(0));
  // track A: 1 s of 1 kHz (seq 0..125), track B: 1 s of 2 kHz (seq 126..), both ALAC 44.1k
  AlacSource a1(44100, 1000.0, 8000.0), a2(44100, 2000.0, 8000.0);
  std::vector<uint8_t> all;
  for (int i = 0; i < 126; i++) { auto p = buffered_packet(shk, i, 352u * i, 0x12000000, a1.next()); all.insert(all.end(), p.begin(), p.end()); }
  for (int i = 126; i < 252; i++) { auto p = buffered_packet(shk, i, 352u * i, 0x12000000, a2.next()); all.insert(all.end(), p.begin(), p.end()); }
  CHECK(send_all(dfd, all.data(), all.size()));
  sleep_ms(600);
  int64_t anchorLocal = mono_ns() + 300000000LL, am = anchorLocal + kMasterOffset;
  Plist a = Plist::dict();
  a.set("rate", Plist::integer(1));
  a.set("rtpTime", Plist::integer(0));
  a.set("networkTimeSecs", Plist::integer(am / 1000000000LL));
  a.set("networkTimeFrac", Plist::uinteger((uint64_t)((double)(am % 1000000000LL) / 1e9 * 18446744073709551616.0)));
  a.set("networkTimeTimelineID", Plist::uinteger(kClockId));
  // deferred flush: at seq 40 skip to seq 126 (track B) -- "next track already buffered"
  Plist fl = Plist::dict();
  fl.set("flushFromSeq", Plist::integer(40));
  fl.set("flushFromTS", Plist::integer(40 * 352));
  fl.set("flushUntilSeq", Plist::integer(126));
  fl.set("flushUntilTS", Plist::integer(126 * 352));
  CHECK(s.request_plist("FLUSHBUFFERED", "rtsp://127.0.0.1/1", fl, m, nullptr));
  CHECK_EQ(m.status, 200);
  Speaker spk(r, mono_ns() + 50000000LL, 120);
  CHECK(s.request_plist("SETRATEANCHORTIME", "rtsp://127.0.0.1/1", a, m, nullptr));
  spk.join();
  // until frame 40*352 (0.319 s after the anchor) 1 kHz; the frames of seq 40..125 are dropped, so the timeline
  // jumps: B's first frame (126*352) plays at its own scheduled time 1.006 s after the anchor; silence between.
  double fA = spk.freq(anchorLocal + 50000000LL, anchorLocal + 300000000LL);
  int gap = spk.peak(anchorLocal + 340000000LL, anchorLocal + 990000000LL);
  printf("    track A %.1f Hz, peak in the flushed range %d, deferred flush %s\n", fA, gap,
         P.logged("deferred flush done") ? "done" : "NOT done");
  CHECK(fabs(fA - 1000.0) < 8.0);
  CHECK(P.logged("deferred flush done"));
  CHECK(gap < 100);
  // pause: rate 0 without time keeps the buffer; output stops at once
  Plist pz = Plist::dict();
  pz.set("rate", Plist::integer(0));
  CHECK(s.request_plist("SETRATEANCHORTIME", "rtsp://127.0.0.1/1", pz, m, nullptr));
  int16_t blk[960];
  CHECK_EQ(r.render(blk, 480, mono_ns() + 15000000LL), (size_t)0);
  close(dfd);
  r.stop();
}

TEST(realtime_alac_with_retransmit) {
  TestPlatform P;
  FakeMaster master;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender s;
  CHECK(s.connect_to(r.control_port()) && s.pair() && s.setup_session() > 0);
  int ctl = udp_bind(0, false), dat = socket(AF_INET, SOCK_DGRAM, 0);
  uint8_t shk[32];
  random_bytes(shk, 32);
  Plist st = Plist::dict();
  st.set("type", Plist::integer(96));
  st.set("audioFormat", Plist::integer(0x40000));
  st.set("spf", Plist::integer(352));
  st.set("shk", Plist::data(shk, 32));
  st.set("controlPort", Plist::integer(socket_port(ctl)));
  Plist req = Plist::dict(), arr = Plist::array();
  arr.push(st);
  req.set("streams", arr);
  RtspMessage m;
  Plist rep;
  CHECK(s.request_plist("SETUP", "rtsp://127.0.0.1/1", req, m, &rep));
  CHECK_EQ(m.status, 200);
  int rDataPort = (int)rep.get("streams").at(0).get("dataPort").as_int(0);
  int rCtlPort = (int)rep.get("streams").at(0).get("controlPort").as_int(0);
  CHECK(rDataPort > 0 && rCtlPort > 0);
  CHECK(s.request("RECORD", "rtsp://127.0.0.1/1", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  sleep_ms(600);
  // packets for 1.5 s of 1 kHz at 44.1k; packet 20 is "lost" and only sent when asked for (0xD5 -> 0xD6)
  AlacSource src(44100, 1000.0, 9000.0);
  const uint16_t seq0 = 65500;   // wraps
  const uint32_t ts0 = 1234567;
  std::vector<std::vector<uint8_t>> pk;
  for (int i = 0; i < 190; i++) pk.push_back(realtime_packet(shk, (uint16_t)(seq0 + i), ts0 + 352u * i, i == 0, src.next()));
  // time announce: frame ts0 at the output 300 ms from now (SPEC 4.2.2)
  int64_t anchorLocal = mono_ns() + 300000000LL;
  uint8_t ann[28] = {0x90, 0xD7, 0, 1};
  put32(ann + 4, ts0);
  uint64_t mt = (uint64_t)(anchorLocal + kMasterOffset);
  for (int i = 0; i < 8; i++) ann[8 + i] = (uint8_t)(mt >> (56 - 8 * i));
  put32(ann + 16, ts0 + 77175);
  for (int i = 0; i < 8; i++) ann[20 + i] = (uint8_t)(kClockId >> (56 - 8 * i));
  udp_send(ctl, rCtlPort, ann, sizeof ann);
  Speaker spk(r, mono_ns() + 50000000LL, 130);
  int retransmitRequests = 0;
  std::thread answer([&] {   // the sender's control port: answer retransmit requests
    uint8_t b[64];
    int64_t end = mono_ns() + 1500000000LL;
    while (mono_ns() < end) {
      if (wait_readable(ctl, 50) <= 0) continue;
      ssize_t k = recv(ctl, b, sizeof b, 0);
      if (k == 8 && b[1] == 0xD5) {
        retransmitRequests++;
        uint16_t first = (uint16_t)(b[4] << 8 | b[5]);
        int idx = (uint16_t)(first - seq0);
        if (idx >= 0 && idx < (int)pk.size()) {
          std::vector<uint8_t> re = {0x80, 0xD6, b[2], b[3]};
          re.insert(re.end(), pk[idx].begin(), pk[idx].end());
          udp_send(ctl, rCtlPort, re.data(), re.size());
        }
      }
    }
  });
  // send ahead of the play time: 4 packets (32 ms of audio) every 10 ms. A shared CI runner can oversleep by tens of
  // milliseconds; at 25 ms per 4 packets the sender fell behind the play position there and the test failed.
  for (size_t i = 0; i < pk.size(); i++) {
    if (i != 20) udp_send(dat, rDataPort, pk[i].data(), pk[i].size());
    if (i % 4 == 3) sleep_ms(10);
    if (i == 100) udp_send(ctl, rCtlPort, ann, sizeof ann);   // announces repeat about once a second
  }
  spk.join();
  answer.join();
  PlayerStats ps = r.stats();
  int64_t first = spk.first_sound();
  double startErrMs = (first - anchorLocal) / 1e6;
  double f = spk.freq(anchorLocal + 100000000LL, anchorLocal + 800000000LL);
  printf("    start error %.3f ms, tone %.1f Hz, %d retransmit request(s), silence gaps %u, synced %d\n", startErrMs, f,
         retransmitRequests, ps.silenceGaps, ps.synced ? 1 : 0);
  CHECK(ps.synced);
  CHECK(fabs(startErrMs) < 1.0);
  CHECK(fabs(f - 1000.0) < 5.0);
  CHECK(retransmitRequests >= 1);
  CHECK_EQ(ps.silenceGaps, 0u);
  // FLUSH with RTP-Info stops output
  CHECK(s.request("FLUSH", "rtsp://127.0.0.1/1", {}, nullptr, m, {{"RTP-Info", "seq=200;rtptime=0"}}));
  CHECK_EQ(m.status, 200);
  int16_t blk[960];
  CHECK_EQ(r.render(blk, 480, mono_ns() + 15000000LL), (size_t)0);
  close(ctl);
  close(dat);
  r.stop();
}

TEST(newest_sender_takes_over) {
  TestPlatform P;
  Receiver r(P, test_config());
  CHECK(r.start());
  Sender a, b;
  CHECK(a.connect_to(r.control_port()) && a.pair() && a.setup_session() > 0);
  CHECK(b.connect_to(r.control_port()) && b.pair() && b.setup_session() > 0);
  // a's connection is closed by the receiver
  bool closed = false;
  for (int i = 0; i < 30 && !closed; i++) {
    if (wait_readable(a.fd, 100) > 0) {
      uint8_t x[64];
      closed = recv(a.fd, x, sizeof x, 0) <= 0;
    }
  }
  CHECK(closed);
  RtspMessage m;
  CHECK(b.request("OPTIONS", "*", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  // a pair-verify with a stored identity first, then transient pairing on the same connection (SPEC 3.5)
  Sender c;
  CHECK(c.connect_to(r.control_port()));
  uint8_t priv[32], pub[32];
  random_bytes(priv, 32);
  x25519_public(pub, priv);
  Tlv8Writer v1;
  v1.add_u8(kTlvState, 1);
  v1.add(kTlvPublicKey, pub, 32);
  CHECK(c.request("POST", "/pair-verify", v1.bytes(), "application/octet-stream", m));
  CHECK_EQ(m.status, 200);
  CHECK(c.pair());
  CHECK(c.request("OPTIONS", "*", {}, nullptr, m));
  CHECK_EQ(m.status, 200);
  r.stop();
}

TEST_MAIN()
