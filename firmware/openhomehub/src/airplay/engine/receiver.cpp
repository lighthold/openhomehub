#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "receiver.h"
#include "net.h"
#include "../core/bplist.h"
#include "../core/cipher_channel.h"
#include "../core/crypto.h"
#include "../core/rtp.h"
#include "../core/rtsp.h"
#include "../core/tlv8.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>

namespace ap {

void ap_log(Platform& p, const char* fmt, ...) {
  char b[320];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  p.log(b);
}

static const char* kBplistType = "application/x-apple-binary-plist";
static const int64_t kMs = 1000000LL;

static bool ends_with(const std::string& s, const char* suffix) {
  size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}
static std::string lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}
static std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

// ======================================================================================================
// Streams
// ======================================================================================================
class Stream {
 public:
  Stream(Receiver& r, Connection* c, int type) : r_(r), c_(c), type_(type) {}
  virtual ~Stream() { stop(); }
  // Every loop in the stream threads polls stop_ at least every 200 ms, so a join is quick.
  void stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    for (int& fd : fds_) close_socket(fd);
  }
  int type() const { return type_; }
  int64_t streamId = -1;

 protected:
  // Reads exactly n bytes, polling the stop flag. False on close, error or stop.
  bool read_exact(int fd, uint8_t* p, size_t n) {
    while (n) {
      int w = wait_readable(fd, 200);
      if (stop_) return false;
      if (w < 0) return false;
      if (w == 0) continue;
      ssize_t k = recv(fd, p, n, 0);
      if (k < 0 && errno == EINTR) continue;
      if (k <= 0) return false;
      p += k;
      n -= (size_t)k;
    }
    return true;
  }
  // Waits for the sender to connect to a listening socket; closes the listener afterwards (lwIP has few sockets).
  int accept_on(int& listenFd, int timeoutMs) {
    int waited = 0;
    while (!stop_ && waited < timeoutMs) {
      int w = wait_readable(listenFd, 200);
      if (w < 0) break;
      if (w == 0) { waited += 200; continue; }
      int fd = accept_one(listenFd, nullptr);
      if (fd >= 0) { close_socket(listenFd); return fd; }
    }
    close_socket(listenFd);
    return -1;
  }
  Receiver& r_;
  Connection* c_;
  int type_;
  std::atomic<bool> stop_{false};
  std::thread th_;
  std::vector<int> fds_;   // sockets owned (index meaning per subclass)
};

// Type 103: TCP, length-prefixed encrypted packets (SPEC 4.3).
class BufferedStream : public Stream {
 public:
  BufferedStream(Receiver& r, Connection* c, const uint8_t key[32]) : Stream(r, c, 103) { memcpy(key_, key, 32); }
  int open() {
    int l = listen_tcp(0, r_.plat_.dual_stack(), 1);
    if (l < 0) return -1;
    fds_ = {l, -1};
    int port = socket_port(l);
    r_.plat_.before_thread(ThreadRole::AudioRx, "ap_buffered");
    th_ = std::thread([this] { run(); });
    return port;
  }

 private:
  void run() {
    int fd = accept_on(fds_[0], 30000);
    if (fd < 0) { ap_log(r_.plat_, "[airplay] buffered stream: sender did not connect"); return; }
    fds_[1] = fd;
    ap_log(r_.plat_, "[airplay] buffered stream connected");
    std::vector<uint8_t> buf, pt;
    uint32_t bad = 0, badRun = 0, packets = 0;
    while (!stop_) {
      uint8_t lb[2];
      if (!read_exact(fd, lb, 2)) break;
      size_t total = (size_t)lb[0] << 8 | lb[1];
      if (total < kBufferedMinLen || total > kBufferedMaxLen) {
        ap_log(r_.plat_, "[airplay] buffered stream: bad packet length %u, closing", (unsigned)total);
        break;
      }
      buf.resize(total - 2);
      if (!read_exact(fd, buf.data(), buf.size())) break;
      RtpHeader h;
      if (!buffered_parse(buf.data(), buf.size(), h)) continue;
      if (!audio_decrypt(key_, buf.data(), buf.data() + 12, buf.size() - 12, pt)) {
        bad++;
        if (++badRun == 50) ap_log(r_.plat_, "[airplay] 50 buffered packets in a row failed to decrypt: wrong key?");
        continue;
      }
      badRun = 0;
      if (packets++ == 0) ap_log(r_.plat_, "[airplay] first buffered packet: seq %u ts %u ssrc 0x%08x, %u bytes",
                                 (unsigned)h.seq, (unsigned)h.timestamp, (unsigned)h.ssrc, (unsigned)pt.size());
      // TCP back-pressure (SPEC 4.3.1): do not read on while the store is full.
      while (!stop_ && r_.owns_audio(c_) && !r_.player_.wait_space(pt.size(), 200)) {}
      r_.with_player(c_, [&](Player& p) { p.add_packet(h.seq, h.timestamp, h.ssrc, pt.data(), pt.size()); });
    }
    if (bad) ap_log(r_.plat_, "[airplay] buffered stream: %u packets failed to decrypt", (unsigned)bad);
    ap_log(r_.plat_, "[airplay] buffered stream closed after %u packets", (unsigned)packets);
  }
  uint8_t key_[32];
};

// Type 96: UDP data + control (SPEC 4.2).
class RealtimeStream : public Stream {
 public:
  RealtimeStream(Receiver& r, Connection* c, const uint8_t key[32], const std::string& senderIp, int senderControlPort)
      : Stream(r, c, 96), senderIp_(senderIp), senderCtl_(senderControlPort) { memcpy(key_, key, 32); }
  bool open(int& dataPort, int& controlPort) {
    bool dual = r_.plat_.dual_stack();
    int d = udp_bind(0, dual), k = udp_bind(0, dual);
    if (d < 0 || k < 0) { close_socket(d); close_socket(k); return false; }
    fds_ = {d, k};
    dataPort = socket_port(d);
    controlPort = socket_port(k);
    struct sockaddr_storage ss;
    socklen_t len = sizeof ss;
    getsockname(k, (struct sockaddr*)&ss, &len);
    haveSender_ = senderCtl_ > 0 && make_sockaddr(senderIp_, senderCtl_, senderAddr_, senderLen_, ss.ss_family == AF_INET6);
    r_.plat_.before_thread(ThreadRole::AudioRx, "ap_realtime");
    th_ = std::thread([this] { run(); });
    return true;
  }

 private:
  struct Req { uint16_t first, count; int tries; int64_t due; };
  void run() {
    std::vector<uint8_t> buf(2048);
    int d = fds_[0], k = fds_[1];
    while (!stop_) {
      fd_set rs;
      FD_ZERO(&rs);
      FD_SET(d, &rs);
      FD_SET(k, &rs);
      struct timeval tv = {0, 20000};
      int n = select((d > k ? d : k) + 1, &rs, nullptr, nullptr, &tv);
      if (stop_) break;
      if (n < 0 && errno != EINTR) break;
      if (n > 0 && FD_ISSET(d, &rs)) {
        ssize_t got = recv(d, buf.data(), buf.size(), 0);
        if (got > 0) on_data(buf.data(), (size_t)got, false);
      }
      if (n > 0 && FD_ISSET(k, &rs)) {
        ssize_t got = recv(k, buf.data(), buf.size(), 0);
        if (got > 0) on_control(buf.data(), (size_t)got);
      }
      send_requests();
    }
    ap_log(r_.plat_, "[airplay] realtime stream closed: %u packets, %u retransmit requests, %u bad",
           (unsigned)packets_, (unsigned)requests_, (unsigned)bad_);
  }
  void on_data(const uint8_t* p, size_t len, bool retransmitted) {
    RtpHeader h;
    if (!rtp_parse(p, len, h)) return;
    if (!audio_decrypt(key_, p, p + 12, len - 12, pt_)) {
      bad_++;
      if (++badRun_ == 50) ap_log(r_.plat_, "[airplay] 50 realtime packets in a row failed to decrypt: wrong key?");
      return;
    }
    badRun_ = 0;
    if (packets_++ == 0) ap_log(r_.plat_, "[airplay] first realtime packet: seq %u ts %u", (unsigned)h.seq, (unsigned)h.timestamp);
    if (!retransmitted) {
      if (haveSeq_) {
        int32_t gap = seq16_diff(h.seq, nextSeq_);
        if (gap > 0 && gap < 256 && reqs_.size() < 16)   // missing packets: ask again (SPEC 4.2.3)
          reqs_.push_back(Req{(uint16_t)nextSeq_, (uint16_t)gap, 0, r_.plat_.now_ns()});
        if (gap >= 0) nextSeq_ = (h.seq + 1) & 0xFFFF;
        else if (gap < -1000) nextSeq_ = (h.seq + 1) & 0xFFFF;   // sender restarted its sequence
      } else {
        haveSeq_ = true;
        nextSeq_ = (h.seq + 1) & 0xFFFF;
      }
    } else {
      for (auto it = reqs_.begin(); it != reqs_.end(); ++it)   // shrink a pending request that this answers
        if (it->count && h.seq == it->first) { it->first++; if (--it->count == 0) { reqs_.erase(it); } break; }
    }
    r_.with_player(c_, [&](Player& pl) { pl.add_packet(h.seq, h.timestamp, h.ssrc, pt_.data(), pt_.size()); });
  }
  void on_control(const uint8_t* p, size_t len) {
    if (len < 4) return;
    uint8_t type = p[1];
    if (type == 0xD7) {
      TimeAnnounce ta;
      if (!parse_time_announce(p, len, ta)) return;
      Anchor a;
      a.valid = true;
      a.rtp = ta.rtpNow;
      a.masterNs = (int64_t)ta.networkTimeNs;
      a.clockId = ta.clockId;
      if (announces_++ == 0)
        ap_log(r_.plat_, "[airplay] first time announce: rtp %u, clock %016llx, sender latency %d frames",
               (unsigned)ta.rtpNow, (unsigned long long)ta.clockId, (int)ts_diff(ta.rtpSent, ta.rtpNow));
      r_.with_player(c_, [&](Player& pl) { pl.set_anchor(a); });
    } else if (type == 0xD6) {
      size_t innerLen = 0;
      const uint8_t* inner = retransmit_inner(p, len, innerLen);
      if (inner) on_data(inner, innerLen, true);
    }
    // 0xD4 (NTP sync) is not used: we always answer SETUP with PTP (SPEC 5.6).
  }
  void send_requests() {
    if (!haveSender_ || reqs_.empty()) return;
    int64_t now = r_.plat_.now_ns();
    for (auto it = reqs_.begin(); it != reqs_.end();) {
      if (now >= it->due) {
        uint8_t pkt[8];
        build_retransmit_request(reqCounter_++, it->first, it->count, pkt);
        sendto(fds_[1], pkt, sizeof pkt, 0, (struct sockaddr*)&senderAddr_, senderLen_);
        requests_++;
        it->tries++;
        it->due = now + 40 * kMs;   // SPEC 4.2.3: 2-3 tries, 30-50 ms apart
      }
      if (it->tries >= 3) it = reqs_.erase(it); else ++it;
    }
  }
  uint8_t key_[32];
  std::string senderIp_;
  int senderCtl_;
  struct sockaddr_storage senderAddr_;
  socklen_t senderLen_ = 0;
  bool haveSender_ = false;
  std::vector<uint8_t> pt_;
  bool haveSeq_ = false;
  uint32_t nextSeq_ = 0;
  std::vector<Req> reqs_;
  uint16_t reqCounter_ = 0;
  uint32_t packets_ = 0, bad_ = 0, badRun_ = 0, requests_ = 0, announces_ = 0;
};

// Type 130 (remote-control data stream; we do not advertise what asks for it): accept and discard (SPEC 2.5.5).
class SinkStream : public Stream {
 public:
  SinkStream(Receiver& r, Connection* c) : Stream(r, c, 130) {}
  int open() {
    int l = listen_tcp(0, r_.plat_.dual_stack(), 1);
    if (l < 0) return -1;
    fds_ = {l, -1};
    int port = socket_port(l);
    r_.plat_.before_thread(ThreadRole::Event, "ap_sink");
    th_ = std::thread([this] {
      int fd = accept_on(fds_[0], 30000);
      if (fd < 0) return;
      fds_[1] = fd;
      uint8_t b[512];
      while (!stop_) {
        int w = wait_readable(fd, 200);
        if (w < 0) break;
        if (w == 0) continue;
        if (recv(fd, b, sizeof b, 0) <= 0) break;
      }
    });
    return port;
  }
};

// ======================================================================================================
// Control connection
// ======================================================================================================
class Connection {
 public:
  Connection(Receiver& r, int fd, const std::string& peer, uint32_t id)
      : r_(r), fd_(fd), peer_(peer), id_(id), parser_(r.cfg_.maxBody) {
    peerIp_ = peer_string(fd, false);
    localIp_ = local_string(fd);
  }
  void run();
  void kick() { kicked_ = true; shutdown_socket(fd_); }
  int fd() const { return fd_; }
  const std::string& peer() const { return peer_; }
  std::thread th_;
  std::atomic<bool> done_{false};

 private:
  bool handle(const RtspMessage& m);
  void send(const RtspMessage& m, const RtspResponse& resp);
  void cleanup();
  bool parse_body(const RtspMessage& m, Plist& out);
  void on_info(const RtspMessage& m, RtspResponse& resp);
  bool on_pair_setup(const RtspMessage& m, RtspResponse& resp, bool& encryptAfter);
  void on_pair_verify(const RtspMessage& m, RtspResponse& resp);
  void on_fp_setup(const RtspMessage& m, RtspResponse& resp);
  void on_setup(const RtspMessage& m, RtspResponse& resp);
  void on_setup_session(const Plist& req, RtspResponse& resp);
  void on_setup_streams(const Plist& req, RtspResponse& resp);
  void on_teardown(const RtspMessage& m, RtspResponse& resp);
  void on_anchor(const RtspMessage& m, RtspResponse& resp);
  void on_flush_buffered(const RtspMessage& m, RtspResponse& resp);
  void on_flush(const RtspMessage& m, RtspResponse& resp);
  void on_get_parameter(const RtspMessage& m, RtspResponse& resp);
  void on_set_parameter(const RtspMessage& m, RtspResponse& resp);
  void start_events();
  void stop_events();
  void stop_streams(int type);   // -1: all
  bool has_audio_stream() const;

  Receiver& r_;
  int fd_;
  std::string peer_, peerIp_, localIp_;
  uint32_t id_;
  RtspParser parser_;
  bool encrypted_ = false;
  FrameEncryptor enc_;
  FrameDecryptor dec_;
  std::unique_ptr<PairSetup> ps_;
  std::unique_ptr<PairVerify> pv_;
  uint8_t K_[64];
  bool haveK_ = false;
  bool session_ = false, remoteOnly_ = false;
  std::vector<std::unique_ptr<Stream>> streams_;
  int64_t nextStreamId_ = 1;
  int eventListen_ = -1, eventPort_ = 0;
  std::thread eventTh_;
  std::atomic<bool> eventStop_{false};
  std::atomic<bool> kicked_{false};
  int64_t lastReqNs_ = 0;
  uint32_t requests_ = 0, feedbacks_ = 0;
};

void Connection::run() {
  Platform& P = r_.plat_;
  ap_log(P, "[airplay] #%u connection from %s", (unsigned)id_, peer_.c_str());
  lastReqNs_ = P.now_ns();
  std::vector<uint8_t> buf(4096), plain;
  bool closeNow = false;
  while (r_.running_ && !kicked_ && !closeNow) {
    int w = wait_readable(fd_, 1000);
    if (w < 0) break;
    if (w == 0) {
      if (has_audio_stream() && P.now_ns() - lastReqNs_ > (int64_t)r_.cfg_.sessionTimeoutSec * 1000 * kMs) {
        ap_log(P, "[airplay] #%u no request for %d s: ending the session", (unsigned)id_, r_.cfg_.sessionTimeoutSec);
        break;
      }
      continue;
    }
    ssize_t k = recv(fd_, buf.data(), buf.size(), 0);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) break;
    bool ok;
    if (encrypted_) {
      plain.clear();
      if (!dec_.feed(buf.data(), (size_t)k, plain)) {
        ap_log(P, "[airplay] #%u bad encrypted frame, closing", (unsigned)id_);
        break;
      }
      ok = parser_.feed(plain.data(), plain.size());
    } else {
      ok = parser_.feed(buf.data(), (size_t)k);
    }
    if (!ok) {
      ap_log(P, "[airplay] #%u malformed request, closing", (unsigned)id_);
      break;
    }
    RtspMessage m;
    while (!closeNow && parser_.next(m)) {
      lastReqNs_ = P.now_ns();
      if (!handle(m)) closeNow = true;
    }
  }
  cleanup();
  ap_log(P, "[airplay] #%u closed (%u requests)", (unsigned)id_, (unsigned)requests_);
  done_ = true;
}

void Connection::cleanup() {
  stop_streams(-1);
  stop_events();
  r_.release_audio(this);
}

void Connection::send(const RtspMessage& m, const RtspResponse& resp) {
  std::vector<uint8_t> raw = resp.serialize(m.header_or("CSeq", "0"));
  if (encrypted_) {
    std::vector<uint8_t> out;
    enc_.encrypt(raw.data(), raw.size(), out);
    send_all(fd_, out.data(), out.size());
  } else {
    send_all(fd_, raw.data(), raw.size());
  }
}

bool Connection::parse_body(const RtspMessage& m, Plist& out) {
  if (m.body.empty()) { out = Plist::dict(); return true; }
  return bplist_parse(m.body.data(), m.body.size(), out);
}

bool Connection::handle(const RtspMessage& m) {
  Platform& P = r_.plat_;
  requests_++;
  const std::string& method = m.method;
  const std::string& uri = m.uri;
  bool quiet = ends_with(uri, "/feedback");
  if (quiet) {
    if (feedbacks_++ == 0) ap_log(P, "[airplay] #%u POST /feedback (keep-alive; not logged again)", (unsigned)id_);
  } else {
    ap_log(P, "[airplay] #%u %s %s%s (%u bytes)", (unsigned)id_, method.c_str(), uri.c_str(), encrypted_ ? "" : " [plain]",
           (unsigned)m.contentLength);
  }
  RtspResponse resp;
  bool keep = true, encryptAfter = false;
  if (m.bodyDropped) {
    // Over the body limit (e.g. big artwork): read and discarded; tell the sender it is fine where we ignore it.
    resp.status = method == "SET_PARAMETER" ? 200 : 400;
  } else if (method == "OPTIONS") {
    resp.add("Public", "ANNOUNCE, SETUP, RECORD, PAUSE, FLUSH, FLUSHBUFFERED, TEARDOWN, OPTIONS, POST, GET, PUT");
  } else if (method == "GET" && ends_with(uri, "/info")) {
    on_info(m, resp);
  } else if (method == "POST" && ends_with(uri, "/pair-setup")) {
    keep = on_pair_setup(m, resp, encryptAfter);
  } else if (method == "POST" && ends_with(uri, "/pair-verify")) {
    on_pair_verify(m, resp);
  } else if (!encrypted_) {
    resp.status = 470;   // everything else needs the encrypted session (SPEC 2.2)
  } else if (method == "POST" && ends_with(uri, "/fp-setup")) {
    on_fp_setup(m, resp);
  } else if (method == "SETUP") {
    on_setup(m, resp);
  } else if (method == "RECORD") {
    // Marks the session active; playback itself is driven by anchors (buffered) or announces (realtime).
  } else if (method == "SETRATEANCHORTIME") {
    on_anchor(m, resp);
  } else if (method == "FLUSHBUFFERED") {
    on_flush_buffered(m, resp);
  } else if (method == "FLUSH") {
    on_flush(m, resp);
  } else if (method == "TEARDOWN") {
    on_teardown(m, resp);
  } else if (method == "SETPEERS" || method == "SETPEERSX") {
    Plist peers;
    if (parse_body(m, peers)) ap_log(P, "[airplay] #%u %u PTP peers", (unsigned)id_, (unsigned)peers.size());
    // We follow whichever clock the anchors name and keep every clock we hear (QUESTIONS.md Q9).
  } else if (method == "GET_PARAMETER") {
    on_get_parameter(m, resp);
  } else if (method == "SET_PARAMETER") {
    on_set_parameter(m, resp);
  } else if (method == "PAUSE") {
    r_.with_player(this, [](Player& p) { p.set_rate(false); });
  } else if (method == "POST" && (ends_with(uri, "/feedback") || ends_with(uri, "/command") || ends_with(uri, "/audioMode"))) {
    // keep-alive, now-playing commands, audio mode: 200 with no body
  } else {
    resp.status = 501;   // pair-add/list/remove, configure, anything unknown (SPEC 2.8)
  }
  if (resp.status != 200 && !quiet) ap_log(P, "[airplay] #%u -> %d", (unsigned)id_, resp.status);
  send(m, resp);
  if (encryptAfter) {
    // SPEC 3.3: the M4 reply went out in plaintext; everything from now on is encrypted with the Control keys.
    ChannelKeys keys;
    derive_channel_keys(K_, ChannelKind::Control, keys, true);
    enc_.set_key(keys.encrypt);
    dec_.set_key(keys.decrypt);
    encrypted_ = true;
    ap_log(P, "[airplay] #%u paired (transient), channel encrypted", (unsigned)id_);
  }
  return keep;
}

void Connection::on_info(const RtspMessage& m, RtspResponse& resp) {
  if (!m.body.empty()) {   // SPEC 2.4: only {qualifier: ["txtAirPlay"]} is understood
    Plist q;
    bool ok = bplist_parse(m.body.data(), m.body.size(), q) && q.is(Plist::Dict) && q.get("qualifier").is(Plist::Array);
    if (ok) {
      ok = false;
      const Plist& a = q.get("qualifier");
      for (size_t i = 0; i < a.size(); i++)
        if (a.at(i).is(Plist::String) && a.at(i).str() == "txtAirPlay") ok = true;
    }
    if (!ok) { resp.status = 400; return; }
  }
  resp.set_body(bplist_write(info_plist(r_.info_, r_.volumeDb_, peer_)), kBplistType);
}

bool Connection::on_pair_setup(const RtspMessage& m, RtspResponse& resp, bool& encryptAfter) {
  std::vector<Tlv8Item> items;
  if (!tlv8_parse(m.body.data(), m.body.size(), items)) { resp.status = 400; return true; }
  int64_t state = tlv8_int(items, kTlvState);
  if (state == 1)
    ap_log(r_.plat_, "[airplay] #%u pair-setup M1: method %lld, flags 0x%llx", (unsigned)id_,
           (long long)tlv8_int(items, kTlvMethod), (unsigned long long)tlv8_int(items, kTlvFlags));
  if (state == 1 || !ps_) ps_.reset(new PairSetup());   // M1 restarts a pairing in progress (SPEC 3.3)
  std::vector<uint8_t> reply;
  PairSetup::Result res = ps_->handle(m.body.data(), m.body.size(), reply);
  resp.set_body(reply, "application/octet-stream");
  if (res == PairSetup::kFailed) {
    ap_log(r_.plat_, "[airplay] #%u pair-setup failed (state %d)", (unsigned)id_, (int)state);
    ps_.reset();
    return state != 3;   // a wrong proof at M3: send M4 with the error, then close (SPEC 3.3)
  }
  if (res == PairSetup::kDone) {
    memcpy(K_, ps_->session_key(), 64);
    haveK_ = true;
    ps_.reset();
    encryptAfter = true;
  }
  return true;
}

void Connection::on_pair_verify(const RtspMessage& m, RtspResponse& resp) {
  std::vector<Tlv8Item> items;
  if (!tlv8_parse(m.body.data(), m.body.size(), items)) { resp.status = 400; return; }
  if (tlv8_int(items, kTlvState) == 1 || !pv_) pv_.reset(new PairVerify(r_.id_));
  std::vector<uint8_t> reply;
  PairVerify::Result res = pv_->handle(m.body.data(), m.body.size(), reply);
  resp.set_body(reply, "application/octet-stream");
  // SPEC 3.5: no encryption switch after pair-verify; transient pair-setup follows.
  if (res != PairVerify::kContinue) pv_.reset();
}

void Connection::on_fp_setup(const RtspMessage& m, RtspResponse& resp) {
  const std::vector<uint8_t>& b = m.body;
  if (b.size() < 16 || memcmp(b.data(), "FPLY", 4) != 0) { resp.status = 400; return; }
  if (b[6] == 1 && b.size() == 16) {
    // FAIRPLAY HOOK (SPEC 2.6, QUESTIONS.md Q2): the 142-byte replies are fixed tables we do not ship.
    uint8_t out[142];
    if (r_.cfg_.fpSetupReply1 && b[14] <= 3 && r_.cfg_.fpSetupReply1(b[14], out)) {
      resp.set_body(std::vector<uint8_t>(out, out + 142), "application/octet-stream");
    } else {
      ap_log(r_.plat_, "[airplay] /fp-setup message 1: FairPlay tables not included (see docs/airplay2/QUESTIONS.md)");
      resp.status = 501;
    }
    return;
  }
  if (b[6] == 3 && b.size() >= 32) {   // message 2: fixed header + the last 20 bytes of the request
    static const uint8_t hdr[12] = {0x46, 0x50, 0x4c, 0x59, 0x03, 0x01, 0x04, 0x00, 0x00, 0x00, 0x00, 0x14};
    std::vector<uint8_t> out(hdr, hdr + 12);
    out.insert(out.end(), b.end() - 20, b.end());
    resp.set_body(out, "application/octet-stream");
    return;
  }
  resp.status = 400;
}

void Connection::on_setup(const RtspMessage& m, RtspResponse& resp) {
  Plist req;
  if (!parse_body(m, req) || !req.is(Plist::Dict)) { resp.status = 400; return; }
  if (req.has("streams")) on_setup_streams(req, resp);
  else on_setup_session(req, resp);
}

void Connection::on_setup_session(const Plist& req, RtspResponse& resp) {
  Platform& P = r_.plat_;
  std::string timing = req.get("timingProtocol").str();
  remoteOnly_ = req.get("isRemoteControlOnly").as_bool(false);
  ap_log(P, "[airplay] #%u session: %s (%s %s %s), timing %s%s", (unsigned)id_, req.get("name").str().c_str(),
         req.get("model").str().c_str(), req.get("osName").str().c_str(), req.get("osVersion").str().c_str(),
         timing.empty() ? "?" : timing.c_str(), remoteOnly_ ? ", remote control only" : "");
  if (timing == "NTP") ap_log(P, "[airplay] sender asked for NTP timing; we only do PTP (SPEC 5.6)");
  session_ = true;
  if (eventPort_ == 0) start_events();
  if (eventPort_ == 0) { resp.status = 500; return; }
  if (!remoteOnly_) r_.take_audio(this);
  Plist out = Plist::dict();
  out.set("eventPort", Plist::integer(eventPort_));
  out.set("timingPort", Plist::integer(0));
  if (timing != "NTP" && timing != "None") {
    Plist tpi = Plist::dict(), addrs = Plist::array();
    std::vector<std::string> mine = P.local_addresses();
    if (mine.empty() && !localIp_.empty()) mine.push_back(localIp_);
    for (auto& a : mine) addrs.push(Plist::string(a));
    tpi.set("Addresses", addrs);
    tpi.set("ID", Plist::string(mine.empty() ? "" : mine[0]));
    out.set("timingPeerInfo", tpi);
  }
  resp.set_body(bplist_write(out), kBplistType);
}

void Connection::on_setup_streams(const Plist& req, RtspResponse& resp) {
  Platform& P = r_.plat_;
  const Plist& list = req.get("streams");
  if (!list.is(Plist::Array) || list.size() == 0) { resp.status = 400; return; }
  Plist outList = Plist::array();
  for (size_t i = 0; i < list.size(); i++) {
    const Plist& s = list.at(i);
    int type = (int)s.get("type").as_int(-1);
    Plist o = Plist::dict();
    o.set("type", Plist::integer(type));
    const std::string& shk = s.get("shk").str();
    int spf = (int)s.get("spf").as_int(0);
    uint64_t af = s.get("audioFormat").as_uint(0);
    ap_log(P, "[airplay] #%u stream setup: type %d, audioFormat 0x%llx, spf %d, sr %d, ct %d, id %lld", (unsigned)id_,
           type, (unsigned long long)af, spf, (int)s.get("sr").as_int(0), (int)s.get("ct").as_int(0),
           (long long)s.get("streamConnectionID").as_int(0));
    std::unique_ptr<Stream> st;
    if (type == 103) {
      if (shk.size() != 32) { resp.status = 400; return; }
      stop_streams(103);
      r_.take_audio(this);
      // Buffered streams: the format comes with every packet (SSRC); spf only matters for ALAC (SPEC 4.3.4).
      r_.with_player(this, [&](Player& p) { p.begin_stream(StreamKind::Buffered, nullptr, spf > 0 ? spf : 352, r_.cfg_.bufferedBytes); });
      BufferedStream* b = new BufferedStream(r_, this, (const uint8_t*)shk.data());
      st.reset(b);
      int port = b->open();
      if (port <= 0) { resp.status = 500; return; }
      o.set("dataPort", Plist::integer(port));
      o.set("controlPort", Plist::integer(0));
      o.set("audioBufferSize", Plist::integer((int64_t)r_.cfg_.bufferedBytes));
    } else if (type == 96 && r_.cfg_.realtime) {
      const AudioFormat* fmt = format_from_mask(af ? af : 0x40000);
      if (shk.size() != 32 || !fmt) { resp.status = 400; return; }
      stop_streams(96);
      r_.take_audio(this);
      r_.with_player(this, [&](Player& p) {
        p.begin_stream(StreamKind::Realtime, fmt, spf > 0 ? spf : fmt->framesPerPacket, r_.cfg_.realtimeBytes);
        p.set_rate(true);   // realtime plays as soon as packets and a time announce are there
      });
      RealtimeStream* rt = new RealtimeStream(r_, this, (const uint8_t*)shk.data(), peerIp_, (int)s.get("controlPort").as_int(0));
      st.reset(rt);
      int dataPort = 0, controlPort = 0;
      if (!rt->open(dataPort, controlPort)) { resp.status = 500; return; }
      o.set("dataPort", Plist::integer(dataPort));
      o.set("controlPort", Plist::integer(controlPort));
    } else if (type == 130) {
      ap_log(P, "[airplay] #%u remote-control data stream (type 130) requested; accepting and discarding", (unsigned)id_);
      stop_streams(130);
      SinkStream* sk = new SinkStream(r_, this);
      st.reset(sk);
      int port = sk->open();
      if (port <= 0) { resp.status = 500; return; }
      o.set("dataPort", Plist::integer(port));
    } else {
      ap_log(P, "[airplay] #%u stream type %d not supported", (unsigned)id_, type);
      resp.status = 400;
      return;
    }
    // streamID (SPEC 2.5.5): echo the sender's; with supportsDynamicStreamID and none given, assign one
    // (QUESTIONS.md Q6).
    if (s.has("streamID")) st->streamId = s.get("streamID").as_int(0);
    else if (s.get("supportsDynamicStreamID").as_bool(false)) st->streamId = nextStreamId_++;
    if (st->streamId >= 0) o.set("streamID", Plist::integer(st->streamId));
    streams_.push_back(std::move(st));
    outList.push(o);
  }
  Plist out = Plist::dict();
  out.set("streams", outList);
  resp.set_body(bplist_write(out), kBplistType);
}

bool Connection::has_audio_stream() const {
  for (auto& s : streams_) if (s->type() == 96 || s->type() == 103) return true;
  return false;
}

void Connection::stop_streams(int type) {
  bool audio = false;
  for (auto it = streams_.begin(); it != streams_.end();) {
    if (type < 0 || (*it)->type() == type) {
      if ((*it)->type() != 130) audio = true;
      (*it)->stop();
      it = streams_.erase(it);
    } else ++it;
  }
  if (audio) r_.with_player(this, [](Player& p) { p.end_stream(); });
}

void Connection::on_teardown(const RtspMessage& m, RtspResponse& resp) {
  Plist req;
  if (!parse_body(m, req)) req = Plist::dict();
  const Plist& list = req.get("streams");
  if (list.is(Plist::Array) && list.size() > 0) {
    for (size_t i = 0; i < list.size(); i++) {
      int type = (int)list.at(i).get("type").as_int(-1);
      if (type >= 0) stop_streams(type);
    }
    return;
  }
  // The whole session ends (SPEC 2.8); the sender closes the connection.
  stop_streams(-1);
  stop_events();
  r_.release_audio(this);
  session_ = false;
}

void Connection::on_anchor(const RtspMessage& m, RtspResponse& resp) {
  Plist req;
  if (!parse_body(m, req) || !req.is(Plist::Dict)) { resp.status = 400; return; }
  bool play = (req.get("rate").as_int(0) & 1) != 0;
  bool hasTime = req.has("networkTimeSecs") && req.has("rtpTime");
  Anchor a;
  if (hasTime) {
    uint64_t secs = req.get("networkTimeSecs").as_uint();
    uint64_t frac = req.get("networkTimeFrac").as_uint();
    // ns = (frac * 1e9) >> 64, computed as ((frac >> 32) * 1e9) >> 32 (no 128-bit ints on the ESP32 toolchain;
    // the error is below 1 ns).
    int64_t ns = (int64_t)(((frac >> 32) * 1000000000ull) >> 32);
    a.valid = true;
    a.rtp = (uint32_t)req.get("rtpTime").as_uint();
    a.masterNs = (int64_t)secs * 1000000000LL + ns;
    a.clockId = req.get("networkTimeTimelineID").as_uint();
    ap_log(r_.plat_, "[airplay] #%u anchor: rtp %u at %llu.%09lld on clock %016llx, rate %d", (unsigned)id_,
           (unsigned)a.rtp, (unsigned long long)secs, (long long)ns, (unsigned long long)a.clockId, play ? 1 : 0);
  }
  r_.with_player(this, [&](Player& p) {
    if (hasTime) p.set_anchor(a);
    p.set_rate(play);
  });
}

void Connection::on_flush_buffered(const RtspMessage& m, RtspResponse& resp) {
  Plist req;
  if (!parse_body(m, req) || !req.is(Plist::Dict)) { resp.status = 400; return; }
  bool deferred = req.has("flushFromSeq");
  uint32_t from = (uint32_t)req.get("flushFromSeq").as_uint() & 0x7FFFFF;
  uint32_t until = (uint32_t)req.get("flushUntilSeq").as_uint() & 0x7FFFFF;
  ap_log(r_.plat_, "[airplay] #%u flush %s until seq %u%s", (unsigned)id_, deferred ? "deferred" : "now", (unsigned)until,
         deferred ? (" from " + std::to_string(from)).c_str() : "");
  r_.with_player(this, [&](Player& p) { p.flush_buffered(deferred, from, until); });
}

void Connection::on_flush(const RtspMessage& m, RtspResponse& resp) {
  const std::string* info = m.header("RTP-Info");
  long seq = -1;
  if (info) {
    size_t at = info->find("seq=");
    if (at != std::string::npos) seq = strtol(info->c_str() + at + 4, nullptr, 10);
  }
  r_.with_player(this, [&](Player& p) {
    if (seq >= 0) p.flush_realtime((uint32_t)seq & 0xFFFF);
    else p.flush_buffered(false, 0, 0);   // no RTP-Info: drop everything
  });
}

void Connection::on_get_parameter(const RtspMessage& m, RtspResponse& resp) {
  std::string body(m.body.begin(), m.body.end());
  if (body.find("volume") != std::string::npos) {
    char b[48];
    snprintf(b, sizeof b, "volume: %.6f\r\n", (double)r_.volumeDb_);
    resp.set_text(b, "text/parameters");
  }
}

void Connection::on_set_parameter(const RtspMessage& m, RtspResponse& resp) {
  std::string ct = lower(m.header_or("Content-Type"));
  if (ct.find("text/parameters") == std::string::npos) return;   // artwork, DMAP metadata: ignored (SPEC 7.2)
  std::string body(m.body.begin(), m.body.end());
  size_t pos = 0;
  while (pos < body.size()) {
    size_t eol = body.find('\n', pos);
    if (eol == std::string::npos) eol = body.size();
    std::string line = body.substr(pos, eol - pos);
    pos = eol + 1;
    size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string name = lower(trim(line.substr(0, colon))), value = trim(line.substr(colon + 1));
    if (name == "volume") {
      char* end = nullptr;
      double db = strtod(value.c_str(), &end);
      if (end != value.c_str()) r_.set_volume(db);
    }
  }
}

void Connection::start_events() {
  eventListen_ = listen_tcp(0, r_.plat_.dual_stack(), 1);
  if (eventListen_ < 0) { ap_log(r_.plat_, "[airplay] no socket for the event port"); return; }
  eventPort_ = socket_port(eventListen_);
  eventStop_ = false;
  bool haveK = haveK_;
  ChannelKeys keys;
  if (haveK) derive_channel_keys(K_, ChannelKind::Events, keys, true);
  r_.plat_.before_thread(ThreadRole::Event, "ap_event");
  eventTh_ = std::thread([this, haveK, keys] {
    // Accept the sender's connection, then keep it open and read (and discard) what arrives (SPEC 2.5.3).
    int waited = 0, fd = -1;
    while (!eventStop_ && waited < 60000) {
      int w = wait_readable(eventListen_, 200);
      if (w < 0) break;
      if (w == 0) { waited += 200; continue; }
      fd = accept_one(eventListen_, nullptr);
      break;
    }
    close_socket(eventListen_);
    if (fd < 0) return;
    ap_log(r_.plat_, "[airplay] #%u event channel connected", (unsigned)id_);
    FrameDecryptor dec;
    if (haveK) dec.set_key(keys.decrypt);
    std::vector<uint8_t> buf(1024), plain;
    while (!eventStop_) {
      int w = wait_readable(fd, 200);
      if (w < 0) break;
      if (w == 0) continue;
      ssize_t k = recv(fd, buf.data(), buf.size(), 0);
      if (k <= 0) break;
      plain.clear();
      if (haveK && !dec.feed(buf.data(), (size_t)k, plain)) break;
    }
    close_socket(fd);
  });
}

void Connection::stop_events() {
  eventStop_ = true;   // the thread polls this every 200 ms and closes its socket itself
  if (eventTh_.joinable()) eventTh_.join();
  close_socket(eventListen_);
  eventPort_ = 0;
}

// ======================================================================================================
// Receiver
// ======================================================================================================
Receiver::Receiver(Platform& plat, const ReceiverConfig& cfg) : plat_(plat), cfg_(cfg), player_(plat, ptpf_, 48000) {}
Receiver::~Receiver() { stop(); }

void Receiver::load_identity() {
  std::vector<uint8_t> b;
  if (!plat_.load("id", b) || b.size() != 64) {   // seed(32) || pi(16) || psi(16), made once
    b.resize(64);
    plat_.random(b.data(), b.size());
    plat_.save("id", b.data(), b.size());
  }
  ed25519_from_seed(b.data(), id_.edPublic, id_.edSecret);
  std::string devid = cfg_.deviceId;
  if (devid.empty()) {
    std::vector<uint8_t> m;
    if (!plat_.load("devid", m) || m.size() != 6) {
      m.resize(6);
      plat_.random(m.data(), 6);
      m[0] = (uint8_t)((m[0] & 0xFC) | 0x02);   // locally administered, unicast
      plat_.save("devid", m.data(), 6);
    }
    char s[18];
    snprintf(s, sizeof s, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    devid = s;
  }
  id_.deviceId = devid;
  info_.name = cfg_.name;
  info_.deviceId = devid;
  info_.model = cfg_.model;
  info_.pi = uuid_from_bytes(b.data() + 32);
  info_.psi = uuid_from_bytes(b.data() + 48);
  memcpy(info_.pk, id_.edPublic, 32);
  info_.features = cfg_.features;
  info_.outputLatencyMicros = cfg_.outputLatencyMicros;
  info_.realtime = cfg_.realtime;
  std::vector<uint8_t> v;
  if (plat_.load("vol", v) && !v.empty() && v.size() < 16) {
    std::string s(v.begin(), v.end());
    double db = atof(s.c_str());
    if (db == -144.0 || (db >= -30.0 && db <= 0.0)) volumeDb_ = db;
  }
}

bool Receiver::start() {
  if (running_) return true;
  crypto_init();
  load_identity();
  bool dual = plat_.dual_stack();
  listenFd_ = listen_tcp(cfg_.controlPort, dual, 4);
  if (listenFd_ < 0) {
    ap_log(plat_, "[airplay] port %d busy, using a free port", cfg_.controlPort);
    listenFd_ = listen_tcp(0, dual, 4);
  }
  if (listenFd_ < 0) { ap_log(plat_, "[airplay] cannot listen"); return false; }
  port_ = socket_port(listenFd_);
  player_.set_volume_db(volumeDb_);
  player_.start();
  running_ = true;
  if (cfg_.ptp) {
    ptpFd_[0] = udp_bind(cfg_.ptpEventPort, false, true);
    ptpFd_[1] = udp_bind(cfg_.ptpGeneralPort, false, true);
    if (ptpFd_[0] < 0 || ptpFd_[1] < 0) {
      ap_log(plat_, "[airplay] cannot bind PTP ports %d/%d: playing without sync to other speakers", cfg_.ptpEventPort,
             cfg_.ptpGeneralPort);
      close_socket(ptpFd_[0]);
      close_socket(ptpFd_[1]);
    } else {
      // SPEC 5.3: Syncs may come unicast or to 224.0.1.129; join the group regardless.
      join_multicast_v4(ptpFd_[0], "224.0.1.129");
      join_multicast_v4(ptpFd_[1], "224.0.1.129");
      plat_.before_thread(ThreadRole::Ptp, "ap_ptp");
      ptpThread_ = std::thread([this] { ptp_loop(); });
    }
  }
  plat_.before_thread(ThreadRole::Control, "ap_accept");
  acceptThread_ = std::thread([this] { accept_loop(); });
  bool ok = plat_.mdns_publish(info_.name, raop_instance_name(info_), port_, airplay_txt(info_), raop_txt(info_));
  ap_log(plat_, "[airplay] \"%s\" (%s, %s) on port %d%s", info_.name.c_str(), info_.deviceId.c_str(), info_.model.c_str(),
         port_, ok ? "" : ", mDNS announcement FAILED");
  return true;
}

void Receiver::stop() {
  if (!running_.exchange(false)) return;
  plat_.mdns_stop();
  if (acceptThread_.joinable()) acceptThread_.join();
  std::list<std::shared_ptr<Connection>> conns;
  {
    std::lock_guard<std::mutex> l(mu_);
    conns = conns_;
  }
  for (auto& c : conns) c->kick();
  for (auto& c : conns) {
    if (c->th_.joinable()) c->th_.join();
    int fd = c->fd();
    close_socket(fd);
  }
  {
    std::lock_guard<std::mutex> l(mu_);
    conns_.clear();
    owner_ = nullptr;
  }
  if (ptpThread_.joinable()) ptpThread_.join();
  close_socket(ptpFd_[0]);
  close_socket(ptpFd_[1]);
  close_socket(listenFd_);
  player_.stop();
  if (volumeDirty_) {
    std::string s = std::to_string((double)volumeDb_);
    plat_.save("vol", (const uint8_t*)s.data(), s.size());
    volumeDirty_ = false;
  }
}

void Receiver::accept_loop() {
  while (running_) {
    housekeeping();
    int w = wait_readable(listenFd_, 500);
    if (w <= 0) continue;
    std::string peer;
    int fd = accept_one(listenFd_, &peer);
    if (fd < 0) continue;
    size_t live = 0;
    {
      std::lock_guard<std::mutex> l(mu_);
      for (auto& c : conns_) if (!c->done_) live++;
    }
    if ((int)live >= cfg_.maxConnections) {
      ap_log(plat_, "[airplay] too many connections, refusing %s", peer.c_str());
      close_socket(fd);
      continue;
    }
    auto c = std::make_shared<Connection>(*this, fd, peer, ++connCounter_);
    {
      std::lock_guard<std::mutex> l(mu_);
      conns_.push_back(c);
    }
    plat_.before_thread(ThreadRole::Control, "ap_rtsp");
    c->th_ = std::thread([c] { c->run(); });
  }
}

void Receiver::housekeeping() {
  int64_t now = plat_.now_ns();
  // reap finished connections (their threads have ended; join and close here)
  std::vector<std::shared_ptr<Connection>> dead;
  {
    std::lock_guard<std::mutex> l(mu_);
    for (auto it = conns_.begin(); it != conns_.end();) {
      if ((*it)->done_) { dead.push_back(*it); it = conns_.erase(it); } else ++it;
    }
  }
  for (auto& c : dead) {
    if (c->th_.joinable()) c->th_.join();
    int fd = c->fd();
    close_socket(fd);
  }
  // persist the AirPlay volume once the slider has rested for 2 s (SPEC 7.1; spares the flash)
  if (volumeDirty_ && now - volumeChangedNs_ > 2000 * kMs) {
    volumeDirty_ = false;
    char s[16];
    snprintf(s, sizeof s, "%.2f", (double)volumeDb_);
    plat_.save("vol", (const uint8_t*)s, strlen(s));
  }
  if (player_.active() && now - lastStatsNs_ > 10000 * kMs) {
    lastStatsNs_ = now;
    PlayerStats s = player_.stats();
    ap_log(plat_, "[airplay] playing: %u packets, %u decoded, %u late, %u errors, underrun %u frames, %u re-seeks, "
                  "error %.2f ms, drift %.1f ppm, %s, ssrc 0x%08x, %u KB buffered",
           s.packets, s.decoded, s.lateDrops, s.decodeErrors, s.underrunFrames, s.reseeks, s.lastErrorMs, s.eps * 1e6,
           s.synced ? "PTP-synced" : "local clock", (unsigned)s.ssrc, (unsigned)(s.storeBytes / 1024));
  }
}

void Receiver::ptp_loop() {
  uint8_t buf[256];
  uint32_t count = 0;
  while (running_) {
    fd_set rs;
    FD_ZERO(&rs);
    FD_SET(ptpFd_[0], &rs);
    FD_SET(ptpFd_[1], &rs);
    int mx = ptpFd_[0] > ptpFd_[1] ? ptpFd_[0] : ptpFd_[1];
    struct timeval tv = {0, 500000};
    int n = select(mx + 1, &rs, nullptr, nullptr, &tv);
    if (n <= 0) continue;
    for (int i = 0; i < 2; i++) {
      if (!FD_ISSET(ptpFd_[i], &rs)) continue;
      ssize_t k = recv(ptpFd_[i], buf, sizeof buf, 0);
      int64_t rx = plat_.now_ns();   // SPEC 5.3: timestamp right after the datagram arrives
      if (k <= 0) continue;
      PtpMessage m;
      if (!ptp_parse(buf, (size_t)k, m)) continue;
      if (count++ == 0) ap_log(plat_, "[airplay] first PTP message (type %u) from clock %016llx", m.type,
                               (unsigned long long)m.clockId);
      ptpf_.on_message(m, rx);
    }
  }
}

void Receiver::take_audio(Connection* c) {
  std::shared_ptr<Connection> old;
  {
    std::lock_guard<std::mutex> l(mu_);
    if (owner_ == c) return;
    if (owner_)
      for (auto& x : conns_) if (x.get() == owner_) old = x;
    owner_ = c;
    player_.end_stream();
  }
  if (old) {   // SPEC 2.10: the newest sender takes over
    ap_log(plat_, "[airplay] %s takes over from %s", c->peer().c_str(), old->peer().c_str());
    old->kick();
  }
}

void Receiver::release_audio(Connection* c) {
  std::lock_guard<std::mutex> l(mu_);
  if (owner_ != c) return;
  owner_ = nullptr;
  player_.end_stream();
}

bool Receiver::owns_audio(Connection* c) {
  std::lock_guard<std::mutex> l(mu_);
  return owner_ == c;
}

void Receiver::set_volume(double db) {
  if (db > -144.0 + 1e-6 && db < -30.0) db = -30.0;
  if (db > 0.0) db = 0.0;
  if (db < -144.0) db = -144.0;
  volumeDb_ = db;
  player_.set_volume_db(db);
  volumeDirty_ = true;
  volumeChangedNs_ = plat_.now_ns();
  ap_log(plat_, "[airplay] volume %.1f dB", db);
}

std::string Receiver::status() {
  char b[400];
  std::string owner = "-";
  size_t conns;
  {
    std::lock_guard<std::mutex> l(mu_);
    if (owner_) owner = owner_->peer();
    conns = conns_.size();
  }
  PlayerStats s = player_.stats();
  std::vector<PtpFollower::Stats> clocks = ptpf_.stats(plat_.now_ns());
  snprintf(b, sizeof b,
           "AirPlay \"%s\" port %d, %u connection(s), sender %s, %s, volume %.1f dB, packets %u decoded %u late %u "
           "underrun %u re-seeks %u, error %.2f ms, drift %.1f ppm, %s, %u PTP clock(s)",
           info_.name.c_str(), port_, (unsigned)conns, owner.c_str(), player_.active() ? "playing" : "idle",
           (double)volumeDb_, s.packets, s.decoded, s.lateDrops, s.underrunFrames, s.reseeks, s.lastErrorMs, s.eps * 1e6,
           s.synced ? "PTP-synced" : "local clock", (unsigned)clocks.size());
  return b;
}

}  // namespace ap
#endif
