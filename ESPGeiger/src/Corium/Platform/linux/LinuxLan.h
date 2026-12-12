/*
  LinuxLan.h - is a peer the host or on its LAN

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
#ifndef CORIUM_LINUX_LAN_H
#define CORIUM_LINUX_LAN_H
#include <stdint.h>
#include <string.h>

// a is 16 bytes, an IPv4 as ::ffff:a.b.c.d
// 10/8, 127/8, 172.16/12, 192.168/16, 169.254/16, ::1, fc00::/7, fe80::/10
inline bool lx_lan_src(const uint8_t* a) {
  static const uint8_t v4[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
  if (!memcmp(a, v4, sizeof(v4))) {
    const uint8_t* v = a + 12;
    return v[0] == 10 || v[0] == 127 || (v[0] == 172 && (v[1] & 0xf0) == 16) || (v[0] == 192 && v[1] == 168) || (v[0] == 169 && v[1] == 254);
  }
  static const uint8_t lo[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  return !memcmp(a, lo, sizeof(lo)) || (a[0] & 0xfe) == 0xfc || (a[0] == 0xfe && (a[1] & 0xc0) == 0x80);
}

#endif
