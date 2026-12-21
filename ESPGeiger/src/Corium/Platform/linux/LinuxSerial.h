/*
  LinuxSerial.h - a serial geiger on a tty: speed and framing, reopen when it goes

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
#ifndef CORIUM_LINUX_SERIAL_H
#define CORIUM_LINUX_SERIAL_H
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

class LinuxSerial {
  public:
    using Log = void (*)(void* user, const char* msg);                    // one line, no newline
    using Room = size_t (*)(void* user);                                  // bytes the receiver takes now
    using Push = void (*)(void* user, const uint8_t* b, size_t n);
    using Find = bool (*)(char* path, size_t cap);                        // the port to open now; false = none yet

    void hooks(void* user, Log log, Room room, Push push) { _user = user; _log = log; _room = room; _push = push; }
    void trace(bool on) { _trace = on; }

    void reset();                                  // closes what is open, forgets everything
    void path(const char* p);                      // copied; reopened when it goes
    void find(Find f, const char* where);          // f asked before every open, where = name till then
    int fd() const { return _fd; }                 // -1 while the line is not open
    void adopt(int fd, int slave, const char* name);   // caller's pty, never reopened; slave kept open
    bool held() const { return _held; }            // EBUSY, another program has the port
    bool configured() const { return _path || _fixed || _find; }
    const char* name() const { return _path ? _path : _fixed ? _name : ""; }

    // baud, cfg as SoftwareSerial numbers them; false = unsupported, nothing opened
    [[nodiscard]] bool begin(uint32_t baud, int config);
    void end();
    void enable(bool on) { _on = on; }
    void out(uint8_t c);
    void service();                                // every loop: reopen when due, read what is there

  private:
    void say(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    [[nodiscard]] bool setLine(int fd, uint32_t baud, int cfg, const char* who, bool loud = true);
    const char* label() const { return _path ? _path : _name; }
    void fdClose();
    bool lineForBegin();
    bool applyOpen(bool loud = true);
    void schedule(uint64_t now);
    void lost(const char* why);
    void tryOpen();
    void gone(ssize_t n);
    bool drain();

    void* _user = nullptr;
    Log _log = nullptr;
    Room _room = nullptr;
    Push _push = nullptr;
    const char* _path = nullptr;         // _tty, or none
    Find _find = nullptr;
    char _tty[256];
    bool _fixed = false;                 // adopted line
    int _fd = -1;                        // what is read: the tty, or the pty's master
    int _slave = -1;                     // slave end, held so the line stays up
    bool _begun = false, _on = true, _trace = false;
    bool _held = false, _excl = false, _have = false;   // _orig is the line as opened
    termios _orig;
    uint32_t _baud = 0;
    int _cfg = 0;
    bool _outage = false;                // lost or never opened, said once
    bool _pendingBack = false;           // reopened, not yet said so
    char _said[300] = "";                // last open line logged
    bool _got = false;                   // a byte since the last open
    uint64_t _openedMs = 0, _nextMs = 0;
    uint32_t _backoff = 1000;
    char _name[64] = "pty";
};

#endif
