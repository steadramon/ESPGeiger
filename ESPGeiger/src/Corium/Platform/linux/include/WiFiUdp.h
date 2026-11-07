/*
  WiFiUdp.h - WiFiUDP over the OS's datagram sockets, multicast join by the kernel

  Copyright (C) 2026 @steadramon

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/
#ifndef CORIUM_LINUX_WIFIUDP_H
#define CORIUM_LINUX_WIFIUDP_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <IPAddress.h>

// LinuxMain.cpp: from --bind
const char* lx_bind_addr();
void lx_watch(int fd);   // data on this fd ends the loop's wait
// set by IgmpRefresh::join() before begin()
inline IPAddress lx_joined;

class WiFiUDP {
public:
  ~WiFiUDP() { stop(); }

  uint8_t begin(uint16_t port) { return lx_joined.isSet() ? open(port, true, lx_joined) : open(port, false, IPAddress()); }
  uint8_t beginMulticast(IPAddress, IPAddress group, uint16_t port) { return open(port, true, group); }
  // ESP32 core's order: group, port, interface
  uint8_t beginMulticast(IPAddress group, uint16_t port, IPAddress = IPAddress()) { return open(port, true, group); }

  void stop() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    rxlen_ = rxpos_ = 0;
    txn_ = 0;
  }

  int parsePacket() {
    rxlen_ = rxpos_ = 0;
    if (fd_ < 0) return 0;
    sockaddr_in from = {};
    socklen_t fl = sizeof(from);
    ssize_t n = recvfrom(fd_, rx_, sizeof(rx_), 0, (sockaddr*)&from, &fl);
    if (n <= 0) return 0;
    rxlen_ = (size_t)n;
    memcpy(rip_, &from.sin_addr, 4);
    rport_ = ntohs(from.sin_port);
    return (int)n;
  }
  int available() { return (int)(rxlen_ - rxpos_); }
  int read() { return rxpos_ < rxlen_ ? rx_[rxpos_++] : -1; }
  int read(uint8_t* buf, size_t n) {
    size_t left = rxlen_ - rxpos_;
    if (n > left) n = left;
    memcpy(buf, rx_ + rxpos_, n);
    rxpos_ += n;
    return (int)n;
  }
  int read(char* buf, size_t n) { return read((uint8_t*)buf, n); }
  void flush() { rxpos_ = rxlen_; }
  IPAddress remoteIP() { return IPAddress(rip_[0], rip_[1], rip_[2], rip_[3]); }
  uint16_t remotePort() { return rport_; }

  int beginPacket(IPAddress ip, uint16_t port) {
    txn_ = 0;
    if (fd_ < 0) return 0;
    memset(&to_, 0, sizeof(to_));
    to_.sin_family = AF_INET;
    to_.sin_port = htons(port);
    uint8_t b[4] = {ip[0], ip[1], ip[2], ip[3]};
    memcpy(&to_.sin_addr, b, 4);
    open_ = true;
    return 1;
  }
  int beginPacketMulticast(IPAddress ip, uint16_t port, IPAddress, int ttl = 1) {
    if (fd_ >= 0) { unsigned char t = (unsigned char)ttl; setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_TTL, &t, sizeof(t)); }
    return beginPacket(ip, port);
  }
  size_t write(uint8_t c) { return write(&c, 1); }
  size_t write(const uint8_t* buf, size_t n) {
    if (!open_ || txn_ + n > sizeof(tx_)) return 0;   // one datagram, as the core's
    memcpy(tx_ + txn_, buf, n);
    txn_ += n;
    return n;
  }
  int endPacket() {
    if (!open_) return 0;
    open_ = false;
    ssize_t n = sendto(fd_, tx_, txn_, MSG_DONTWAIT, (sockaddr*)&to_, sizeof(to_));
    txn_ = 0;
    return n >= 0 ? 1 : 0;
  }

private:
  // group socket binds the group, joins on the --bind interface (0.0.0.0 = kernel picks)
  uint8_t open(uint16_t port, bool multicast, IPAddress group) {
    stop();
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    in_addr ifc = {};
    if (inet_pton(AF_INET, lx_bind_addr(), &ifc) != 1) {
      close(s);
      return 0;
    }
    if (multicast) {
      int one = 1;
      setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
      uint8_t g[4] = {group[0], group[1], group[2], group[3]};
      memcpy(&sa.sin_addr, g, 4);
    } else {
      sa.sin_addr = ifc;
    }
    if (bind(s, (sockaddr*)&sa, sizeof(sa)) < 0) {
      close(s);
      return 0;
    }
    if (multicast) {
      ip_mreq m = {};
      memcpy(&m.imr_multiaddr, &sa.sin_addr, 4);
      m.imr_interface = ifc;
      if (setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof(m)) < 0) {
        close(s);
        return 0;
      }
      setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &ifc, sizeof(ifc));
    }
    fd_ = s;
    lx_watch(s);   // a datagram ends the loop's wait
    return 1;
  }

  int fd_ = -1;
  uint8_t rx_[1500];
  uint8_t tx_[1472];   // an ethernet datagram, no fragments
  size_t rxlen_ = 0, rxpos_ = 0, txn_ = 0;
  uint8_t rip_[4] = {};
  uint16_t rport_ = 0;
  sockaddr_in to_ = {};
  bool open_ = false;
};

#endif
