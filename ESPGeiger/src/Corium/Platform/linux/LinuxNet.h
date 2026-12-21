/*
  LinuxNet.h - the host's network as the app sees a link: the interface, its address, its MAC, up or down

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
#ifndef CORIUM_LINUX_NET_H
#define CORIUM_LINUX_NET_H
#include <stddef.h>
#include <stdint.h>

// reads the station's interface, so link lost and back run as on a chip. Sets nothing
class LinuxNet {
  public:
    using Log = void (*)(void* user, const char* msg);   // one line, no newline

    struct Link {
      bool up = false;          // up, carrier and an IPv4 address
      uint8_t ip[4] = {};
      uint8_t mac[6] = {};      // all zero = the interface has none (lo)
      char name[16] = {};       // "eth0"; empty = no interface found
      uint8_t mask[4] = {};     // Info page: netmask, gateway, first nameserver, zero = none
      uint8_t gw[4] = {};
      uint8_t dns[4] = {};
    };

    // test only: null read = the OS's, false = can't read
    struct Src {
      void* user = nullptr;
      bool (*read)(void* user, const char* bind, Link* out) = nullptr;
      int64_t (*mono)(void* user) = nullptr;               // ms
    };

    void hooks(void* user, Log log) { _user = user; _log = log; }
    void source(const Src& s) { _src = s; _have = false; }

    // --bind: an address names the interface that has it; "" or 0.0.0.0 = default route's
    // (no default route: the first one that is up and not loopback)
    void bind(const char* addr);

    // read once a second at most, a change is logged once
    const Link& link();

    static bool osRead(void* user, const char* bind, Link* out);

    // /proc/net/route text: default route's interface (lowest metric, up), false = none
    static bool defaultRoute(const char* text, char* name, size_t cap);

  private:
    void say(const char* fmt, ...) __attribute__((format(printf, 2, 3)));

    void* _user = nullptr;
    Log _log = nullptr;
    Src _src;
    char _bind[48] = {};
    Link _link;
    int64_t _at = 0;
    bool _have = false;
    bool _told = false;
};

#endif
