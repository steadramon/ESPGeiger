/*
  LinuxTcp.cpp - EGTcp on the OS's sockets: non-blocking, one epoll loop the app's loop calls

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
#ifdef CORIUM_LINUX

#include "LinuxTcp.h"
#include "LinuxLan.h"
#include "EGTcpPort.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/epoll.h>
#endif

#include <condition_variable>
#include <deque>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

// as EGTcpLwip: events are posted, EGTcp::poll() runs the callbacks
// app buffers counted here: snd_buf unacked, rcv_win unread
// levels not edges: switch off an interest that can't be served, else epoll spins

namespace {

uint64_t mono_ms() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

enum { P_IN = 1, P_OUT = 2, P_ERR = 4, P_HUP = 8, P_ET = 16 };   // P_ET: wake on new data only (epoll; poll() has no edges)
static const uint64_t WATCH_ID = ~0ULL;   // a fd the loop reads itself

#ifdef MSG_NOSIGNAL
#define TCP_SEND_FLAGS (MSG_DONTWAIT | MSG_NOSIGNAL)
#else
#define TCP_SEND_FLAGS MSG_DONTWAIT   // SO_NOSIGPIPE does it (prep)
#endif

// ERR and HUP come whatever is asked
#ifdef __linux__
class Poller {
  public:
    struct Ev { uint64_t id; int ev; };
    ~Poller() { if (_fd >= 0) ::close(_fd); }
    [[nodiscard]] bool open() { _fd = epoll_create1(EPOLL_CLOEXEC); return _fd >= 0; }
    bool add(int fd, uint64_t id, int want) { return ctl(EPOLL_CTL_ADD, fd, id, want); }
    bool mod(int fd, uint64_t id, int want) { return ctl(EPOLL_CTL_MOD, fd, id, want); }
    void del(int fd) { epoll_ctl(_fd, EPOLL_CTL_DEL, fd, nullptr); }
    void drop(int) {}   // close() takes it out
    int wait(Ev* out, int max, int ms) {
      epoll_event e[128];
      if (max > 128) max = 128;
      int n = epoll_wait(_fd, e, max, ms);
      if (n < 0) return 0;   // EINTR: the caller's loop comes round again
      for (int i = 0; i < n; i++) {
        int b = 0;
        if (e[i].events & EPOLLIN) b |= P_IN;
        if (e[i].events & EPOLLOUT) b |= P_OUT;
        if (e[i].events & EPOLLERR) b |= P_ERR;
        if (e[i].events & EPOLLHUP) b |= P_HUP;
        out[i] = {e[i].data.u64, b};
      }
      return n;
    }
  private:
    bool ctl(int op, int fd, uint64_t id, int want) {
      epoll_event e = {};
      e.data.u64 = id;
      if (want & P_IN) e.events |= EPOLLIN;
      if (want & P_OUT) e.events |= EPOLLOUT;
      if (want & P_ET) e.events |= EPOLLET;
      return epoll_ctl(_fd, op, fd, &e) == 0;
    }
    int _fd = -1;
};
#else
// no epoll off Linux, dev host only
class Poller {
  public:
    struct Ev { uint64_t id; int ev; };
    [[nodiscard]] bool open() { return true; }
    bool add(int fd, uint64_t id, int want) { _m[fd] = {id, want}; return true; }
    bool mod(int fd, uint64_t id, int want) { _m[fd] = {id, want}; return true; }
    void del(int fd) { _m.erase(fd); }
    void drop(int fd) { _m.erase(fd); }
    int wait(Ev* out, int max, int ms) {
      std::vector<pollfd> p;
      std::vector<uint64_t> ids;
      p.reserve(_m.size());
      for (auto& kv : _m) {
        short e = 0;
        if (kv.second.want & P_IN) e |= POLLIN;
        if (kv.second.want & P_OUT) e |= POLLOUT;
        p.push_back({kv.first, e, 0});
        ids.push_back(kv.second.id);
      }
      if (::poll(p.data(), (nfds_t)p.size(), ms) <= 0) return 0;
      int n = 0;
      for (size_t i = 0; i < p.size() && n < max; i++) {
        if (!p[i].revents) continue;
        if ((p[i].revents & POLLNVAL) && ids[i] == WATCH_ID) { _m.erase(p[i].fd); continue; }   // the owner closed it: no epoll to forget it
        int b = 0;
        if (p[i].revents & POLLIN) b |= P_IN;
        if (p[i].revents & POLLOUT) b |= P_OUT;
        if (p[i].revents & (POLLERR | POLLNVAL)) b |= P_ERR;
        if (p[i].revents & POLLHUP) b |= P_HUP;
        out[n++] = {ids[i], b};
      }
      return n;
    }
  private:
    struct E { uint64_t id; int want; };
    std::unordered_map<int, E> _m;
};
#endif

struct Node {
  uint64_t id = 0;
  int fd = -1;
  int reg = -1;   // what the poller was told, -1 = not in it
  bool hup = false;
};

struct Listener : Node {
  EGTcpServer* s = nullptr;
  uint32_t live = 0;     // accepted, not yet gone
  uint64_t resume = 0;   // resting till then (ms), 0 = no
  uint32_t rest = 0;     // the last rest, doubles
};

struct Sock : Node {
  EGTcpClient* c = nullptr;
  Listener* from = nullptr;
  bool connecting = false;
  bool fin = false;       // the peer's FIN is read
  bool full = false;      // the kernel would not take more: no room till an ack
  bool tracked = false;   // in the ack list
  uint32_t written = 0;
  uint32_t acked = 0;
  uint32_t held = 0;      // read from the kernel, window not reopened yet
};

struct RxBuf {
  // rx_peek pointers stay valid till dropped
  std::deque<std::vector<uint8_t>> segs;
  size_t off = 0;   // into the first
};

struct DnsJob { std::string host; EGTcpAsk* ask; };
struct DnsRes { EGTcpAsk* ask; bool ok; uint8_t ip[4]; };
// getaddrinfo blocks: worker threads, never freed (they wait at exit)
struct Dns {
  std::mutex m;
  std::condition_variable cv;
  std::deque<DnsJob> jobs;
  std::deque<DnsRes> res;
  uint32_t threads = 0;
  uint32_t idle = 0;
  int wake = -1;   // the pump's pipe
};

void dns_worker(Dns* d) {
  for (;;) {
    DnsJob j;
    {
      std::unique_lock<std::mutex> l(d->m);
      d->idle++;
      d->cv.wait(l, [d] { return !d->jobs.empty(); });
      d->idle--;
      j = d->jobs.front();
      d->jobs.pop_front();
    }
    DnsRes r{j.ask, false, {0, 0, 0, 0}};
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(j.host.c_str(), nullptr, &hints, &res) == 0 && res) {
      memcpy(r.ip, &((sockaddr_in*)res->ai_addr)->sin_addr, 4);
      r.ok = true;
    }
    if (res) freeaddrinfo(res);
    {
      std::lock_guard<std::mutex> l(d->m);
      d->res.push_back(r);
    }
    char one = 1;
    ssize_t w = ::write(d->wake, &one, 1);   // full pipe = it is awake already
    (void)w;
  }
}

// what lwIP would call these
int8_t map_err(int e) {
  switch (e) {
    case ECONNRESET: case ECONNREFUSED: case EPIPE: return EGTcpClient::E_RST;
    case ETIMEDOUT: return EGTcpClient::E_ABRT;
    default: return EGTcpClient::E_CONN;
  }
}

// out of fds or memory: retry later
bool needs_rest(int e) {
  return e == EMFILE || e == ENFILE || e == ENOBUFS || e == ENOMEM;
}

// accept errors the next connection survives
bool transient(int e) {
  return e == ECONNABORTED || e == EPROTO || e == ENETDOWN || e == ENOPROTOOPT || e == EHOSTDOWN || e == EHOSTUNREACH ||
         e == ENETUNREACH || e == EOPNOTSUPP || e == ETIMEDOUT || e == EPERM
#ifdef ENONET
         || e == ENONET
#endif
         ;
}

void prep(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  fcntl(fd, F_SETFD, fcntl(fd, F_GETFD, 0) | FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
}

int so_error(int fd) {
  int e = 0;
  socklen_t l = sizeof(e);
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l) < 0) return errno;
  return e;
}

void to_addr(const sockaddr_in& a, EGTcpAddr* out) {
  *out = EGTcpAddr();
  memcpy(out->b, &a.sin_addr, 4);
}

void keepalive_on(int fd, uint32_t secs, uint8_t count) {
  int on = secs ? 1 : 0;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  if (!secs) return;
  int s = (int)secs;
#ifdef __linux__
  int cnt = count;
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &s, sizeof(s));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &s, sizeof(s));
  if (cnt) setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
#else
  (void)count;
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPALIVE, &s, sizeof(s));
#endif
}
}  // namespace

// friend of EGTcpClient and EGTcpServer
struct EGTcpSock {
  static void* handle(const EGTcpClient* c) { return c->_h.load(); }
  static void handle(EGTcpClient* c, void* h) { c->_h.store(h); }
  static void room(EGTcpClient* c, uint32_t n) { c->_snd.store((uint16_t)(n > 0xFFFF ? 0xFFFF : n), std::memory_order_relaxed); }
  static void* rx(const EGTcpClient* c) { return c->_rx; }
  static void rx(EGTcpClient* c, void* p) { c->_rx = p; }
  static void rx_add(EGTcpClient* c, uint32_t n) { locked_add<uint32_t>(c->_rx_len, n, std::memory_order_release); }
  static void rx_sub(EGTcpClient* c, uint32_t n) { locked_sub<uint32_t>(c->_rx_len, n, std::memory_order_release); }
  static void rx_zero(EGTcpClient* c) { c->_rx_len.store(0, std::memory_order_release); }
  static void err(EGTcpClient* c, int8_t e) { c->_ev_err = e; }
  static void acked(EGTcpClient* c, uint32_t n) { c->_ev_acked += n; }
  static void accepted(EGTcpClient* c, EGTcpServer* s) { c->_state = EGTcpClient::CONNECTING; c->_srv = s; }
  static uint32_t due(const EGTcpClient* c) { return c->_due_at.load(std::memory_order_relaxed); }
  static uint32_t dns_id(const EGTcpClient* c) { return c->_dns_id; }
  // lock held
  static void ask(EGTcpClient* c, EGTcpAsk* a) {
    if (c->_ask) c->_ask->c = nullptr;   // an older ask answers nobody
    c->_ask = a;
  }
  static void answer(EGTcpAsk* a, bool ok, const uint8_t* ip) {
    EGTcpClient* c = a->c;   // null: gone or asked again
    if (!c) return;
    c->_ask = nullptr;
    c->_ev_found = ok;
    if (ok) {
      c->_ev_addr = EGTcpAddr();
      memcpy(c->_ev_addr.b, ip, 4);
    }
    c->_ev_dns = a->id;
    EGTcpCore::post(c, EV_DNS);
  }
  static void* handle(const EGTcpServer* s) { return s->_h.load(); }
  static void handle(EGTcpServer* s, void* h) { s->_h.store(h); }
  static uint8_t max(const EGTcpServer* s) { return s->_max; }
  static bool nodelay(const EGTcpServer* s) { return s->_nodelay; }
};

struct LinuxTcpImpl {
  explicit LinuxTcpImpl(LinuxTcp& t) : t(t) {}
  static LinuxTcpImpl& get() { return *LinuxTcp::get()._impl; }

  LinuxTcp& t;
  Poller poll;
  bool up = false;
  int wake_r = -1, wake_w = -1;
  Dns* dns = new Dns();
  std::string bind = "127.0.0.1";
  std::unordered_map<uint64_t, Sock*> socks;
  std::unordered_map<uint64_t, Listener*> lis;
  std::vector<uint64_t> ackq;    // sockets with data the peer has not acked
  std::vector<uint8_t> scratch;
  uint64_t next_id = 1;
  uint32_t ack_ms = 1;
  uint32_t last_coarse = 0;
  LinuxTcp::Stats st;
  uint64_t said_ms = 0;
  uint32_t unsaid = 0;

  const LinuxTcp::Cfg& cfg() const { return t._cfg; }
  uint32_t snd_cap() const { return cfg().snd_buf; }   // cfg() keeps it in 1..65535

  void say(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (!t._log) return;
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    t._log(t._user, b);
  }

  /*
   * The kernel
   */

  ssize_t sys_send(int fd, const void* b, size_t n) {
    if (t._sys.send) return t._sys.send(t._sys.user, fd, b, n, TCP_SEND_FLAGS);
    return ::send(fd, b, n, TCP_SEND_FLAGS);
  }

  ssize_t sys_recv(int fd, void* b, size_t n) {
    if (t._sys.recv) return t._sys.recv(t._sys.user, fd, b, n, MSG_DONTWAIT);
    return ::recv(fd, b, n, MSG_DONTWAIT);
  }

  int sys_accept(int lfd) {
    if (t._sys.accept) {
      int fd = t._sys.accept(t._sys.user, lfd);
      if (fd >= 0) prep(fd);
      return fd;
    }
#ifdef __linux__
    return ::accept4(lfd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
#else
    int fd = ::accept(lfd, nullptr, nullptr);
    if (fd >= 0) prep(fd);
    return fd;
#endif
  }

  // unsent or unacked bytes, -1 = can't say
  int sys_outq(int fd) {
    if (t._sys.outq) return t._sys.outq(t._sys.user, fd);
    int n = 0;
#ifdef __linux__
    if (ioctl(fd, TIOCOUTQ, &n) < 0) return -1;
#else
    socklen_t l = sizeof(n);
    if (getsockopt(fd, SOL_SOCKET, SO_NWRITE, &n, &l) < 0) return -1;
#endif
    return n < 0 ? 0 : n;
  }

  int new_socket() {
#ifdef __linux__
    return ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
#else
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0) prep(fd);
    return fd;
#endif
  }

  bool start() {
    if (up) return true;
    if (!poll.open()) return false;
    int p[2];
    if (pipe(p) < 0) return false;
    wake_r = p[0];
    wake_w = p[1];
    prep(wake_r);
    prep(wake_w);
    dns->wake = wake_w;
    poll.add(wake_r, 0, P_IN);
    scratch.resize(cfg().rx_seg);
    up = true;
    return true;
  }

  /*
   * What is registered
   */

  bool alive(uint64_t id) const { return socks.count(id) != 0; }

  int want(const Sock* s) const {
    if (s->connecting) return P_OUT;
    return !s->fin && s->held < cfg().rcv_win ? P_IN : 0;
  }

  // HUP can't be switched off: a hup socket that wants nothing leaves the poller
  void sync(Sock* s) {
    int w = want(s);
    if (s->hup && !w) {
      if (s->reg >= 0) poll.del(s->fd);
      s->reg = -1;
      return;
    }
    if (s->reg < 0) {
      if (poll.add(s->fd, s->id, w)) s->reg = w;
    } else if (s->reg != w) {
      if (poll.mod(s->fd, s->id, w)) s->reg = w;
    }
  }

  bool can_accept(const Listener* l) const {
    uint8_t m = EGTcpSock::max(l->s);
    return !l->resume && socks.size() < cfg().max_conns && (!m || l->live < m);
  }

  // off when it can't accept, else epoll spins
  void arm(Listener* l) {
    int w = can_accept(l) ? P_IN : 0;
    if (l->reg == w) return;
    if (poll.mod(l->fd, l->id, w)) l->reg = w;
  }

  void arm_all() {
    for (auto& kv : lis) arm(kv.second);
  }

  void track(Sock* s) {
    if (s->tracked) return;
    s->tracked = true;
    ackq.push_back(s->id);
  }

  // room is the app's buffer less what the peer hasn't acked
  uint32_t room(const Sock* s) const {
    if (s->full) return 0;
    uint32_t held = s->written - s->acked;
    return held < snd_cap() ? snd_cap() - held : 0;
  }

  void cache(Sock* s) { EGTcpSock::room(s->c, room(s)); }

  void post(EGTcpClient* c, uint16_t ev) {
    EGTcpHold h;
    EGTcpCore::post(c, ev);
  }

  // false: the caller closes
  bool adopt(Sock* s) {
    s->id = next_id++;
    int w = want(s);
    if (!poll.add(s->fd, s->id, w)) return false;
    s->reg = w;
    socks[s->id] = s;
    return true;
  }

  // the client lets go, the caller closes the fd
  Sock* release(EGTcpClient* c) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (!s) return nullptr;
    EGTcpSock::handle(c, nullptr);
    EGTcpSock::room(c, 0);
    socks.erase(s->id);
    if (s->from && s->from->live) s->from->live--;
    arm_all();   // a slot is free
    return s;
  }

  void end(Sock* s) {
    poll.drop(s->fd);
    ::close(s->fd);
    delete s;
  }

  // the stack dropped it, the owner hears why
  void fail(EGTcpClient* c, int8_t err) {
    Sock* s = release(c);
    if (!s) return;
    end(s);
    if (err == EGTcpClient::E_RST) st.resets++;
    EGTcpHold h;
    EGTcpSock::err(c, err);
    EGTcpCore::post(c, EV_ERROR);
  }

  void rst(int fd) {
    linger lg = {1, 0};
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
  }

  void options(int fd) {
    int b = (int)snd_cap();
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &b, sizeof(b));   // the kernel doubles it: room for what space() promises
    if (cfg().keepalive_s) keepalive_on(fd, cfg().keepalive_s, 0);
  }

  /*
   * The ops, the owner's side
   */

  int8_t connect(EGTcpClient* c, const EGTcpAddr& a, uint16_t port) {
    if (!start() || socks.size() >= cfg().max_conns) return EGTcpClient::E_MEM;
    if (a.v6) return EGTcpClient::E_CONN;
    int fd = new_socket();
    if (fd < 0) {
      if (needs_rest(errno)) return EGTcpClient::E_MEM;
      return EGTcpClient::E_CONN;
    }
    options(fd);
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    memcpy(&sa.sin_addr, a.b, 4);
    // EINTR: connect goes on
    if (::connect(fd, (sockaddr*)&sa, sizeof(sa)) < 0 && errno != EINPROGRESS && errno != EINTR) {
      int e = errno;
      ::close(fd);
      return map_err(e);
    }
    Sock* s = new (std::nothrow) Sock();
    if (!s) {
      ::close(fd);
      return EGTcpClient::E_MEM;
    }
    s->fd = fd;
    s->c = c;
    s->connecting = true;
    if (!adopt(s)) {
      ::close(fd);
      delete s;
      return EGTcpClient::E_MEM;
    }
    EGTcpSock::handle(c, s);
    cache(s);
    return 0;
  }

  int8_t resolve(EGTcpClient* c, const char* host, EGTcpAddr* out) {
    if (!*host || strlen(host) >= 256) return EGTcpClient::E_DNS;   // lwIP's ERR_ARG, in the call (dns.c)
    in_addr lit;
    if (inet_pton(AF_INET, host, &lit) == 1) {
      *out = EGTcpAddr();
      memcpy(out->b, &lit, 4);
      return 0;
    }
    if (!start()) return EGTcpClient::E_MEM;
    EGTcpAsk* ask = new (std::nothrow) EGTcpAsk{c, EGTcpSock::dns_id(c)};
    if (!ask) return EGTcpClient::E_MEM;
    {
      EGTcpHold h;
      EGTcpSock::ask(c, ask);
    }
    bool spawn = false;
    {
      std::lock_guard<std::mutex> l(dns->m);
      dns->jobs.push_back({host, ask});
      if (!dns->idle && dns->threads < cfg().dns_threads) {
        dns->threads++;
        spawn = true;
      }
    }
    if (spawn) std::thread(dns_worker, dns).detach();
    dns->cv.notify_one();
    return EGTCP_LATER;
  }

  size_t write(EGTcpClient* c, const void* data, size_t len, uint8_t) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (!s || s->connecting) return 0;
    size_t r = room(s);
    size_t n = len < r ? len : r;
    if (!n) return 0;
    ssize_t w;
    for (;;) {
      w = sys_send(s->fd, data, n);
      if (w >= 0 || errno != EINTR) break;
      st.eintr++;
    }
    if (w < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {   // the kernel is full: no room till the peer acks
        st.eagain_w++;
        s->full = true;
        track(s);
        cache(s);
        return 0;
      }
      // let go here, not by event: a send loop reading 0 as no room would spin
      fail(c, map_err(errno));
      return 0;
    }
    if ((size_t)w < n) {   // partial: full till acked
      st.short_w++;
      s->full = true;
    }
    s->written += (uint32_t)w;
    track(s);
    ack_ms = 1;
    cache(s);
    return (size_t)w;
  }

  void recved(EGTcpClient* c, size_t len) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (!s) return;
    s->held = len > s->held ? 0 : s->held - (uint32_t)len;
    sync(s);   // the window is open again
  }

  // unread data at close sends a RST: read some away first
  void close_(EGTcpClient* c) {
    Sock* s = release(c);
    if (!s) return;
    for (int i = 0; i < 16 && sys_recv(s->fd, scratch.data(), scratch.size()) > 0; i++) {}
    end(s);
  }

  void abort_(EGTcpClient* c) {
    Sock* s = release(c);
    if (!s) return;
    rst(s->fd);
    end(s);
  }

  void shutdown_(EGTcpClient* c) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (!s || s->connecting) return;
    ::shutdown(s->fd, SHUT_WR);
  }

  void info(const EGTcpClient* c, EGTcpInfo* i) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (!s) return;
    sockaddr_in a = {};
    socklen_t l = sizeof(a);
    if (getsockname(s->fd, (sockaddr*)&a, &l) == 0) {
      to_addr(a, &i->local);
      i->local_port = ntohs(a.sin_port);
    }
    l = sizeof(a);
    if (getpeername(s->fd, (sockaddr*)&a, &l) == 0) {
      to_addr(a, &i->remote);
      i->remote_port = ntohs(a.sin_port);
    }
    int m = 0;
    l = sizeof(m);
    if (getsockopt(s->fd, IPPROTO_TCP, TCP_MAXSEG, &m, &l) < 0 || m <= 0) m = 1460;
    i->mss = (uint16_t)(m > 0xFFFF ? 0xFFFF : m);
  }

  void nodelay(EGTcpClient* c, bool on) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    int v = on ? 1 : 0;
    if (s) setsockopt(s->fd, IPPROTO_TCP, TCP_NODELAY, &v, sizeof(v));
  }

  void keepalive(EGTcpClient* c, uint32_t ms, uint8_t count) {
    Sock* s = (Sock*)EGTcpSock::handle(c);
    if (s) keepalive_on(s->fd, ms ? (ms + 999) / 1000 : 0, count);
  }

  // under EGTcpHold, the pump appends under it too
  const uint8_t* rx_peek(EGTcpClient* c, size_t* len) {
    RxBuf* b = (RxBuf*)EGTcpSock::rx(c);
    while (b && !b->segs.empty() && b->off >= b->segs.front().size()) { b->segs.pop_front(); b->off = 0; }
    if (!b || b->segs.empty()) return nullptr;
    *len = b->segs.front().size() - b->off;
    return b->segs.front().data() + b->off;
  }

  void rx_drop(EGTcpClient* c, size_t len) {
    RxBuf* b = (RxBuf*)EGTcpSock::rx(c);
    if (!b) return;
    size_t done = 0;
    while (len && !b->segs.empty()) {
      size_t n = b->segs.front().size() - b->off;
      if (n > len) n = len;
      b->off += n;
      len -= n;
      done += n;
      if (b->off >= b->segs.front().size()) { b->segs.pop_front(); b->off = 0; }
    }
    EGTcpSock::rx_sub(c, (uint32_t)done);
  }

  void rx_clear(EGTcpClient* c) {
    delete (RxBuf*)EGTcpSock::rx(c);
    EGTcpSock::rx(c, nullptr);
    EGTcpSock::rx_zero(c);
  }

  bool listen(EGTcpServer* sv, const EGTcpAddr& a, uint16_t port, uint8_t) {
    if (!start() || a.v6) return false;
    uint16_t real = port == 80 && cfg().web_port ? cfg().web_port : port;
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(real);
    if (a.any()) {
      if (inet_pton(AF_INET, bind.c_str(), &sa.sin_addr) != 1) {
        say("tcp listen: bind address %s is not an IPv4 address", bind.c_str());
        return false;
      }
    } else {
      memcpy(&sa.sin_addr, a.b, 4);
    }
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &sa.sin_addr, ip, sizeof(ip));
    int fd = new_socket();
    if (fd < 0) {
      say("tcp listen on %s:%u failed: %s", ip, real, strerror(errno));
      return false;
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));   // a restart is not held up by TIME_WAIT
    if (bind_fd(fd, sa) < 0 || ::listen(fd, cfg().backlog) < 0) {
      const int e = errno;
      say("tcp listen on %s:%u failed: %s%s", ip, real, strerror(e), e == EACCES && real < 1024 ? " (a port under 1024 needs CAP_NET_BIND_SERVICE)" : "");
      ::close(fd);
      return false;
    }
    Listener* l = new (std::nothrow) Listener();
    if (!l) {
      ::close(fd);
      return false;
    }
    l->fd = fd;
    l->s = sv;
    l->id = next_id++;
    if (!poll.add(fd, l->id, P_IN)) {
      say("tcp listen on %s:%u failed: %s", ip, real, strerror(errno));
      ::close(fd);
      delete l;
      return false;
    }
    l->reg = P_IN;
    lis[l->id] = l;
    EGTcpSock::handle(sv, l);
    say("tcp listening on %s:%u", ip, real);
    return true;
  }

  int bind_fd(int fd, const sockaddr_in& sa) {
    if (t._sys.bind) return t._sys.bind(t._sys.user, fd, sa.sin_addr.s_addr, sa.sin_port);
    return ::bind(fd, (const sockaddr*)&sa, sizeof(sa));
  }

  void unlisten(EGTcpServer* sv) {
    Listener* l = (Listener*)EGTcpSock::handle(sv);
    if (!l) return;
    EGTcpSock::handle(sv, nullptr);
    lis.erase(l->id);
    poll.drop(l->fd);
    ::close(l->fd);
    for (auto& kv : socks) if (kv.second->from == l) kv.second->from = nullptr;
    delete l;
  }

  /*
   * The stack's side, once a pass
   */

  // the backlog waits in the kernel
  void rest(Listener* l, int e) {
    l->rest = l->rest ? (l->rest * 2 < cfg().pause_max_ms ? l->rest * 2 : cfg().pause_max_ms) : cfg().pause_min_ms;
    l->resume = mono_ms() + l->rest;
    st.accept_pauses++;
    say("tcp accept: %s, resting %u ms", strerror(e), (unsigned)l->rest);
    arm(l);
  }

  bool sys_peer(int fd, uint8_t* a) {
    if (t._sys.peer) return t._sys.peer(t._sys.user, fd, a);
    sockaddr_in sa = {};
    socklen_t l = sizeof(sa);
    if (getpeername(fd, (sockaddr*)&sa, &l) != 0 || sa.sin_family != AF_INET) return false;
    memset(a, 0, 10);
    a[10] = a[11] = 0xff;
    memcpy(a + 12, &sa.sin_addr, 4);
    return true;
  }

  // off-LAN peer, no web password: one log line a second
  bool lan_refuse(int fd) {
    if (!cfg().lan_only || !cfg().lan_only()) return false;
    uint8_t a[16];
    const bool known = sys_peer(fd, a);
    if (known && lx_lan_src(a)) return false;
    st.refused++;
    const uint64_t now = mono_ms();
    if (said_ms && now - said_ms < 1000) {
      unsaid++;
      return true;
    }
    said_ms = now;
    if (unsaid) say("tcp accept: %u more refused", (unsigned)unsaid);
    unsaid = 0;
    char ip[INET6_ADDRSTRLEN] = "?";
    if (known) inet_ntop(AF_INET6, a, ip, sizeof(ip));
    say("tcp accept: %s refused, set a web password to serve it", ip);
    return true;
  }

  // false: no memory, the listener rests
  bool take(Listener* l, int fd) {
    EGTcpClient* c = new (std::nothrow) EGTcpClient();
    Sock* s = new (std::nothrow) Sock();
    if (s) {
      s->fd = fd;
      s->c = c;
      s->from = l;
    }
    if (!c || !s || !adopt(s)) {
      delete c;
      delete s;
      ::close(fd);
      rest(l, ENOMEM);
      return false;
    }
    st.accepts++;
    if (l->rest) say("tcp accept: going on");
    l->rest = 0;
    if (EGTcpSock::nodelay(l->s)) {
      int one = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    }
    options(fd);
    l->live++;
    EGTcpSock::handle(c, s);
    cache(s);
    EGTcpSock::accepted(c, l->s);
    post(c, EV_ACCEPT | EV_CONNECTED);
    return true;
  }

  void accept_all(Listener* l) {
    uint32_t n = 0, bad = 0;
    while (n < cfg().accept_batch && can_accept(l)) {
      int fd = sys_accept(l->fd);
      if (fd < 0) {
        int e = errno;
        if (e == EINTR) {
          st.eintr++;
          continue;
        }
        if (e == EAGAIN || e == EWOULDBLOCK) break;
        st.accept_errs++;
        if (transient(e)) {
          if (++bad > 16) break;   // the next pass goes on
          continue;
        }
        rest(l, e);
        return;
      }
      n++;
      if (lan_refuse(fd)) {
        ::close(fd);
        continue;
      }
      if (!take(l, fd)) return;
    }
    arm(l);
  }

  // false: it failed and is gone
  bool read_more(Sock* s) {
    EGTcpClient* c = s->c;
    for (int i = 0; i < 8 && !s->fin; i++) {
      uint32_t room = s->held < cfg().rcv_win ? cfg().rcv_win - s->held : 0;
      if (!room) break;
      size_t want = room < cfg().rx_seg ? room : cfg().rx_seg;
      ssize_t n = sys_recv(s->fd, scratch.data(), want);
      if (n > 0) {
        EGTcpHold h;
        RxBuf* b = (RxBuf*)EGTcpSock::rx(c);
        if (!b) EGTcpSock::rx(c, b = new RxBuf());
        b->segs.emplace_back(scratch.data(), scratch.data() + n);
        s->held += (uint32_t)n;
        EGTcpSock::rx_add(c, (uint32_t)n);
        EGTcpCore::post(c, EV_RX);
        if ((size_t)n < want) break;   // the kernel's queue is empty
        continue;
      }
      if (n == 0) {
        s->fin = true;
        post(c, EV_FIN);
        break;
      }
      if (errno == EINTR) {
        st.eintr++;
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      fail(c, map_err(errno));
      return false;
    }
    return true;
  }

  void on_sock(Sock* s, int ev) {
    EGTcpClient* c = s->c;
    if (s->connecting) {
      if (!(ev & (P_OUT | P_ERR | P_HUP))) return;
      int e = so_error(s->fd);
      if (e || !(ev & P_OUT)) {
        fail(c, e ? map_err(e) : EGTcpClient::E_CONN);
        return;
      }
      s->connecting = false;
      cache(s);
      sync(s);
      post(c, EV_CONNECTED);
      return;
    }
    // lwIP takes a reset at once, a shut window or not
    if (ev & P_ERR) {
      // what came before the reset is heard first, as lwIP's recv before its err
      if ((ev & P_IN) && !read_more(s)) return;
      int e = so_error(s->fd);
      if (e) {
        fail(c, map_err(e));
        return;
      }
    }
    if ((ev & (P_IN | P_HUP | P_ERR)) && !read_more(s)) return;
    if (ev & P_HUP) s->hup = true;
    sync(s);
  }

  void dispatch(const Poller::Ev& e) {
    if (!e.id) {
      char b[64];
      while (::read(wake_r, b, sizeof(b)) > 0) {}
      return;
    }
    if (e.id == WATCH_ID) {   // woke the wait, the loop reads it
      watch_hit = true;
      return;
    }
    auto li = lis.find(e.id);
    if (li != lis.end()) {
      Listener* l = li->second;
      if (e.ev & P_IN) accept_all(l);
      else if (e.ev & (P_ERR | P_HUP)) {   // never leave a level that is not served
        int err = so_error(l->fd);
        rest(l, err ? err : EIO);
      }
      return;
    }
    auto si = socks.find(e.id);
    if (si != socks.end()) on_sock(si->second, e.ev);
  }

  void drain_dns() {
    for (;;) {
      DnsRes r;
      {
        std::lock_guard<std::mutex> l(dns->m);
        if (dns->res.empty()) break;
        r = dns->res.front();
        dns->res.pop_front();
      }
      {
        EGTcpHold h;
        EGTcpSock::answer(r.ask, r.ok, r.ip);
      }
      delete r.ask;
    }
  }

  // "sent" = the peer's acks, polled from outq
  void acks() {
    bool moved = false;
    std::vector<uint64_t> keep;
    for (uint64_t id : ackq) {
      auto it = socks.find(id);
      if (it == socks.end()) continue;
      Sock* s = it->second;
      uint32_t pending = s->written - s->acked;
      int q = pending ? sys_outq(s->fd) : 0;
      uint32_t still = q < 0 || (uint32_t)q > pending ? pending : (uint32_t)q;
      uint32_t newly = pending - still;
      if (newly) {
        moved = true;
        s->acked += newly;
        s->full = false;
        cache(s);   // room with the acks, as onSent hears them
        EGTcpHold h;
        EGTcpSock::acked(s->c, newly);
        EGTcpCore::post(s->c, EV_SENT);
      } else if (!pending) {   // refused with nothing in flight: nothing will free it
        s->full = false;
        cache(s);
      }
      if (s->written != s->acked) keep.push_back(id);
      else s->tracked = false;
    }
    ackq.swap(keep);
    ack_ms = moved ? 1 : (ack_ms * 2 < cfg().ack_max_ms ? ack_ms * 2 : cfg().ack_max_ms);
  }

  void resume() {
    uint64_t now = 0;
    for (auto& kv : lis) {
      Listener* l = kv.second;
      if (!l->resume) continue;
      if (!now) now = mono_ms();
      if (now < l->resume) continue;
      l->resume = 0;
      arm(l);
    }
  }

  // lwIP's coarse poll: tell a client whose timer ran out
  void coarse() {
    uint32_t t = EGTcpCore::now();
    if (t - last_coarse < 500) return;
    last_coarse = t;
    for (auto& kv : socks) {
      uint32_t due = EGTcpSock::due(kv.second->c);
      if (due && (int32_t)(t - due) >= 0) post(kv.second->c, EV_POLL);
    }
  }

  // ms, or less when a listener's rest ends sooner
  int rest_left(int ms) {
    uint64_t now = 0;
    for (auto& kv : lis) {
      if (!kv.second->resume) continue;
      if (!now) now = mono_ms();
      uint64_t left = kv.second->resume > now ? kv.second->resume - now : 0;
      if (left < (uint64_t)ms) ms = (int)left;
    }
    return ms;
  }

  int timeout(int ms) {
    if (ms < 0) ms = 0;
    if (EGTcp::pending.load(std::memory_order_relaxed)) return 0;
    if (!ackq.empty() && ms > (int)ack_ms) ms = (int)ack_ms;
    ms = rest_left(ms);
    int32_t since = (int32_t)(EGTcpCore::now() - last_coarse);
    int left = since < 0 || since >= 500 ? 0 : 500 - since;
    return ms < left ? ms : left;
  }

  int pump(int wait_ms) {
    if (!start()) return 0;
    drain_dns();
    Poller::Ev ev[128];
    int n = poll.wait(ev, 128, timeout(wait_ms));
    st.waits++;
    int net = 0;
    for (int i = 0; i < n; i++) {
      dispatch(ev[i]);
      if (ev[i].id != WATCH_ID) net++;
    }
    resume();
    acks();
    coarse();
    return net;
  }

  bool watch_hit = false;

  void watch(int fd) {
    if (fd >= 0 && start()) poll.add(fd, WATCH_ID, P_IN | P_ET);   // a fd already there is refused, which is fine
  }

  void reset() {
    for (auto& kv : socks) {
      Sock* s = kv.second;
      EGTcpSock::handle(s->c, nullptr);
      EGTcpSock::room(s->c, 0);
      poll.drop(s->fd);
      ::close(s->fd);
      delete s;
    }
    socks.clear();
    for (auto& kv : lis) {
      Listener* l = kv.second;
      EGTcpSock::handle(l->s, nullptr);
      poll.drop(l->fd);
      ::close(l->fd);
      delete l;
    }
    lis.clear();
    ackq.clear();
    ack_ms = 1;
    st = LinuxTcp::Stats();
    said_ms = 0;
    unsaid = 0;
  }
};

/*
 * LinuxTcp
 */

LinuxTcp::LinuxTcp() : _impl(new LinuxTcpImpl(*this)) {}

// never freed (dns workers)
LinuxTcp& LinuxTcp::get() {
  static LinuxTcp* g = new LinuxTcp();
  return *g;
}

static void atleast(uint32_t& v, uint32_t lo) {
  if (v < lo) v = lo;
}

void LinuxTcp::cfg(const Cfg& c) {
  _cfg = c;
  _impl->bind = c.bind ? c.bind : "127.0.0.1";
  _cfg.bind = _impl->bind.c_str();
  atleast(_cfg.snd_buf, 1);
  if (_cfg.snd_buf > 0xFFFF) _cfg.snd_buf = 0xFFFF;
  atleast(_cfg.rcv_win, 1);
  atleast(_cfg.rx_seg, 1);
  atleast(_cfg.max_conns, 1);
  atleast(_cfg.accept_batch, 1);
  atleast(_cfg.dns_threads, 1);
  atleast(_cfg.pause_min_ms, 1);
  atleast(_cfg.pause_max_ms, _cfg.pause_min_ms);
  atleast(_cfg.ack_max_ms, 1);
  _impl->scratch.resize(_cfg.rx_seg);
}

void LinuxTcp::reset() {
  _impl->reset();
  _sys = Sys();
  cfg(Cfg());
}

const LinuxTcp::Stats& LinuxTcp::stats() const {
  _impl->st.conns = (uint32_t)_impl->socks.size();
  _impl->st.listeners = (uint32_t)_impl->lis.size();
  return _impl->st;
}

int LinuxTcp::pump(int wait_ms) { return _impl->pump(wait_ms); }
void LinuxTcp::watch(int fd) { _impl->watch(fd); }
bool LinuxTcp::takeWatch() {
  const bool r = _impl->watch_hit;
  _impl->watch_hit = false;
  return r;
}

int LinuxTcp::fd(const EGTcpClient* c) const {
  Sock* s = (Sock*)EGTcpSock::handle(c);
  return s ? s->fd : -1;
}

int LinuxTcp::fd(const EGTcpServer* sv) const {
  Listener* l = (Listener*)EGTcpSock::handle(sv);
  return l ? l->fd : -1;
}

/*
 * The ops table
 */

static LinuxTcpImpl& impl() { return LinuxTcpImpl::get(); }

namespace {
int8_t op_connect(EGTcpClient* c, const EGTcpAddr& a, uint16_t port) { return impl().connect(c, a, port); }
int8_t op_resolve(EGTcpClient* c, const char* host, EGTcpAddr* out) { return impl().resolve(c, host, out); }
size_t op_write(EGTcpClient* c, const void* d, size_t n, uint8_t f) { return impl().write(c, d, n, f); }
void op_recved(EGTcpClient* c, size_t n) { impl().recved(c, n); }
void op_close(EGTcpClient* c) { impl().close_(c); }
void op_abort(EGTcpClient* c) { impl().abort_(c); }
void op_shutdown(EGTcpClient* c) { impl().shutdown_(c); }
void op_info(const EGTcpClient* c, EGTcpInfo* i) { impl().info(c, i); }
void op_nodelay(EGTcpClient* c, bool on) { impl().nodelay(c, on); }
void op_keepalive(EGTcpClient* c, uint32_t ms, uint8_t n) { impl().keepalive(c, ms, n); }
const uint8_t* op_peek(EGTcpClient* c, size_t* n) { return impl().rx_peek(c, n); }
void op_drop(EGTcpClient* c, size_t n) { impl().rx_drop(c, n); }
void op_clear(EGTcpClient* c) { impl().rx_clear(c); }
bool op_listen(EGTcpServer* s, const EGTcpAddr& a, uint16_t port, uint8_t backlog) { return impl().listen(s, a, port, backlog); }
void op_unlisten(EGTcpServer* s) { impl().unlisten(s); }

const EGTcpOps s_ops = {
  op_connect, op_resolve, op_write, op_recved, op_close, op_abort, op_shutdown, op_info, op_nodelay, op_keepalive,
  op_peek, op_drop, op_clear, op_listen, op_unlisten,
};
}  // namespace

const EGTcpOps* const egtcp_ops = &s_ops;

#endif
