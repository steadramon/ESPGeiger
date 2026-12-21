/*
  WifiRoam.h - a lossy AP: judged on the sends the board makes, then it moves to another of the same ssid.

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
#ifndef CORIUM_WIFIROAM_H
#define CORIUM_WIFIROAM_H

#include <stdint.h>
#include "App/AppConfig.h"

#ifndef ROAM_WARMUP_S
#define ROAM_WARMUP_S 120    // sends this long after joining don't count
#endif
#ifndef ROAM_MIN_SENDS
#define ROAM_MIN_SENDS 20    // counted sends before an AP is judged
#endif
#ifndef ROAM_MIN_S
#define ROAM_MIN_S 1800      // counted seconds before an AP is judged
#endif
#ifndef ROAM_BAD_PCT
#define ROAM_BAD_PCT 15      // bad at this loss or more
#endif
#ifndef ROAM_MARGIN_PCT
#define ROAM_MARGIN_PCT 10   // another AP must beat this one by this much
#endif
#ifndef ROAM_RSSI_MIN
#define ROAM_RSSI_MIN -72    // dBm, an AP under it is never moved to
#endif
#ifndef ROAM_GAP_S
#define ROAM_GAP_S 7200      // between two decisions
#endif
#ifndef ROAM_CAP
#define ROAM_CAP 4           // moves in one window
#endif
#ifndef ROAM_CAP_WINDOW_S
#define ROAM_CAP_WINDOW_S 86400
#endif
#ifndef ROAM_TABLE
#define ROAM_TABLE 4         // APs kept, more are ignored
#endif
#ifndef ROAM_AGE_SHIFT
#define ROAM_AGE_SHIFT 1     // counts halve on a move, 0 = never
#endif
#ifndef ROAM_PIN_WAIT_S
#define ROAM_PIN_WAIT_S 60   // not up on the pinned AP by then = unpinned
#endif
#ifndef ROAM_SCAN_WAIT_S
#define ROAM_SCAN_WAIT_S 15
#endif

namespace corium {
namespace Wifi {
#ifdef CORIUM_LINUX
  inline void sendResult(bool) {}
#else
  void sendResult(bool ok);   // one send's outcome, only a timeout is a loss
  void roam(uint32_t now);    // once a second
  int roamLoss();             // % lost on this AP, -1 = nothing counted yet
#endif
}
}  // namespace corium

#endif
