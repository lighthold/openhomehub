#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "rtsp.h"
#include <string.h>
#include <stdlib.h>
#include <strings.h>

namespace ap {

static const size_t kMaxHead = 16 * 1024;
static const size_t kMaxMethod = 64;   // SPEC 2.1: method names up to at least 32 characters

const std::string* RtspMessage::header(const char* name) const {
  for (auto& h : headers) if (strcasecmp(h.first.c_str(), name) == 0) return &h.second;
  return nullptr;
}

static std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
  return s.substr(a, b - a);
}

bool RtspParser::parse_head(const std::string& head, RtspMessage& m) {
  m = RtspMessage();
  size_t lineEnd = head.find("\r\n");
  std::string first = head.substr(0, lineEnd);
  size_t s1 = first.find(' ');
  if (s1 == std::string::npos || s1 == 0) return false;
  size_t s2 = first.find(' ', s1 + 1);
  if (first.compare(0, 5, "RTSP/") == 0 || first.compare(0, 5, "HTTP/") == 0) {   // a response
    m.protocol = first.substr(0, s1);
    m.status = atoi(first.c_str() + s1 + 1);
    if (m.status <= 0) return false;
    m.reason = s2 == std::string::npos ? "" : first.substr(s2 + 1);
  } else {
    if (s2 == std::string::npos || s1 > kMaxMethod) return false;
    m.method = first.substr(0, s1);
    m.uri = first.substr(s1 + 1, s2 - s1 - 1);
    m.protocol = first.substr(s2 + 1);
    for (char c : m.method) if (c < 'A' || c > 'Z') { if (c != '_' && c != '-') return false; }
  }
  size_t pos = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
  while (pos < head.size()) {
    size_t e = head.find("\r\n", pos);
    if (e == std::string::npos) e = head.size();
    std::string line = head.substr(pos, e - pos);
    pos = e + 2;
    if (line.empty()) continue;
    size_t c = line.find(':');
    if (c == std::string::npos) return false;
    m.headers.emplace_back(trim(line.substr(0, c)), trim(line.substr(c + 1)));
  }
  const std::string* cl = m.header("Content-Length");
  m.contentLength = cl ? (size_t)strtoul(cl->c_str(), nullptr, 10) : 0;
  return true;
}

bool RtspParser::feed(const uint8_t* data, size_t len) {
  if (bad_) return false;
  size_t i = 0;
  while (i < len) {
    if (state_ == kHead) {
      // Append byte by byte until the blank line (heads are small; bodies take the fast path below).
      while (i < len) {
        head_ += (char)data[i++];
        size_t n = head_.size();
        if (n >= 4 && head_.compare(n - 4, 4, "\r\n\r\n") == 0) break;
        if (n == 2 && head_ == "\r\n") { head_.clear(); continue; }   // stray CRLF between messages
        if (n > kMaxHead) { bad_ = true; return false; }
      }
      size_t n = head_.size();
      if (n < 4 || head_.compare(n - 4, 4, "\r\n\r\n") != 0) return true;   // need more
      if (!parse_head(head_.substr(0, n - 4), cur_)) { bad_ = true; return false; }
      head_.clear();
      remaining_ = cur_.contentLength;
      cur_.bodyDropped = remaining_ > maxBody_;
      if (!cur_.bodyDropped) cur_.body.reserve(remaining_);
      if (remaining_ == 0) { ready_.push_back(std::move(cur_)); cur_ = RtspMessage(); continue; }
      state_ = kBody;
    }
    size_t n = len - i < remaining_ ? len - i : remaining_;
    if (!cur_.bodyDropped) cur_.body.insert(cur_.body.end(), data + i, data + i + n);
    i += n;
    remaining_ -= n;
    if (remaining_ == 0) { ready_.push_back(std::move(cur_)); cur_ = RtspMessage(); state_ = kHead; }
  }
  return true;
}

bool RtspParser::next(RtspMessage& out) {
  if (ready_.empty()) return false;
  out = std::move(ready_.front());
  ready_.erase(ready_.begin());
  return true;
}

const char* rtsp_reason(int status) {
  switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 451: return "Pairing Error";
    case 453: return "Not Enough Bandwidth";
    case 455: return "Method Not Valid in This State";
    case 470: return "Connection Authorization Required";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    default: return "Unknown";
  }
}

std::vector<uint8_t> RtspResponse::serialize(const std::string& cseq) const {
  std::string h = "RTSP/1.0 " + std::to_string(status) + " " + rtsp_reason(status) + "\r\n";
  if (!cseq.empty()) h += "CSeq: " + cseq + "\r\n";
  h += "Server: AirTunes/366.0\r\n";
  for (auto& kv : headers) h += kv.first + ": " + kv.second + "\r\n";
  h += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
  std::vector<uint8_t> out(h.begin(), h.end());
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::vector<uint8_t> rtsp_request(const std::string& method, const std::string& uri, int cseq,
                                  const std::vector<std::pair<std::string, std::string>>& headers,
                                  const std::vector<uint8_t>& body, const char* contentType) {
  std::string h = method + " " + uri + " RTSP/1.0\r\nCSeq: " + std::to_string(cseq) + "\r\n";
  for (auto& kv : headers) h += kv.first + ": " + kv.second + "\r\n";
  if (!body.empty() && contentType) h += std::string("Content-Type: ") + contentType + "\r\n";
  h += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
  std::vector<uint8_t> out(h.begin(), h.end());
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

}  // namespace ap
#endif
