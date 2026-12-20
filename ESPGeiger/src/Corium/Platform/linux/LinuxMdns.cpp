/*
  LinuxMdns.cpp - <hostname>.local answers on the LAN, the name only (no services)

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
#ifdef CORIUM_LINUX

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/Lifecycle.h"
#include "LinuxLan.h"
#include "LinuxMdns.h"

namespace {
constexpr uint16_t MDNS_PORT = 5353;
constexpr uint32_t PASS_MS = 50, GAP_MS = 1000, RETRY_MS = 10000;
constexpr uint8_t PER_PASS = 4, ANNOUNCES = 2;

class LxMdns : public corium::Module {
public:
  const char* name() override { return PSTR("mdns"); }
  uint8_t displayOrder() override { return 0; }
  void begin() override {
    if (!lx_mdns_name(corium::DeviceInfo::hostname(), &_me)) return;
    corium::Registry::every(this, PASS_MS);
    static bool listening = false;
    if (listening) return;
    listening = corium::Lifecycle::on([](corium::Lifecycle::Event e) {
      if (e == corium::Lifecycle::SHUTDOWN) mdns().bye();
    });
  }
  void loop(unsigned long ms) override {
    const uint32_t now = (uint32_t)ms;
    IPAddress a = WiFi.localIP();
    const uint8_t ip[4] = {a[0], a[1], a[2], a[3]};
    if (!WiFi.isConnected()) {
      shut();
      return;
    }
    if (!_open) {
      if (!corium::reachedMax(now, _retry, RETRY_MS)) return;
      if (!open()) {
        _retry = now + RETRY_MS;
        return;
      }
    }
    if (memcmp(ip, _ip, 4)) {
      memcpy(_ip, ip, 4);
      _left = ANNOUNCES;
      _at = now;
    }
    if (_left && corium::reached(now, _at)) {
      say(LX_MDNS_TTL, now);
      _left--;
      _at = now + GAP_MS;
    }
    for (uint8_t i = 0; i < PER_PASS && _udp.parsePacket() > 0; i++) heard(now);
  }
  void bye() {
    if (_open) say(0, 0);
    shut();
  }
  static LxMdns& mdns();

private:
  CORIUM_NODISCARD bool open() {
    if (!_udp.beginMulticast(IPAddress(224, 0, 0, 251), MDNS_PORT)) {
      if (!_said) corium::Log::console(PSTR("mDNS: Can't listen on :%u"), (unsigned)MDNS_PORT);
      _said = true;
      return false;
    }
    _open = true;
    _said = false;
    corium::Log::console(PSTR("mDNS: %s.local"), corium::DeviceInfo::hostname());
    return true;
  }
  void shut() {
    if (!_open) return;
    _udp.stop();
    _open = false;
    memset(_ip, 0, sizeof(_ip));
    _left = 0;
  }
  // to the group
  void say(uint32_t ttl, uint32_t now) {
    uint8_t out[LX_MDNS_NAME_MAX + 32];
    size_t n = lx_mdns_reply(out, sizeof(out), _me, _ip, ttl, nullptr);
    if (!n || !_udp.beginPacketMulticast(IPAddress(224, 0, 0, 251), MDNS_PORT, IPAddress(), 255)) return;
    _udp.write(out, n);
    (void)_udp.endPacket();
    _quiet = now + GAP_MS;
  }
  void heard(uint32_t now) {
    uint8_t in[1500];
    int n = _udp.read(in, sizeof(in));
    IPAddress from = _udp.remoteIP();
    uint16_t port = _udp.remotePort();
    const uint8_t src[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, from[0], from[1], from[2], from[3]};
    if (n < 12 || !port || !lx_lan_src(src)) return;
    LxMdnsAsk ask;
    if (!lx_mdns_ask(in, (size_t)n, _me, &ask)) return;
    if (port == MDNS_PORT) {
      if (corium::reachedMax(now, _quiet, GAP_MS)) say(LX_MDNS_TTL, now);   // once a second to the group
      return;
    }
    uint8_t out[2 * LX_MDNS_NAME_MAX + 32];   // legacy: asker's port, id and question back
    size_t len = lx_mdns_reply(out, sizeof(out), _me, _ip, LX_MDNS_TTL, &ask);
    if (!len || !_udp.beginPacket(from, port)) return;
    _udp.write(out, len);
    (void)_udp.endPacket();
  }

  WiFiUDP _udp;
  LxMdnsName _me;
  uint8_t _ip[4] = {};
  uint32_t _at = 0, _retry = 0, _quiet = 0;
  uint8_t _left = 0;
  bool _open = false, _said = false;
};

LxMdns lxmdns;
LxMdns& LxMdns::mdns() { return lxmdns; }
CORIUM_REGISTER_MODULE(lxmdns)
}  // namespace

#endif
