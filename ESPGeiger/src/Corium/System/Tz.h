/*
  Tz.h - a POSIX TZ rule, and the UTC offset it gives at an instant.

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

#ifndef CORIUM_TZ_H
#define CORIUM_TZ_H

#include <Arduino.h>
#include <time.h>

namespace corium {
namespace Tz {
  // RAM or flash string. false = refused, the rule in force stays. "" is UTC
  [[nodiscard]] bool set(const char* rule);

  // Seconds east of UTC at utc, dst = the rule says daylight time
  int32_t offsetAt(time_t utc, bool* dst);

  // utc as a broken-down local time
  inline void localTm(time_t utc, struct tm* out) {
    bool dst;
    time_t local = utc + (time_t)offsetAt(utc, &dst);
    gmtime_r(&local, out);
  }
}
}  // namespace corium

#endif
