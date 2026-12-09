/*
  IgmpRefresh.cpp - fresh IGMP reports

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
#include "IgmpRefresh.h"

#ifdef ESP32
#include "Wifi.h"
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/netif.h>
#include <lwip/igmp.h>
#include <lwip/tcpip.h>
#include <lwip/sockets.h>
#include <NetworkUdp.h>
#include <ArduinoOTA.h>

namespace corium {
namespace IgmpRefresh {

// Must run on the tcpip thread, igmp_group_list is shared with lwIP
static void report_groups_cb(void* ctx) {
  igmp_report_groups((struct netif*)ctx);
}

// Private members of the core, reached by explicit instantiation
template <class Tag, typename Tag::type M>
struct Reach {
  friend typename Tag::type reach(Tag) { return M; }
};
struct FdTag {
  typedef int NetworkUDP::*type;
  friend type reach(FdTag);
};
template struct Reach<FdTag, &NetworkUDP::udp_server>;
struct OtaTag {
  typedef NetworkUDP ArduinoOTAClass::*type;
  friend type reach(OtaTag);
};
template struct Reach<OtaTag, &ArduinoOTAClass::_udp_ota>;

// 0 an empty datagram was at the head and is taken off, -1 nothing queued, 1 a datagram with bytes
static int pop_empty(NetworkUDP& udp) {
  int fd = udp.*reach(FdTag());
  uint8_t b;
  int got = fd < 0 ? -1 : recv(fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
  if (got == 0) (void)recv(fd, &b, 1, MSG_DONTWAIT);
  return got;
}

bool waiting(NetworkUDP& udp) {
  return pop_empty(udp) >= 0;
}

void otaDrain() {
  NetworkUDP& udp = ArduinoOTA.*reach(OtaTag());
  for (uint8_t i = 0; i < 8 && pop_empty(udp) == 0; i++) {}
}

bool refresh() {
  if (!Wifi::connected) return false;
  esp_netif_t* sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!sta) return false;
  void* nif = esp_netif_get_netif_impl(sta);
  if (!nif) return false;
  tcpip_callback(report_groups_cb, nif);
  return true;
}

}
}  // namespace corium

#else  // not needed off esp32

namespace corium {
namespace IgmpRefresh { bool refresh() { return false; } }
}  // namespace corium

#endif

#ifdef ESP8266
#include "Wifi.h"
#include <lwip/igmp.h>

namespace corium {
namespace IgmpRefresh {

bool join(const IPAddress& group) {
  return igmp_joingroup(Wifi::local_ip, group) == ERR_OK;
}

void leave(const IPAddress& group) {
  (void)igmp_leavegroup(Wifi::local_ip, group);
}

}
}  // namespace corium
#endif
