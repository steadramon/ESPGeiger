/*
  GwApp.h - The gateway as the app sees it: its table, its rows, its pages.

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

#ifndef GW_APP_H
#define GW_APP_H

#include <stddef.h>
#include <stdint.h>
#include "GwTable.h"

#ifdef ESPG_GATEWAY

#include "Feed.h"

class EGHttpServer;
class EGHttpResponse;
class EGJson;

namespace gw {

// The gateway's own, GwModule.cpp
Table& table();
Feed& feed();
Now now();

// GwRows.cpp: a node is its row values, the same ids and keys as a station's
// the name of a counter, in flash
const char* count_name(uint8_t c);
void json_nodes(const Table& t, EGJson& j, bool raw, const Now& now);
void metrics(const Table& t, EGHttpResponse& res, const char* cid, const Now& now);
uint32_t nodes_live(const Table& t, const Now& now);
uint32_t frames_taken(const Table& t);
uint32_t frames_refused(const Table& t);

// GwWeb.cpp. Every POST is checked for its site whatever the setting says
void routes(EGHttpServer& http, Table& t);

// A word of the system's random source, for a master
uint32_t random_word();

// The web password is long enough to show a key behind. The app's, a test's own
bool web_pass_ok();

}

// What the measure rows read
uint32_t gw_nodes();
uint32_t gw_frames();
uint32_t gw_refused();

#endif
#endif
