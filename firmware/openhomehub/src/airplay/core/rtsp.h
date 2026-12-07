// RTSP/1.0 request parsing and response building for the control (and event) connections (SPEC 2.1).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace ap {

struct RtspMessage {
  // Request: method, uri, protocol. Response (on the event channel): protocol, status, reason.
  std::string method, uri, protocol, reason;
  int status = 0;
  std::vector<std::pair<std::string, std::string>> headers;
  std::vector<uint8_t> body;
  bool bodyDropped = false;   // Content-Length was over the limit: the body was read and thrown away
  size_t contentLength = 0;

  const std::string* header(const char* name) const;   // case-insensitive
  std::string header_or(const char* name, const char* def = "") const { auto* h = header(name); return h ? *h : def; }
  bool is_response() const { return status != 0; }
};

class RtspParser {
 public:
  explicit RtspParser(size_t maxBody = 1 << 20) : maxBody_(maxBody) {}
  void set_max_body(size_t n) { maxBody_ = n; }
  // Feeds bytes. Returns false on a malformed head (the connection should be closed).
  bool feed(const uint8_t* data, size_t len);
  // Takes the next complete message, if any.
  bool next(RtspMessage& out);

 private:
  bool parse_head(const std::string& head, RtspMessage& m);
  size_t maxBody_;
  std::string head_;          // bytes of the current head until CRLFCRLF
  RtspMessage cur_;
  enum { kHead, kBody } state_ = kHead;
  size_t remaining_ = 0;
  std::vector<RtspMessage> ready_;
  bool bad_ = false;
};

struct RtspResponse {
  int status = 200;
  std::vector<std::pair<std::string, std::string>> headers;
  std::vector<uint8_t> body;
  void add(const char* name, const std::string& value) { headers.emplace_back(name, value); }
  void set_body(const std::vector<uint8_t>& b, const char* contentType) { body = b; add("Content-Type", contentType); }
  void set_text(const std::string& t, const char* contentType) { body.assign(t.begin(), t.end()); add("Content-Type", contentType); }
  // "RTSP/1.0 <status> <reason>", CSeq copied, Server, Content-Length.
  std::vector<uint8_t> serialize(const std::string& cseq) const;
};

const char* rtsp_reason(int status);
// Builds a request (used by the event channel and by the loopback test sender).
std::vector<uint8_t> rtsp_request(const std::string& method, const std::string& uri, int cseq,
                                  const std::vector<std::pair<std::string, std::string>>& headers,
                                  const std::vector<uint8_t>& body, const char* contentType);

}  // namespace ap
