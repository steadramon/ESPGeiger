/*
  Feed.cpp - The gateway's UDP frame feed.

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

#include "Feed.h"
#ifdef ESPG_GATEWAY
#include <WiFiUdp.h>
#include <new>
#include "Corium/Logger/Logger.h"
#include "Radio/RadioFrame.h"

namespace gw {

void Feed::close() {
  if (_uni) {
    _uni->stop();
    delete _uni;
    _uni = nullptr;
  }
  if (_grp) {
    _grp->stop();
    delete _grp;
    _grp = nullptr;
  }
  _join.end();   // stop() does not leave the group on the 8266
}

const char* Feed::group_why() const {
  if (_group_ok || _state != F_BOUND) return "";
#ifdef LX_NO_GROUP_WHY
  return LX_NO_GROUP_WHY;
#else
  return "group not joined";
#endif
}

void Feed::configure(bool on, uint16_t port) {
  if (on == _on && port == _port) return;
  close();
  _on = on;
  _port = port;
  _retry_set = false;   // the new setting binds at once
  _err = E_NONE;
  _state = (on && !_stopped) ? F_WAIT : F_OFF;
  _group_ok = false;
}

void Feed::stop() {
  _stopped = true;
  close();
  _state = F_OFF;
}

// group for GW_FEED_TWO: joined on the unicast socket if it takes every address, else
// a socket of its own. A chip's one socket joins in open()
bool Feed::join_group() {
#if GW_FEED_TWO
  IPAddress group(GW_UDP_GROUP);
  if (_uni->wildcard()) return _uni->joinGroup(group);
  WiFiUDP* g = new (std::nothrow) WiFiUDP();
  if (!g) return false;
  if (!_join.begin(*g, group, _port)) {
    _join.end();
    delete g;
    return false;
  }
  _grp = g;
  return true;
#else
  return false;
#endif
}

bool Feed::open() {
  _group_ok = false;
#if GW_FEED_TWO
  WiFiUDP* u = new (std::nothrow) WiFiUDP();
  if (!u) {
    _err = E_MEM;
    return false;
  }
  if (!u->begin(_port)) {   // the port is the gateway's: without it nothing is heard
    delete u;
    _err = E_BIND;
    return false;
  }
  _uni = u;
  _group_ok = join_group();
#else
  IPAddress group(GW_UDP_GROUP);
  WiFiUDP* g = new (std::nothrow) WiFiUDP();
  if (!g) {
    _err = E_MEM;
    return false;
  }
  if (_join.begin(*g, group, _port)) {
    _group_ok = true;
  } else {   // no group: the port alone still brings unicast
    _join.end();
    g->stop();
    if (!g->begin(_port)) {
      delete g;
      _err = E_BIND;
      return false;
    }
  }
  _grp = g;
#endif
  _err = E_NONE;
  return true;
}

// sockets open for this connect, or made. New connect lost the group, a failed bind waits
bool Feed::ensure(const Now& now, uint32_t session) {
  bool was_bound = _state == F_BOUND, was_group = _group_ok;
  if (_grp || _uni) {
    if (session != _session) {
      close();
      _rebinds++;
      corium::Log::console(PSTR("Gateway: UDP feed rebinding after a reconnect"));
    } else if (_group_ok || !gate_open(now)) {
      return true;
    } else if (GW_FEED_TWO) {   // the unicast socket stays, the group is tried alone
      _group_ok = join_group();
      _retry_set = !_group_ok;
      _retry_at = now.ms + GW_UDP_RETRY_MS;
      if (_group_ok) corium::Log::console(PSTR("Gateway: UDP feed joined the group"));
      return true;
    } else {   // the one socket is made again
      close();
    }
  }
  if (!gate_open(now)) return false;
  Err was = _err;
  if (!open()) {
    _bind_fails++;
    _retry_at = now.ms + GW_UDP_RETRY_MS;
    _retry_set = true;
    if (_state != F_FAILED || was != _err) corium::Log::console(PSTR("Gateway: UDP feed not bound on :%u"), (unsigned)_port);
    _state = F_FAILED;
    return false;
  }
  _retry_set = !_group_ok;
  _retry_at = now.ms + GW_UDP_RETRY_MS;
  _session = session;
  _state = F_BOUND;
  if (!was_bound || was_group != _group_ok) {
    corium::Log::console(_group_ok ? PSTR("Gateway: UDP feed on :%u") : PSTR("Gateway: UDP feed on :%u, no group"), (unsigned)_port);
  }
  return true;
}

bool Feed::loop(const Now& now, bool link, uint32_t session) {
  if (!_on || _stopped) return false;
  if (!link) {   // group goes with the link
    close();
    _retry_set = false;   // a wait that began before the outage is over with it, the clock may have wrapped since
    _state = F_WAIT;
    return false;
  }
  if (!ensure(now, session)) return false;
  uint8_t budget = GW_UDP_PER_PASS;
  // sockets take first place by turns, a flood can't starve the other
  WiFiUDP* first = _flip ? _grp : _uni;
  WiFiUDP* second = _flip ? _uni : _grp;
  _flip = !_flip;
  if (first) drain(first, budget, now);
  if (second) drain(second, budget, now);
  return budget == 0;   // the cap was reached: there may be more
}

// buffer = biggest frame, longer is refused not cut
void Feed::drain(WiFiUDP* u, uint8_t& budget, const Now& now) {
  uint8_t buf[radio::FRAME_MAX];
  while (budget) {
    int sz = u->parsePacket();
#if GW_FEED_TWO
    bool empty = sz == 0 && u->emptied();   // off the queue, no frame: counted
#else
    bool empty = false;   // the chips' WiFiUDP gives 0 for none and for empty alike
#endif
    if (sz <= 0 && !empty) return;
    budget--;
    _read++;
    if (empty || (size_t)sz > sizeof(buf)) {
      (void)_t.note_dgram();
    } else if (u->read(buf, (size_t)sz) != sz) {
      (void)_t.note_dgram();   // not all of it came out
    } else {
      (void)_t.ingest(buf, (size_t)sz, MED_UDP, radio::ABSENT_I8, now);
    }
    corium::IgmpRefresh::drop(*u);
  }
}

}
#endif
