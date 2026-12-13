/*
  SendSlot.h - Spreads periodic sends round the minute, per chip.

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
#ifndef CORIUM_SENDSLOT_H
#define CORIUM_SENDSLOT_H

#include <stdint.h>
#include "App/AppConfig.h"

// First second a send may use, the app keeps the ones before it
#ifndef CORIUM_SENDSLOT_FIRST
#define CORIUM_SENDSLOT_FIRST 0
#endif

// seconds a send keeps from the others of this chip
#ifndef CORIUM_SENDSLOT_CLEAR
#define CORIUM_SENDSLOT_CLEAR 5
#endif
// and from the claim before, a module's two share a request
#ifndef CORIUM_SENDSLOT_PAIR
#define CORIUM_SENDSLOT_PAIR 15
#endif

// min gap to the send before, interval / this, whatever the clock does
// one off its second then, the next lands on it
#ifndef CORIUM_SENDSLOT_GUARD_DIV
#define CORIUM_SENDSLOT_GUARD_DIV 2
#endif
// later than interval / this past its slot = stall, keeps the slot
#ifndef CORIUM_SENDSLOT_STALL_DIV
#define CORIUM_SENDSLOT_STALL_DIV 4
#endif
// near an app second: moves to the first one + interval >> this (244 ppm drift)
#ifndef CORIUM_SENDSLOT_DRIFT_SHIFT
#define CORIUM_SENDSLOT_DRIFT_SHIFT 12
#endif

namespace corium {
namespace SendSlot {
  // an offset not asked for yet
  static const uint32_t UNSET = 0xFFFFFFFFu;
  // ms into the interval, a second clear of the claimed ones, first = chip's own. Claims
  // the seconds it lands on, kept until interval changes. A module a boot skips
  // (quarantined, wifi off) claims nothing
  uint32_t initialOffset(uint32_t interval_ms);
  // seconds claimed for interval_ms go back, then the sender claims for its new interval
  void release(uint32_t offset, uint32_t interval_ms);
  // first send due, on offset, wall clock once ntp has synced
  unsigned long pingFromOffset(uint32_t offset, unsigned long now, uint32_t interval_ms);
  // ms to next send at target into each interval, wall clock. expect = device clock's view
  // = expect when the clock isn't set
  uint32_t wallNext(uint32_t target, uint32_t interval_ms, uint32_t expect);
  // true when at is reached, sets the next: on offset by wall clock, else +interval
  bool due(uint32_t now, uint32_t& at, uint32_t offset, uint32_t interval_ms);
  // at 0 = place it: offset if none yet, then first due time. true = was placed
  bool place(uint32_t now, uint32_t& at, uint32_t& offset, uint32_t interval_ms);
  // ms from cur round to target, both under period
  inline uint32_t untilPhase(uint32_t target, uint32_t cur, uint32_t period) {
    return target >= cur ? target - cur : period - cur + target;
  }
}
}  // namespace corium

#endif
