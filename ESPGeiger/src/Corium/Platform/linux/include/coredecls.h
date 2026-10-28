/*
  coredecls.h - the 8266 core's crc32 and the time callback, the two things the app takes from it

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
#ifndef CORIUM_LINUX_COREDECLS_H
#define CORIUM_LINUX_COREDECLS_H
#include <stdint.h>
#include <stddef.h>

// same polynomial as the core's
inline uint32_t crc32(const void* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
  const uint8_t* p = (const uint8_t*)data;
  while (len--) {
    crc ^= *p++;
    for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// sync is told by LinuxMain.cpp
template <class F> inline void settimeofday_cb(F) {}

#endif
