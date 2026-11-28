/*
  Crc16.h - CRC-16/CCITT-FALSE, a bit at a time.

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

#ifndef CORIUM_CRC16_H
#define CORIUM_CRC16_H

#include <stddef.h>
#include <stdint.h>

static constexpr uint16_t CRC16_POLY = 0x1021;
static constexpr uint16_t CRC16_INIT = 0xFFFF;

// No reflection, no final xor. Pass a crc to carry on from it
inline __attribute__((noinline)) uint16_t crc16(const uint8_t* p, size_t len, uint16_t crc = CRC16_INIT) {
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)p[i] << 8;
    for (int j = 0; j < 8; j++) {
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ CRC16_POLY) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

#endif
