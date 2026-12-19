#pragma once
// A connected, non-blocking UDP socket as the IAX2 transport. Works with BSD sockets, so the same class runs on the board
// (lwIP) and in the host tests.
#include "Iax2Client.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace iax {

class UdpTransport : public Transport {
 public:
  ~UdpTransport() { close(); }

  // Binds the local port (0 = any) and aims the socket at ip:port; datagrams from anywhere else are never delivered.
  bool open(uint32_t ipv4NetworkOrder, uint16_t port, uint16_t localPort = 0)
  {
    close();
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) return false;
    sockaddr_in local = {};
    local.sin_family = AF_INET;
    local.sin_port = htons(localPort);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(fd_, (sockaddr *)&local, sizeof(local)) != 0 && localPort != 0) {  // port busy: any port will do
      local.sin_port = 0;
      ::bind(fd_, (sockaddr *)&local, sizeof(local));
    }
    sockaddr_in peer = {};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(port);
    peer.sin_addr.s_addr = ipv4NetworkOrder;
    if (::connect(fd_, (sockaddr *)&peer, sizeof(peer)) != 0) {
      close();
      return false;
    }
    int fl = ::fcntl(fd_, F_GETFL, 0);
    ::fcntl(fd_, F_SETFL, fl | O_NONBLOCK);
    return true;
  }
  void close()
  {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }
  bool isOpen() const { return fd_ >= 0; }

  bool send(const uint8_t *p, size_t n) override { return fd_ >= 0 && ::send(fd_, p, n, 0) == (ssize_t)n; }
  int recv(uint8_t *p, size_t cap) override
  {
    if (fd_ < 0) return 0;
    ssize_t n = ::recv(fd_, p, cap, 0);
    return n < 0 ? 0 : (int)n;
  }

 private:
  int fd_ = -1;
};

}  // namespace iax
