/*
  LinuxNet.cpp - the host's network link: getifaddrs and the default route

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

#include "LinuxNet.h"
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef __linux__
#include <netpacket/packet.h>
#else
#include <net/if_dl.h>
#endif

namespace {

int64_t mono_ms() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// the interface that has this address
bool owner_of(ifaddrs* all, const uint8_t want[4], char* name, size_t cap) {
  for (ifaddrs* a = all; a; a = a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
    if (memcmp(&((sockaddr_in*)a->ifa_addr)->sin_addr, want, 4) == 0) {
      snprintf(name, cap, "%s", a->ifa_name);
      return true;
    }
  }
  return false;
}

bool first_running(ifaddrs* all, char* name, size_t cap) {
  for (ifaddrs* a = all; a; a = a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || (a->ifa_flags & IFF_LOOPBACK)) continue;
    if ((a->ifa_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING)) continue;
    snprintf(name, cap, "%s", a->ifa_name);
    return true;
  }
  return false;
}

#ifdef __linux__
// gateway: /proc/net/route is host order hex, octet one is the low byte
// dns: first IPv4 nameserver, Info page only
void fill_route_dns(LinuxNet::Link* l) {
  if (FILE* f = fopen("/proc/net/route", "r")) {
    char line[160];
    while (fgets(line, sizeof(line), f)) {
      char ifn[32];
      unsigned dest, gw, flags;
      if (sscanf(line, "%31s %x %x %x", ifn, &dest, &gw, &flags) == 4 && dest == 0 && (flags & 1) && !strcmp(ifn, l->name)) {
        for (int i = 0; i < 4; i++) l->gw[i] = (uint8_t)(gw >> (8 * i));
        break;
      }
    }
    fclose(f);
  }
  if (FILE* f = fopen("/etc/resolv.conf", "r")) {
    char line[160];
    while (fgets(line, sizeof(line), f)) {
      char a[48];
      uint8_t b[4];
      if (sscanf(line, "nameserver %47s", a) == 1 && inet_pton(AF_INET, a, b) == 1) {
        memcpy(l->dns, b, 4);
        break;
      }
    }
    fclose(f);
  }
}
#endif

// --bind address, else default route, else first one up
bool pick_name(ifaddrs* all, const char* bind, char* name, size_t cap) {
  uint8_t want[4] = {};
  if (bind && *bind && inet_pton(AF_INET, bind, want) == 1 && (want[0] | want[1] | want[2] | want[3])) return owner_of(all, want, name, cap);
  bool found = false;
#ifdef __linux__
  char route[4096] = {};
  if (FILE* f = fopen("/proc/net/route", "r")) {
    const size_t n = fread(route, 1, sizeof(route) - 1, f);
    route[n] = 0;
    fclose(f);
    found = LinuxNet::defaultRoute(route, name, cap);
  }
#endif
  return found || first_running(all, name, cap);
}

// first IPv4 only
void fill_link(ifaddrs* all, const char* name, LinuxNet::Link* l) {
  bool has_ip = false;
  unsigned flags = 0;
  for (ifaddrs* a = all; a; a = a->ifa_next) {
    if (strcmp(a->ifa_name, name) != 0 || !a->ifa_addr) continue;
    flags = a->ifa_flags;
    if (a->ifa_addr->sa_family == AF_INET && !has_ip) {
      memcpy(l->ip, &((sockaddr_in*)a->ifa_addr)->sin_addr, 4);
      if (a->ifa_netmask) memcpy(l->mask, &((sockaddr_in*)a->ifa_netmask)->sin_addr, 4);
      has_ip = true;
    }
#ifdef __linux__
    else if (a->ifa_addr->sa_family == AF_PACKET && ((sockaddr_ll*)a->ifa_addr)->sll_halen == 6) memcpy(l->mac, ((sockaddr_ll*)a->ifa_addr)->sll_addr, 6);
#else
    else if (a->ifa_addr->sa_family == AF_LINK && ((sockaddr_dl*)a->ifa_addr)->sdl_alen == 6) memcpy(l->mac, LLADDR((sockaddr_dl*)a->ifa_addr), 6);
#endif
  }
  l->up = has_ip && (flags & (IFF_UP | IFF_RUNNING)) == (IFF_UP | IFF_RUNNING);
#ifdef __linux__
  if (l->up) fill_route_dns(l);
#endif
}

}  // namespace

bool LinuxNet::osRead(void*, const char* bind, Link* out) {
  ifaddrs* all = nullptr;
  if (getifaddrs(&all) != 0) return false;
  Link l;
  char name[sizeof(l.name)] = {};
  if (pick_name(all, bind, name, sizeof(name))) {
    snprintf(l.name, sizeof(l.name), "%s", name);
    fill_link(all, name, &l);
  }
  freeifaddrs(all);
  *out = l;
  return true;
}

bool LinuxNet::defaultRoute(const char* text, char* name, size_t cap) {
  // Iface Destination Gateway Flags RefCnt Use Metric Mask ... , a header line first
  bool have = false;
  long best = 0;
  const char* p = text;
  while (p && *p) {
    const char* nl = strchr(p, '\n');
    char line[160];
    const size_t n = nl ? (size_t)(nl - p) : strlen(p);
    if (n < sizeof(line)) {
      memcpy(line, p, n);
      line[n] = 0;
      char ifn[32];
      unsigned dest, gw, flags;
      long metric;
      if (sscanf(line, "%31s %x %x %x %*d %*d %ld", ifn, &dest, &gw, &flags, &metric) == 5 && dest == 0 && (flags & 1) && (!have || metric < best)) {
        have = true;
        best = metric;
        snprintf(name, cap, "%s", ifn);
      }
    }
    p = nl ? nl + 1 : nullptr;
  }
  return have;
}

void LinuxNet::bind(const char* addr) {
  snprintf(_bind, sizeof(_bind), "%s", addr ? addr : "");
  _have = false;
}

void LinuxNet::say(const char* fmt, ...) {
  if (!_log) return;
  char b[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  _log(_user, b);
}

const LinuxNet::Link& LinuxNet::link() {
  const int64_t now = _src.mono ? _src.mono(_src.user) : mono_ms();
  if (_have && now - _at < 1000 && now >= _at) return _link;
  _at = now;
  Link l;
  const bool ok = _src.read ? _src.read(_src.user, _bind, &l) : osRead(nullptr, _bind, &l);
  _have = true;
  if (!ok) return _link;   // can't read: the last answer stands
  const bool changed = !_told || l.up != _link.up || strcmp(l.name, _link.name) != 0 || memcmp(l.ip, _link.ip, 4) != 0;
  _link = l;
  if (changed) {
    _told = true;
    if (!l.name[0]) say("net: no interface for %s", _bind[0] ? _bind : "the default route");
    else if (l.up) say("net: %s up, %u.%u.%u.%u", l.name, l.ip[0], l.ip[1], l.ip[2], l.ip[3]);
    else say("net: %s down", l.name);
  }
  return _link;
}

#endif
