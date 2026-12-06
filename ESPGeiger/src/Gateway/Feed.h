/*
  Feed.h - The gateway's UDP frame feed: one datagram is one frame, into the one ingest.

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

#ifndef GW_FEED_H
#define GW_FEED_H

#include <stddef.h>
#include <stdint.h>

#ifdef ESPG_GATEWAY

#include "Corium/Platform/Chip.h"
#include "Corium/System/Retry.h"
#include "GwTable.h"
#include "Corium/Net/IgmpRefresh.h"
#include <IPAddress.h>

#if CORIUM_ARDUINO3
class NetworkUDP;
typedef NetworkUDP WiFiUDP;   // arduino 3.x
#else
class WiFiUDP;
#endif

// 1 = linux WiFiUDP: unicast and group are two sockets (one if --bind is every address),
// empty datagram told from none. 0 = the chips' one socket for both
#ifndef GW_FEED_TWO
#ifdef CORIUM_LINUX
#define GW_FEED_TWO 1
#else
#define GW_FEED_TWO 0
#endif
#endif

namespace gw {

class Feed {
public:
  enum State : uint8_t { F_OFF, F_WAIT, F_BOUND, F_FAILED };
  enum Err : uint8_t { E_NONE, E_MEM, E_BIND };

  explicit Feed(Table& t) : _t(t) {}
  ~Feed() { close(); }
  Feed(const Feed&) = delete;
  Feed& operator=(const Feed&) = delete;

  // from prefs, a change closes the socket
  void configure(bool on, uint16_t port);
  // at most GW_UDP_PER_PASS. session changes per connect (the group is lost).
  // true = more waiting, ask again
  bool loop(const Now& now, bool link, uint32_t session);
  // A clean stop: the socket is closed and stays so
  void stop();

  State state() const { return _state; }
  Err err() const { return _err; }
  bool on() const { return _on; }
  uint16_t port() const { return _port; }
  // false = group not joined, unicast still comes. Retry every GW_UDP_RETRY_MS
  bool group_ok() const { return _group_ok; }
  // why not, for /outputs. "" when joined
  const char* group_why() const;
  // sockets open: 2 where the unicast address and the group each have one, 1 where one takes both, 0 closed
  uint8_t sockets() const { return (_grp ? 1 : 0) + (_uni ? 1 : 0); }
  uint32_t datagrams() const { return _read; }
  uint32_t rebinds() const { return _rebinds; }
  uint32_t bind_fails() const { return _bind_fails; }

private:
  void close();
  bool open();
  bool join_group();
  bool gate_open(const Now& now) const { return _retry.due(now.ms); }
  void group_wait(const Now& now);
  bool ensure(const Now& now, uint32_t session);
  void drain(WiFiUDP* u, uint8_t& budget, const Now& now);

  Table& _t;
  WiFiUDP* _grp = nullptr;   // the group's, or the one socket
  WiFiUDP* _uni = nullptr;   // GW_FEED_TWO: the unicast one
  corium::IgmpRefresh::Join _join;
  State _state = F_OFF;
  Err _err = E_NONE;
  bool _on = false;
  bool _stopped = false;
  bool _group_ok = false;
  bool _flip = false;
  uint16_t _port = GW_UDP_PORT;
  uint32_t _session = 0;
  corium::Retry _retry;   // a failed bind or join, GW_UDP_RETRY_MS on
  uint32_t _read = 0, _rebinds = 0, _bind_fails = 0;
};

}

#endif
#endif
