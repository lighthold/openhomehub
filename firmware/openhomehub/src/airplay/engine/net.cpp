#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "net.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/time.h>

namespace ap {

static void reuse_port(int fd, bool on) {
#ifdef SO_REUSEPORT
  int v = 1;
  if (on) setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &v, sizeof v);
#endif
}

static int make_socket(int type, int port, bool dual, bool reuse = false) {
  int fd = -1;
  if (dual) {
    fd = socket(AF_INET6, type, 0);
    if (fd >= 0) {
      int off = 0, on = 1;
      setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off);
      setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
      reuse_port(fd, reuse);
      struct sockaddr_in6 a;
      memset(&a, 0, sizeof a);
      a.sin6_family = AF_INET6;
      a.sin6_addr = in6addr_any;
      a.sin6_port = htons((uint16_t)port);
      if (bind(fd, (struct sockaddr*)&a, sizeof a) == 0) return fd;
      close(fd);
      fd = -1;
    }
  }
  fd = socket(AF_INET, type, 0);
  if (fd < 0) return -1;
  int on = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  reuse_port(fd, reuse);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons((uint16_t)port);
  if (bind(fd, (struct sockaddr*)&a, sizeof a) != 0) { close(fd); return -1; }
  return fd;
}

int listen_tcp(int port, bool dual, int backlog) {
  int fd = make_socket(SOCK_STREAM, port, dual);
  if (fd < 0) return -1;
  if (listen(fd, backlog) != 0) { close(fd); return -1; }
  return fd;
}

int udp_bind(int port, bool dual, bool reusePort) { return make_socket(SOCK_DGRAM, port, dual, reusePort); }

int socket_port(int fd) {
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  if (getsockname(fd, (struct sockaddr*)&ss, &len) != 0) return -1;
  if (ss.ss_family == AF_INET) return ntohs(((struct sockaddr_in*)&ss)->sin_port);
  if (ss.ss_family == AF_INET6) return ntohs(((struct sockaddr_in6*)&ss)->sin6_port);
  return -1;
}

bool send_all(int fd, const uint8_t* d, size_t n) {
  while (n > 0) {
    ssize_t k = send(fd, d, n, 0);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) return false;
    d += k;
    n -= (size_t)k;
  }
  return true;
}

int wait_readable(int fd, int timeoutMs) {
  if (fd < 0) return -1;
  fd_set rs;
  FD_ZERO(&rs);
  FD_SET(fd, &rs);
  struct timeval tv;
  tv.tv_sec = timeoutMs / 1000;
  tv.tv_usec = (timeoutMs % 1000) * 1000;
  int r = select(fd + 1, &rs, nullptr, nullptr, &tv);
  if (r < 0 && errno == EINTR) return 0;
  return r < 0 ? -1 : (r > 0 ? 1 : 0);
}

int accept_one(int listenFd, std::string* peer) {
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int fd = accept(listenFd, (struct sockaddr*)&ss, &len);
  if (fd < 0) return -1;
  int on = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
  if (peer) *peer = sockaddr_string((struct sockaddr*)&ss, true);
  return fd;
}

void close_socket(int& fd) {
  if (fd >= 0) { shutdown(fd, SHUT_RDWR); close(fd); }
  fd = -1;
}
void shutdown_socket(int fd) { if (fd >= 0) shutdown(fd, SHUT_RDWR); }

std::string sockaddr_string(const struct sockaddr* sa, bool withPort) {
  char b[64] = {0};
  int port = 0;
  if (sa->sa_family == AF_INET) {
    const struct sockaddr_in* a = (const struct sockaddr_in*)sa;
    inet_ntop(AF_INET, &a->sin_addr, b, sizeof b);
    port = ntohs(a->sin_port);
  } else if (sa->sa_family == AF_INET6) {
    const struct sockaddr_in6* a = (const struct sockaddr_in6*)sa;
    const uint8_t* x = (const uint8_t*)&a->sin6_addr;
    static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    if (memcmp(x, mapped, 12) == 0) inet_ntop(AF_INET, x + 12, b, sizeof b);
    else inet_ntop(AF_INET6, &a->sin6_addr, b, sizeof b);
    port = ntohs(a->sin6_port);
  } else return "?";
  std::string s = b;
  if (withPort) {
    if (s.find(':') != std::string::npos) s = "[" + s + "]";
    s += ":" + std::to_string(port);
  }
  return s;
}

std::string peer_string(int fd, bool withPort) {
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  if (getpeername(fd, (struct sockaddr*)&ss, &len) != 0) return "";
  return sockaddr_string((struct sockaddr*)&ss, withPort);
}
std::string local_string(int fd) {
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  if (getsockname(fd, (struct sockaddr*)&ss, &len) != 0) return "";
  return sockaddr_string((struct sockaddr*)&ss, false);
}

bool make_sockaddr(const std::string& ip, int port, struct sockaddr_storage& out, socklen_t& len, bool dual) {
  memset(&out, 0, sizeof out);
  struct in_addr v4;
  if (inet_pton(AF_INET, ip.c_str(), &v4) == 1) {
    if (dual) {   // IPv4-mapped address for an AF_INET6 socket
      struct sockaddr_in6* a = (struct sockaddr_in6*)&out;
      a->sin6_family = AF_INET6;
      a->sin6_port = htons((uint16_t)port);
      uint8_t* x = (uint8_t*)&a->sin6_addr;
      x[10] = x[11] = 0xFF;
      memcpy(x + 12, &v4, 4);
      len = sizeof *a;
    } else {
      struct sockaddr_in* a = (struct sockaddr_in*)&out;
      a->sin_family = AF_INET;
      a->sin_port = htons((uint16_t)port);
      a->sin_addr = v4;
      len = sizeof *a;
    }
    return true;
  }
  struct sockaddr_in6* a = (struct sockaddr_in6*)&out;
  if (inet_pton(AF_INET6, ip.c_str(), &a->sin6_addr) == 1) {
    a->sin6_family = AF_INET6;
    a->sin6_port = htons((uint16_t)port);
    len = sizeof *a;
    return true;
  }
  return false;
}

bool join_multicast_v4(int fd, const char* group) {
  struct ip_mreq m;
  memset(&m, 0, sizeof m);
  if (inet_pton(AF_INET, group, &m.imr_multiaddr) != 1) return false;
  m.imr_interface.s_addr = htonl(INADDR_ANY);
  return setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) == 0;
}

}  // namespace ap
#endif
