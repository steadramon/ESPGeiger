/*
  GwPrefs.h - The gateway's prefs: the switch and the masters.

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

#ifndef GW_PREFS_H
#define GW_PREFS_H

#include "GwKeys.h"
#include "Corium/Prefs/Prefs.h"

#ifdef ESPG_GATEWAY

namespace gw {

extern const char K_NOKEY[];
extern const char K_UDP[];
extern const char K_UDP_PORT[];

const corium::PrefGroup* prefs_group();
// What prefs hold, none where it is not good hex with a generation
Masters read_masters();
// All four, one commit. false = nothing changed
bool persist_masters(const Masters& m);

}

#endif
#endif
