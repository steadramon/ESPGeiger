/*
  Retry.h - the fails in a row and when to try again.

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

#ifndef CORIUM_RETRY_H
#define CORIUM_RETRY_H

#include <stdint.h>
#include "Corium/System/FastMillis.h"
#include "Corium/Util/Backoff.h"

namespace corium {

// now and the waits are one unit, the caller's
struct Retry {
  Deadline at;
  uint8_t fails = 0;
  void ok() { fails = 0; at.clear(); }
  // The wait is doubled(base, fails - 1, max_shift, cap)
  void fail(uint32_t now, uint32_t base, uint8_t max_shift, uint32_t cap = 0xFFFFFFFFu) {
    if (fails < 0xFF) fails++;
    at.set(now + doubled(base, fails - 1, max_shift, cap));
  }
  // No wait running, or it is over
  bool due(uint32_t now) const { return !at.armed() || at.due(now); }
  int32_t left(uint32_t now) const { return (int32_t)(at.at - now); }
};

}  // namespace corium

#endif
