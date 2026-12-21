/*
  UdpBlip.h - OSC over UDP multicast click + stats broadcaster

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
#ifndef UDP_BLIP_H
#define UDP_BLIP_H

#include <stdint.h>
#include <stddef.h>
#include "Corium/Platform/Flash.h"
#include "Corium/Platform/Chip.h"
#include <IPAddress.h>
#include "Corium/Module/Module.h"
#include "BlipPacket.h"

#if CORIUM_ARDUINO3
class NetworkUDP;
typedef NetworkUDP WiFiUDP;   // arduino 3.x
#else
class WiFiUDP;
#endif

#ifndef UDPBLIP_DEFAULT_GROUP
#define UDPBLIP_DEFAULT_GROUP "239.255.86.86"
#endif
#ifndef UDPBLIP_DEFAULT_PORT
#define UDPBLIP_DEFAULT_PORT  57340
#endif
#ifndef UDPBLIP_STATS_INTERVAL_MS
#define UDPBLIP_STATS_INTERVAL_MS 30000UL
#endif
// env every 2nd stats cycle
#define UDPBLIP_ENV_PERIOD_MS (2 * (UDPBLIP_STATS_INTERVAL_MS + 2000UL))
#ifndef UDPBLIP_FAIL_COOLDOWN_MS
#define UDPBLIP_FAIL_COOLDOWN_MS 10000UL
#endif
#ifndef UDPBLIP_STATS_JITTER_MS
#define UDPBLIP_STATS_JITTER_MS 7500UL
#endif
#ifndef UDPBLIP_FAIL_BACKOFF
#define UDPBLIP_FAIL_BACKOFF 8
#endif
// click packets: a token per 50 ms, burst of 5
#ifndef UDPBLIP_CLICK_MIN_INTERVAL_MS
#define UDPBLIP_CLICK_MIN_INTERVAL_MS 50
#endif
#ifndef UDPBLIP_CLICK_BURST_TOKENS
#define UDPBLIP_CLICK_BURST_TOKENS 5
#endif
// most of the running second sent ahead of the committed count, the rest goes with the next second
#ifndef UDPBLIP_LIVE_MAX
#define UDPBLIP_LIVE_MAX (UDPBLIP_CLICK_BURST_TOKENS + 1000 / (UDPBLIP_CLICK_MIN_INTERVAL_MS ? UDPBLIP_CLICK_MIN_INTERVAL_MS : 1))
#endif

// OSC over udp: clicks as they come, rad/hv/sys/env stats each cycle
class UdpBlipModule : public corium::Module {
public:
  static UdpBlipModule& getInstance() {
    static UdpBlipModule instance;
    return instance;
  }
  const char* name() override { return PSTR("udpblip"); }
  bool requiresWifi() override { return true; }
  void begin() override;
  void loop(unsigned long now) override;
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsSaved() override;
  uint8_t displayOrder() override { return 20; }
  size_t statusJson(char* buf, size_t cap) override;
  void notifyClick(unsigned long now_ms) { tryEmitClick(now_ms); }

private:
  UdpBlipModule() {}

  void readPrefs();
  void teardown();
  bool ensureUdp();
  void emitClick(uint32_t count, uint32_t ts_ms);
  bool tryEmitClick(unsigned long now_ms);
  void due(uint32_t at);
  void wake(uint32_t at);
  void schedule(uint32_t now, bool held);
  void emitRad();
  void emitSys();
  void emitEnv();
  void emitHv();
  void sendPacket(const uint8_t* buf, size_t len);
  const char* path(const char* suffix);   // suffix flash
  void announce_mdns();
  void stats(uint32_t now);
  void drain();
  void bind(uint32_t now);

  WiFiUDP*  _udp = nullptr;
  enum : uint8_t { UB_OFF, UB_TELEMETRY, UB_CLICKS };
  uint8_t   _mode = UB_OFF;
  IPAddress _group;
  uint16_t  _port = 0;
  uint16_t  _src_port = 0;
  uint16_t  _mdns_port = 0;   // port announced now, 0 = none
  unsigned long _last_clicks = 0;
  uint32_t      _last_token_ms = 0;
  uint32_t _bound_at_ms = 0;            // wifi session, rebind on change
  uint32_t _stats_at = 0;
  uint32_t _skipped = 0;                // sends not made or failed
  uint32_t _wake_at = 0;                // last dueAt asked
  corium::Deadline _backoff;
  uint16_t _jitter_ms = 0;
  uint8_t       _tokens = UDPBLIP_CLICK_BURST_TOKENS;
  uint8_t   _fail_count = 0;
  bool      _mdns_done = false;
  bool      _sys_phase = false;
  uint8_t   _emit_phase = 0;
  uint8_t   _click_packet[BLIP_CLICK_LEN] = {};
  char      _path[BLIP_ARGS_AT] = {};   // "/espg/<id>/" then the suffix
};

extern UdpBlipModule& udpblip;

#endif
