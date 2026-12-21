/*
  BoardId.cpp - the serial and name burned into the board.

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
#include "App/AppConfig.h"
#ifdef ESPGEIGER_HW32
#include "App/BoardId.h"
#include "Corium/System/DeviceInfo.h"
#include <stdio.h>
#include <string.h>

// poly 07 from 0xFF, so a blank block fails
static uint8_t crc8(const uint8_t* d, size_t n) {
  uint8_t c = 0xFF;
  while (n--) {
    c ^= *d++;
    for (uint8_t b = 0; b < 8; b++) c = (uint8_t)(c & 0x80 ? (c << 1) ^ 0x07 : c << 1);
  }
  return c;
}

// printable, then zeros to the end
static bool name_ok(const uint8_t* s) {
  size_t n = 0;
  while (n < BoardId::NAME_LEN && s[n] >= ' ' && s[n] <= '~') n++;
  while (n < BoardId::NAME_LEN && !s[n]) n++;
  return n == BoardId::NAME_LEN;
}

bool BoardId::parse(const uint8_t raw[REC_LEN], Rec* r) {
  if (raw[0] != FORMAT || !raw[1]) return false;
  if (crc8(raw, REC_LEN - 1) != raw[REC_LEN - 1] || !name_ok(raw + 5)) return false;
  r->rev = raw[1];
  r->num = (uint16_t)(raw[3] | raw[4] << 8);
  memcpy(r->name, raw + 5, NAME_LEN);
  r->name[NAME_LEN] = '\0';
  return true;
}

bool BoardId::read(Rec* r) {
  uint8_t raw[REC_LEN];
  return corium::DeviceInfo::efuseUser(raw, sizeof(raw)) && parse(raw, r);
}

void BoardId::text(const Rec& r, char out[TEXT_MAX], bool dash) {
  const char* fmt = r.rev == PROTO ? "HW32-P%02u" : r.rev == V1 ? "HW32-V1-%04u" : "HW32-%u";
  int n = snprintf(out, TEXT_MAX, fmt, (unsigned)r.num);
  if (r.name[0]) snprintf(out + n, TEXT_MAX - n, dash ? " - %s" : " (%s)", r.name);
}
#endif
