/*
  SilentUpdate.h - An automatic install makes no sound, nor do the boots after it.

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
#ifndef CORIUM_SILENTUPDATE_H
#define CORIUM_SILENTUPDATE_H

#include "App/AppConfig.h"

namespace corium {
namespace SilentUpdate {

#ifndef ESP8266
void mark(bool on);   // an install starts, on = nobody asked for it
bool silent();        // not for alarms and faults, they always sound
#else
inline void mark(bool) {}   // no sounds on the 8266
#endif

}
}  // namespace corium

#endif
