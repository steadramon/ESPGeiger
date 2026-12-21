/*
  LinuxTcp.h - EGTcp on the OS's sockets, one epoll loop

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
#ifndef CORIUM_LINUX_TCP_H
#define CORIUM_LINUX_TCP_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

class EGTcpClient;
class EGTcpServer;
struct LinuxTcpImpl;

// backend behind egtcp_ops, one instance. cfg() before the first listen or connect
// owner's task only, except the getaddrinfo workers
class LinuxTcp {
  public:
    using Log = void (*)(void* user, const char* msg);   // one line, no newline

    struct Cfg {
      const char* bind = "127.0.0.1";   // where "any" listens
      uint16_t web_port = 0;            // port 80 listens here instead, 0 = as asked
      int backlog = 256;                // capped at somaxconn
      uint32_t max_conns = 1024;        // over it connect() gives E_MEM, accept waits
      uint32_t snd_buf = 32768;         // unacked write() takes, 65535 max (16 bit room)
      uint32_t rcv_win = 65536;         // unrecved bytes held, past it no reads
      uint32_t rx_seg = 16384;          // one recv, and the biggest piece rx_peek hands out
      uint32_t keepalive_s = 0;         // SO_KEEPALIVE idle and gap, 0 = app's own
      uint32_t accept_batch = 64;       // accepts per listener per pass
      uint32_t dns_threads = 2;         // max getaddrinfo workers
      uint32_t pause_min_ms = 10;       // accept out of fds or memory: rest, doubling to pause_max_ms
      uint32_t pause_max_ms = 1000;
      uint32_t ack_max_ms = 50;         // outq polled every 1 ms, doubling to this while idle
      bool (*lan_only)() = nullptr;     // asked at each accept: true = LAN peers only, null = anyone
    };

    // test only: each null member stays the real call
    struct Sys {
      void* user = nullptr;
      ssize_t (*send)(void* user, int fd, const void* b, size_t n, int flags) = nullptr;
      ssize_t (*recv)(void* user, int fd, void* b, size_t n, int flags) = nullptr;
      int (*accept)(void* user, int lfd) = nullptr;       // an fd or -1 with errno
      int (*outq)(void* user, int fd) = nullptr;          // bytes not yet acked by the peer, -1 = can't say
      // addr in network order, 0 = ok, -1 = errno
      int (*bind)(void* user, int fd, uint32_t addr, uint16_t port) = nullptr;
      // the peer of an accepted fd as 16 bytes (an IPv4 as ::ffff:a.b.c.d), false = unknown
      bool (*peer)(void* user, int fd, uint8_t* a) = nullptr;
    };

    struct Stats {
      uint64_t waits = 0;          // epoll_wait calls
      uint64_t accepts = 0;
      uint64_t accept_errs = 0;
      uint64_t accept_pauses = 0;  // a listener put to rest
      uint64_t refused = 0;        // a peer lan_only turned away
      uint64_t eagain_w = 0;       // a send the kernel would not take
      uint64_t short_w = 0;        // a send the kernel took part of
      uint64_t eintr = 0;
      uint64_t resets = 0;         // a peer's RST heard
      uint32_t conns = 0;          // open now
      uint32_t listeners = 0;
    };

    static LinuxTcp& get();

    void hooks(void* user, Log log) { _user = user; _log = log; }
    void source(const Sys& s) { _sys = s; }
    // closes all, config and counts back to defaults
    void reset();
    void cfg(const Cfg& c);
    const Cfg& cfg() const { return _cfg; }
    const Stats& stats() const;

    // waits up to wait_ms, less if something is due, 0 if work is queued; EGTcp::poll() runs the events
    // returns events served, 0 = timeout or only a watched fd woke it
    int pump(int wait_ms = 0);

    // fd the loop reads itself (tty, udp): new data ends the wait. Edge triggered
    void watch(int fd);
    // a watched fd woke a pump since the last call
    bool takeWatch();

    // for a test or a log
    int fd(const EGTcpClient* c) const;
    int fd(const EGTcpServer* s) const;

  private:
    LinuxTcp();
    LinuxTcp(const LinuxTcp&) = delete;
    LinuxTcp& operator=(const LinuxTcp&) = delete;

    void* _user = nullptr;
    Log _log = nullptr;
    Sys _sys;
    Cfg _cfg;
    LinuxTcpImpl* _impl;
    friend struct LinuxTcpImpl;
};

#endif
