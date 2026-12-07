// Small POSIX socket helpers shared by macOS and lwIP (ESP-IDF).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <sys/socket.h>

namespace ap {

int listen_tcp(int port, bool dualStack, int backlog = 2);   // port 0: any free port. -1 on error
// reusePort: share the port with another process (PTP 319/320 on a Mac that runs its own AirPlay receiver).
int udp_bind(int port, bool dualStack, bool reusePort = false);
int socket_port(int fd);
bool send_all(int fd, const uint8_t* d, size_t n);
// Waits up to timeoutMs for fd to be readable. 1 readable, 0 timeout, -1 error.
int wait_readable(int fd, int timeoutMs);
int accept_one(int listenFd, std::string* peer);
void close_socket(int& fd);
void shutdown_socket(int fd);
// "1.2.3.4" (IPv4-mapped IPv6 shown as IPv4); withPort adds ":port".
std::string sockaddr_string(const struct sockaddr* sa, bool withPort);
std::string peer_string(int fd, bool withPort);
std::string local_string(int fd);
// Resolves "1.2.3.4" (or an IPv6 literal) + port into storage; false on error.
bool make_sockaddr(const std::string& ip, int port, struct sockaddr_storage& out, socklen_t& len, bool forDualStackSocket);
bool join_multicast_v4(int fd, const char* group);

}  // namespace ap
