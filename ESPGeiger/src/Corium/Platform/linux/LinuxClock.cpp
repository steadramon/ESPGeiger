/*
  LinuxClock.cpp - the OS clock: wall time only when the kernel says synced, monotonic ms, steps told once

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
#include "LinuxClock.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#ifdef __linux__
#include <sys/timex.h>
#endif

namespace {

// sys/timex.h values, so it builds anywhere
const int TIME_ERROR_STATE = 5;
const int STA_UNSYNC_BIT = 0x0040;

// step = wall gap this far past monotonic; NTP slews 500 ppm max
const int64_t STEP_MIN_MS = 100;
const int64_t SLEW_DIV = 1000;       // 1000 ppm, twice the kernel's limit

#ifdef __linux__
static_assert(TIME_ERROR == TIME_ERROR_STATE && STA_UNSYNC == STA_UNSYNC_BIT, "the kernel's numbers moved");
#endif

int real_ntp(void*, int* status) {
#ifdef __linux__
  timex t;
  t.modes = 0;                       // read only
  int s = adjtimex(&t);
  if (s < 0) return -1;
  *status = t.status;
  return s;
#else
  (void)status;
  return -1;
#endif
}

int64_t real_ms(clockid_t id) {
  timespec t;
  if (clock_gettime(id, &t)) return 0;
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int64_t real_mono(void*) { return real_ms(CLOCK_MONOTONIC); }
int64_t real_wall(void*) { return real_ms(CLOCK_REALTIME); }

}   // namespace

void LinuxClock::say(const char* fmt, ...) {
  if (!_log) return;
  char m[160];
  va_list a;
  va_start(a, fmt);
  vsnprintf(m, sizeof(m), fmt, a);
  va_end(a);
  _log(_user, m);
}

void LinuxClock::source(const Src& s) {
  _src.user = s.user;
  if (s.ntp) _src.ntp = s.ntp;
  if (s.mono) _src.mono = s.mono;
  if (s.real) _src.real = s.real;
  _have = false;
}

bool LinuxClock::trusts(int state, int status) {
  return state >= 0 && state != TIME_ERROR_STATE && !(status & STA_UNSYNC_BIT);
}

bool LinuxClock::synced() {
  int status = 0;
  int state = (_src.ntp ? _src.ntp : real_ntp)(_src.user, &status);
  bool ok = trusts(state, status);
  if (_seen != (int)ok) {
    if (state < 0) say("clock: the kernel's state can't be read, not trusting the wall clock");
    else say(ok ? "clock: the kernel says synced" : "clock: the kernel says not synced");
    _seen = ok;
  }
  return ok;
}

time_t LinuxClock::epoch() {
  return (time_t)((_src.real ? _src.real : real_wall)(_src.user) / 1000);
}

uint64_t LinuxClock::monoMs() {
  return (uint64_t)(_src.mono ? _src.mono : real_mono)(_src.user);
}

int64_t LinuxClock::step() {
  int64_t m = (_src.mono ? _src.mono : real_mono)(_src.user);
  int64_t r = (_src.real ? _src.real : real_wall)(_src.user);
  int64_t out = 0;
  if (_have) {
    int64_t em = m - _lastMono;
    int64_t d = (r - _lastReal) - em;
    int64_t tol = STEP_MIN_MS + (em > 0 ? em / SLEW_DIV : 0);
    if (d > tol || d < -tol) {
      out = d;
      say("clock: wall clock stepped %lld ms", (long long)d);
    }
  }
  _lastMono = m;
  _lastReal = r;
  _have = true;
  return out;
}

#endif
