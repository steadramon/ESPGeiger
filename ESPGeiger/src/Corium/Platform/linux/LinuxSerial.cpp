/*
  LinuxSerial.cpp - a serial geiger on a tty: speed and framing, reopen when it goes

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
#include "LinuxSerial.h"
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

namespace {

const uint32_t BACKOFF_MIN_MS = 1000, BACKOFF_MAX_MS = 30000;
const uint32_t BACK_AFTER_MS = 3000;   // open this long without an error counts as back
#ifndef LXSER_EXCL_PTY
#define LXSER_EXCL_PTY 0               // 1: a pty too (rig fake keeps its pty across restarts)
#endif
const bool EXCL_PTY = LXSER_EXCL_PTY;

struct Speed { uint32_t baud; speed_t b; };
const Speed SPEEDS[] = {
  {300, B300}, {600, B600}, {1200, B1200}, {2400, B2400}, {4800, B4800}, {9600, B9600}, {19200, B19200},
  {38400, B38400}, {57600, B57600}, {115200, B115200}, {230400, B230400},
#ifdef B460800
  {460800, B460800},
#endif
#ifdef B921600
  {921600, B921600},
#endif
};

uint64_t now_ms() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

bool speed_for(uint32_t baud, speed_t* out) {
  for (const Speed& s : SPEEDS) {
    if (s.baud == baud) { *out = s.b; return true; }
  }
  return false;
}

void list_speeds(char* buf, size_t cap) {
  buf[0] = 0;
  for (const Speed& s : SPEEDS) {
    size_t n = strlen(buf);
    snprintf(buf + n, cap - n, "%s%u", n ? " " : "", (unsigned)s.baud);
  }
}

// SoftwareSerial cfg: bits 0-1 data bits - 5, 020 even 030 odd 040 mark 070 space, 0200 2 stops
bool decode(int cfg, int* bits, char* parity, int* stop) {
  if (cfg & ~(03 | 070 | 0200)) return false;
  *bits = 5 + (cfg & 3);
  switch (cfg & 070) {
    case 0: *parity = 'N'; break;
    case 020: *parity = 'E'; break;
    case 030: *parity = 'O'; break;
    case 040: *parity = 'M'; break;
    case 070: *parity = 'S'; break;
    default: return false;
  }
  *stop = (cfg & 0200) ? 2 : 1;
  return true;
}

tcflag_t csize_of(int bits) {
  return bits == 5 ? CS5 : bits == 6 ? CS6 : bits == 7 ? CS7 : CS8;
}

tcflag_t parity_of(char parity, bool* ok) {
  switch (parity) {
    case 'E': return PARENB;
    case 'O': return PARENB | PARODD;
#ifdef CMSPAR
    case 'M': return PARENB | PARODD | CMSPAR;
    case 'S': return PARENB | CMSPAR;
#else
    case 'M': case 'S': *ok = false; return 0;
#endif
    default: return 0;
  }
}

tcflag_t cflag_of(int bits, char parity, int stop, bool* ok) {
  tcflag_t c = CLOCAL | CREAD | csize_of(bits) | parity_of(parity, ok);
  if (stop == 2) c |= CSTOPB;
  return c;
}

const tcflag_t CMASK = CSIZE | PARENB | PARODD | CSTOPB | CLOCAL | CREAD | CRTSCTS
#ifdef CMSPAR
                       | CMSPAR
#endif
    ;

// a pty forces 8N1
bool is_pty(int fd) {
  char n[64];
  return ttyname_r(fd, n, sizeof(n)) == 0 && (!strncmp(n, "/dev/pts/", 9) || !strncmp(n, "/dev/ttys", 9));
}

// held for one program (EBUSY for the next); a pty only if EXCL_PTY
bool wants_excl(int fd) {
  return EXCL_PTY || !is_pty(fd);
}

// speed and framing into t; false if it can't be set
[[nodiscard]] bool set_framing(termios& t, uint32_t baud, int cfg, speed_t* sp, tcflag_t* want) {
  int bits, stop;
  char par;
  bool ok = decode(cfg, &bits, &par, &stop) && speed_for(baud, sp);
  if (ok) *want = cflag_of(bits, par, stop, &ok);
  if (!ok) return false;
  t.c_cflag = (t.c_cflag & ~CMASK) | *want;
  cfsetispeed(&t, *sp);
  cfsetospeed(&t, *sp);
  return true;
}

enum { TAKEN, NO_SPEED, NO_FRAMING, PTY_FRAMING };

// kernel may take less, read it back
int line_taken(int fd, speed_t sp, tcflag_t want) {
  termios r;
  if (tcgetattr(fd, &r) || cfgetispeed(&r) != sp || cfgetospeed(&r) != sp) return NO_SPEED;
  if ((r.c_cflag & CMASK) == want) return TAKEN;
  return is_pty(fd) ? PTY_FRAMING : NO_FRAMING;
}

}   // namespace

void LinuxSerial::say(const char* fmt, ...) {
  if (!_log) return;
  char m[200];
  va_list a;
  va_start(a, fmt);
  vsnprintf(m, sizeof(m), fmt, a);
  va_end(a);
  _log(_user, m);
}

// raw, no flow control; baud 0 = leave speed and framing
bool LinuxSerial::setLine(int fd, uint32_t baud, int cfg, const char* who, bool loud) {
  termios t;
  if (tcgetattr(fd, &t)) {
    if (loud) say("geiger tty %s: not a terminal (%s)", who, strerror(errno));
    return false;
  }
  cfmakeraw(&t);
  t.c_iflag &= ~(IXON | IXOFF | IXANY | INPCK | ISTRIP);
  t.c_cc[VMIN] = 1;    // O_NONBLOCK: no data is EAGAIN, so read 0 = line gone
  t.c_cc[VTIME] = 0;
  speed_t sp = 0;
  tcflag_t want = 0;
  if (baud) {
    if (!set_framing(t, baud, cfg, &sp, &want)) return false;   // the caller said why
  } else {
    t.c_cflag = (t.c_cflag & ~(CRTSCTS)) | CLOCAL | CREAD;
  }
  if (tcsetattr(fd, TCSANOW, &t)) {
    if (loud) say("geiger tty %s: tcsetattr: %s", who, strerror(errno));
    return false;
  }
  if (!baud) return true;
  const int r = line_taken(fd, sp, want);
  if (r == TAKEN) return true;
  if (r == PTY_FRAMING) {
    if (loud) say("geiger tty %s: a pty keeps its own framing, the speed is set", who);
    return true;
  }
  if (loud && r == NO_SPEED) say("geiger tty %s: the line did not take %u", who, (unsigned)baud);
  if (loud && r == NO_FRAMING) say("geiger tty %s: the line did not take the framing", who);
  return false;
}

void LinuxSerial::fdClose() {
  if (_path && _fd >= 0) {
    if (_have) (void)tcsetattr(_fd, TCSANOW, &_orig);   // fails if the line is gone
    if (_excl) (void)ioctl(_fd, TIOCNXCL);
    close(_fd);
  }
  if (_path) _fd = -1;
  _have = _excl = false;
}

bool LinuxSerial::lineForBegin() {
  int bits = 0, stop = 0;
  char par = 'N';
  speed_t sp;
  if (!decode(_cfg, &bits, &par, &stop)) {
    say("geiger tty: config %d is not a framing SoftwareSerial has, nothing opened", _cfg);
    return false;
  }
  if (!speed_for(_baud, &sp)) {
    char l[128];
    list_speeds(l, sizeof(l));
    say("geiger tty: baud %u is not supported (%s), nothing opened", (unsigned)_baud, l);
    return false;
  }
  bool ok = true;
  cflag_of(bits, par, stop, &ok);
  if (!ok) {
    say("geiger tty: parity %c is not available here, nothing opened", par);
    return false;
  }
  return true;
}

bool LinuxSerial::applyOpen(bool loud) {
  if (!setLine(_fixed ? _slave : _fd, _baud, _cfg, label(), loud)) return false;
  tcflush(_fixed ? _slave : _fd, TCIFLUSH);
  int bits, stop;
  char par;
  decode(_cfg, &bits, &par, &stop);
  char l[sizeof(_said)];
  snprintf(l, sizeof(l), "geiger tty %s: %u %d%c%d", label(), (unsigned)_baud, bits, par, stop);
  if (strcmp(l, _said) != 0) {
    snprintf(_said, sizeof(_said), "%s", l);
    say("%s", l);
  }
  return true;
}

// backoff doubles up to the cap
void LinuxSerial::schedule(uint64_t now) {
  _nextMs = now + _backoff;
  _backoff = _backoff * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : _backoff * 2;
}

void LinuxSerial::lost(const char* why) {
  fdClose();
  _pendingBack = false;
  if (!_outage) _backoff = BACKOFF_MIN_MS;   // a flap right after a reopen keeps climbing
  schedule(now_ms());
  if (!_outage) {
    _outage = true;
    say("geiger tty %s: %s, trying again", label(), why);
  }
}

void LinuxSerial::tryOpen() {
  uint64_t now = now_ms();
  if (_find) {
    _path = _find(_tty, sizeof(_tty)) ? _tty : nullptr;
    if (!_path) {
      _held = false;
      if (!_outage) {
        _outage = true;
        say("geiger tty %s: no port yet, looking every second", _name);
      }
      _nextMs = now + BACKOFF_MIN_MS;   // backoff is for opens only
      return;
    }
  }
  if (_trace) say("geiger tty trace: open %s at %llu", _path, (unsigned long long)now);
  int fd = open(_path, O_RDWR | O_NOCTTY | O_NONBLOCK);
  _held = fd < 0 && errno == EBUSY;
  if (fd < 0) {
    int e = errno;
    if (!_outage) {
      _outage = true;
      say("geiger tty %s: cannot open (%s), trying again", _path, _held ? "in use by another program" : strerror(e));
    }
    schedule(now);
    return;
  }
  _fd = fd;
  _have = tcgetattr(fd, &_orig) == 0;
  _excl = wants_excl(fd) && ioctl(fd, TIOCEXCL) == 0;
  if (!applyOpen(!_outage)) {
    // not a tty, or a speed it won't take
    fdClose();
    if (!_outage) {
      _outage = true;
      say("geiger tty %s: cannot use it, trying again", _path);
    }
    schedule(now);
    return;
  }
  _got = false;
  _openedMs = now;
  if (_outage) _pendingBack = true;   // said when it has held for a while or sent a byte
  else _backoff = BACKOFF_MIN_MS;
}

void LinuxSerial::path(const char* p) {
  _path = nullptr;
  _find = nullptr;
  if (!p) return;
  size_t n = strlen(p);
  if (n >= sizeof(_tty)) {
    say("geiger tty: the path is too long");
    return;
  }
  memcpy(_tty, p, n + 1);
  _path = _tty;
}

void LinuxSerial::find(Find f, const char* where) {
  path(nullptr);
  _find = f;
  snprintf(_name, sizeof(_name), "%s", where);
}

void LinuxSerial::reset() {
  fdClose();
  if (_fd >= 0) close(_fd);
  if (_slave >= 0) close(_slave);
  _fd = _slave = -1;
  _path = nullptr;
  _find = nullptr;
  _fixed = _begun = _outage = _pendingBack = _held = false;
  _on = true;
  _backoff = BACKOFF_MIN_MS;
  _said[0] = 0;
  snprintf(_name, sizeof(_name), "pty");
}

void LinuxSerial::adopt(int fd, int slave, const char* name) {
  // raw, or the other end gets echoes
  if (!setLine(slave, 0, 0, "pty", false)) say("geiger tty %s: not raw, it may echo", name);
  _fd = fd;
  _slave = slave;
  _fixed = true;
  snprintf(_name, sizeof(_name), "%s", name);
}

bool LinuxSerial::begin(uint32_t baud, int config) {
  if (!configured()) return true;
  _baud = baud;
  _cfg = config;
  _on = true;
  _begun = false;
  if (!lineForBegin()) { fdClose(); return false; }
  // pty, or begin again: same line, new speed
  if (_fixed || _fd >= 0) {
    if (!applyOpen()) { fdClose(); return false; }
    _begun = true;
    return true;
  }
  _begun = true;
  _nextMs = 0;
  tryOpen();
  return _fd >= 0 || _outage;   // not there yet is retried
}

void LinuxSerial::end() {
  if (!configured()) return;
  _begun = false;
  _on = false;
  fdClose();
  _pendingBack = false;
}

void LinuxSerial::out(uint8_t c) {
  if (_fd < 0 || !_begun || !_on) return;
  ssize_t n = write(_fd, &c, 1);   // a full line drops the byte, a gone one shows on the read
  (void)n;
}

// eof or a read error
void LinuxSerial::gone(ssize_t n) {
  if (_fixed) {   // slave is held, don't spin if it happens
    if (!_outage) { _outage = true; say("geiger pty: read %s, stopped", n == 0 ? "ended" : strerror(errno)); }
    _begun = false;
    return;
  }
  lost(n == 0 ? "gone (end of file)" : strerror(errno));
}

// up to 4 reads; false: the line is gone
bool LinuxSerial::drain() {
  uint8_t b[128];
  for (int pass = 0; pass < 4; pass++) {
    size_t room = _on && _room ? _room(_user) : sizeof(b);   // a stopped receiver hears nothing
    if (room > sizeof(b)) room = sizeof(b);
    if (room == 0) break;                               // full: it waits in the kernel
    ssize_t n = read(_fd, b, room);
    if (n > 0) {
      _got = true;
      if (_on && _push) _push(_user, b, (size_t)n);
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
    gone(n);
    return false;
  }
  return true;
}

void LinuxSerial::service() {
  if (!_begun) return;
  uint64_t now = now_ms();
  if (_fd < 0) {
    if (!configured() || now < _nextMs) return;
    tryOpen();
    if (_fd < 0) return;
  }
  if (!drain()) return;
  if (_pendingBack && (_got || now - _openedMs > BACK_AFTER_MS)) {
    _pendingBack = false;
    _outage = false;
    _backoff = BACKOFF_MIN_MS;
    say("geiger tty %s: back", label());
  }
}

#endif
