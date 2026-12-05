/*
  GeigerInput/Type/TestTimerLinux.cpp - test pulse timer on a Linux process, run by the loop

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
#include "TestTimer.h"
#include "GeigerInput/GeigerInputTest.h"

#if defined(CORIUM_LINUX) && GEIGER_IS_TEST(GEIGER_TYPE)

// us, 64 bit: a wait can outlast micros()
uint64_t lx_clock_sync();

// longest the loop sleeps on the timer
static const uint32_t TT_WAIT_MAX_MS = 50;

static uint32_t (*s_fn)();
static uint64_t s_due;
static bool s_on = false;

void TestTimer::start(uint32_t (*fn)(), uint32_t first) {
  s_fn = fn;
  s_due = lx_clock_sync() + first;
  s_on = true;
}

void TestTimer::stop() { s_on = false; }

void TestTimer::restart(uint32_t first) { start(s_fn, first); }

uint32_t TestTimer::run() {
  uint64_t now = lx_clock_sync();
  while (s_on && now >= s_due) {
    uint32_t next = s_fn();
    if (!next) {
      s_on = false;
      break;
    }
    s_due += next;
    if (now >= s_due) s_due = now + next;   // fell behind, no catch-up burst
  }
  if (!s_on) return TT_WAIT_MAX_MS;
  now = lx_clock_sync();
  if (s_due <= now) return 0;
  uint64_t ms = (s_due - now + 999) / 1000;
  return ms > TT_WAIT_MAX_MS ? TT_WAIT_MAX_MS : (uint32_t)ms;
}

#endif
