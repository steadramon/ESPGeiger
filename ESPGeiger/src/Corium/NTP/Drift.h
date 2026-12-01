/*
  Drift.h - the crystal's drift, learned from one sync to the next.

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

#ifndef CORIUM_DRIFT_H
#define CORIUM_DRIFT_H

#include <stdint.h>

namespace corium {

// No clock, no sdk: the caller hands in stamps and moves the clock itself
struct Drift {
  static const uint8_t LEVEL_MAX = 4;
  static const uint32_t HOUR_MS = 3600000UL;

  // no initial values, d{} elsewhere
  int32_t ppb;     // added to the clock each second, + = it runs slow
  uint8_t level;   // 0 = poll each hour, each level doubles it
  bool stepped;    // the last sync found the time stepped
#ifdef NTP_DRIFT_LOG
  int32_t miss;    // rig builds: how far out the clock was at the last sync, ms
#endif

  // Epoch sec (mod 2^32) and ms, and millis() at that same instant
  void sync(uint32_t sec, uint16_t ms, uint32_t at);
  // ms to add since the last call, whole seconds at a time
  int32_t tick(uint32_t now);
  uint32_t gapMs() const { return HOUR_MS << level; }

private:
  uint32_t _sec;   // 0 = no sample yet
  uint32_t _at;
  uint32_t _tickAt;
  int32_t _acc;    // ns not yet moved into the clock, within +-1 ms
  uint16_t _ms;
};

}  // namespace corium

#endif
