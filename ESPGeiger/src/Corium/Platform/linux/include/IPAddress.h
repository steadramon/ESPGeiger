/*
  IPAddress.h - the app's IPAddress for a Linux process: four bytes, no lwIP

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
#ifndef CORIUM_LINUX_IPADDRESS_H
#define CORIUM_LINUX_IPADDRESS_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <WString.h>

// as the core's: first octet is the low byte
class IPAddress {
  public:
    IPAddress() {}
    IPAddress(uint32_t a)      { _a = a; }
    IPAddress(unsigned long a) { _a = (uint32_t)a; }
    IPAddress(int a)           { _a = (uint32_t)a; }
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { _b[0] = a; _b[1] = b; _b[2] = c; _b[3] = d; }

    operator uint32_t() const { return _a; }
    bool isSet() const { return _a != 0; }
    void clear() { _a = 0; }
    uint8_t operator[](int i) const { return _b[i & 3]; }
    bool operator==(const IPAddress& o) const { return _a == o._a; }
    bool operator!=(const IPAddress& o) const { return _a != o._a; }

    bool fromString(const char* s) {
      unsigned a, b, c, d; char t;
      if (!s || sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &t) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
      _b[0] = (uint8_t)a; _b[1] = (uint8_t)b; _b[2] = (uint8_t)c; _b[3] = (uint8_t)d;
      return true;
    }

    String toString() const {
      char b[16];
      snprintf(b, sizeof(b), "%u.%u.%u.%u", _b[0], _b[1], _b[2], _b[3]);
      return String(b);
    }

  private:
    union {
      uint32_t _a = 0;
      uint8_t _b[4];
    };
};

#endif
