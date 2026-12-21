/*
  LinuxClock.h - the OS clock: wall time only when the kernel says synced, monotonic ms, steps told once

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
#ifndef CORIUM_LINUX_CLOCK_H
#define CORIUM_LINUX_CLOCK_H
#include <stdint.h>
#include <time.h>

class LinuxClock {
  public:
    using Log = void (*)(void* user, const char* msg);                    // one line, no newline

    // null = the real call
    struct Src {
      void* user = nullptr;
      int (*ntp)(void* user, int* status) = nullptr;     // kernel time_state, its status bits; -1 = can't read
      int64_t (*mono)(void* user) = nullptr;             // ms
      int64_t (*real)(void* user) = nullptr;             // ms since 1970
    };

    void hooks(void* user, Log log) { _user = user; _log = log; }
    void source(const Src& s);

    // STA_UNSYNC clear and not TIME_ERROR; false if unreadable
    bool synced();
    time_t epoch();                  // wall clock, trust only while synced()
    uint64_t monoMs();               // never steps
    // ms the wall clock jumped against monotonic since the last call, once; 0 = none
    int64_t step();

    static bool trusts(int state, int status);

  private:
    void say(const char* fmt, ...) __attribute__((format(printf, 2, 3)));

    void* _user = nullptr;
    Log _log = nullptr;
    Src _src;
    int _seen = -1;                  // last synced() answer
    bool _have = false;
    int64_t _lastMono = 0, _lastReal = 0;
};

#endif
