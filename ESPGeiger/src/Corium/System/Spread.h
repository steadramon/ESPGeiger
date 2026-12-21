/*
  Spread.h - this chip's own stable offset within a span, keyed by a name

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

#ifndef CORIUM_SPREAD_H
#define CORIUM_SPREAD_H

#include <stdint.h>
#include "Corium/System/DeviceInfo.h"
#include "Corium/Util/Fnv.h"

namespace corium {

// 0 to span - 1, same every call. Send slots hash alike, so it never changes
__attribute__((noinline)) inline uint32_t spread(PGM_P name, uint32_t span) {   // one copy, not one a caller
  return span ? fnv1a_P(name, DeviceInfo::chipHash()) % span : 0;
}

// 0 to span - 1, new each call. Radio is on when a send runs, so the 8266 register is random
inline uint32_t scatter(uint32_t span) {
  return span ? DeviceInfo::hwRandom() % span : 0;
}

}  // namespace corium

#endif
