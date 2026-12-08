/*
  Drift.cpp - the crystal's drift, learned from one sync to the next.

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

#include <algorithm>
#include <stdlib.h>
#include "Drift.h"

namespace corium {

static const int32_t PPB_MAX = 100000;      // 100 ppm
static const int32_t STEP_MS = 1000;        // off by more = the time was stepped
static const int32_t UP_MS = 50;            // off by less = level up
static const int32_t DOWN_MS = 250;         // off by more = level down
static const int32_t LEAP_MS = 50;          // off by 1 s +- this = a leap second, not taught
static const uint32_t LONG_MS = 3UL * 24 * Drift::HOUR_MS;   // longer = nothing learned
static const int32_t SEC_MAX = 1000000;     // sec apart, ds * 1000 stays in 32 bits
static const int32_t GAIN = 500000;         // half the error, in ppb per ms of error per s of run
static const int32_t NS_PER_MS = 1000000;
static const uint32_t CHUNK_S = 10000;      // ppb * CHUNK_S + the ms left over stays in 32 bits

void Drift::sync(uint32_t sec, uint16_t ms, uint32_t at) {
  const uint32_t run = at - _at;   // the crystal's ms, wraps
  const uint32_t ds = sec - _sec;
  const int32_t ms0 = _ms;
  const bool had = _sec && run <= LONG_MS;   // longer is an outage, keep what was learned
  _sec = sec;
  _ms = ms;
  _at = at;
  _tickAt = at;
  _acc = 0;
  stepped = false;
  miss = 0;
  if (!had) return;
  if (ds + SEC_MAX > 2 * SEC_MAX) {   // not within +-SEC_MAX
    level = 0;
    stepped = true;
    return;
  }
  const int32_t rs = run / 1000;
  // true ms between the two, less what the crystal counted and the learned correction
  // ppb / 16 keeps rs * ppb in 32 bits
  const int32_t err = (int32_t)ds * 1000 + (int32_t)ms - ms0 - (int32_t)run - rs * (ppb / 16) / 62500;
  miss = err;
  if ((uint32_t)(err + STEP_MS) > 2 * STEP_MS) {   // not within +-STEP_MS
    level = 0;
    stepped = true;
    return;
  }
  if (run < HOUR_MS) return;
  const int32_t a = abs(err);
  if (level && a > DOWN_MS) {   // a learned drift that far out is a bad sample or a changed crystal, not taught
    level--;
    return;
  }
  if (abs(a - STEP_MS) < LEAP_MS) return;
  ppb = std::max(-PPB_MAX, std::min(PPB_MAX, ppb + err * GAIN / rs));
  if (a < UP_MS && level < LEVEL_MAX) level++;
}

int32_t Drift::tick(uint32_t now) {
  const int32_t gone = (int32_t)(now - _tickAt);
  if (!_sec || gone < 1000) return 0;
  const uint32_t s = std::min((uint32_t)gone / 1000, CHUNK_S);   // a longer stall catches up on the next calls
  _tickAt += s * 1000;   // the rest of the second stays for next time
  _acc += ppb * (int32_t)s;   // ppb * s is ns
  const int32_t out = _acc / NS_PER_MS;
  _acc -= out * NS_PER_MS;
  return out;
}

}  // namespace corium
