/*
  Wire.h - no I2C bus: every address answers nack, a read gets nothing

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
#ifndef CORIUM_LINUX_WIRE_H
#define CORIUM_LINUX_WIRE_H
#include <stdint.h>
#include <stddef.h>

// probes find nothing
class TwoWire {
public:
  void begin(int, int) {}
  void begin(int, int, uint8_t) {}
  void pins(int, int) {}
  void begin() {}
  void begin(uint8_t) {}
  void begin(int) {}
  void setClock(uint32_t) {}
  void setClockStretchLimit(uint32_t) {}

  size_t requestFrom(uint8_t, size_t, bool) { return 0; }
  uint8_t requestFrom(uint8_t, uint8_t, uint8_t) { return 0; }
  uint8_t requestFrom(uint8_t, uint8_t) { return 0; }
  uint8_t requestFrom(int, int) { return 0; }
  uint8_t requestFrom(int, int, int) { return 0; }

  void beginTransmission(uint8_t) {}
  void beginTransmission(int) {}
  uint8_t endTransmission(uint8_t) { return 2; }   // nack on the address
  uint8_t endTransmission() { return 2; }

  size_t write(uint8_t) { return 1; }
  size_t write(const uint8_t*, size_t n) { return n; }
  int available() { return 0; }
  int read() { return -1; }
  int peek() { return -1; }
  void flush() {}
  int getWriteError() { return 0; }
  void clearWriteError() {}
};
inline TwoWire Wire;

#endif
