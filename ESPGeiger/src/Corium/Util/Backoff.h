/*
  Backoff.h - a wait that doubles with each fail.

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

#ifndef CORIUM_BACKOFF_H
#define CORIUM_BACKOFF_H

#include <stdint.h>

namespace corium {

// base doubled n times, n capped at max_shift, then at cap. Keep base << max_shift under 2^31
// (reached() would read a wait as ahead). Units and count are the caller's
inline uint32_t doubled(uint32_t base, uint8_t n, uint8_t max_shift, uint32_t cap = 0xFFFFFFFFu) {
  uint32_t v = base << (n < max_shift ? n : max_shift);
  return v > cap ? cap : v;
}

}  // namespace corium

#endif
