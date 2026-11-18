/*
  GeigerInput/GmcParse.cpp - GQ GMC serial replies: which counter, how wide a CPM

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
#ifdef EG_SERIAL_GMC

#include "GmcParse.h"
#include "Corium/Platform/Flash.h"

namespace Gmc {

struct Model {
  char    pre[14];   // start of the GETVER text
  uint8_t width;
};

// first match wins. GeigerLog's table is the only source for the 2 byte 500 and 600 Re 1.x rows,
// GQ-RFC1801 says the whole 500/600 family answers 4 bytes. OPEN
static const Model MODELS[] PROGMEM = {
  {"GMC-280",        2},
  {"GMC-300",        2},
  {"GMC-320",        2},
  {"GMC-500Re 1.",   2},
  {"GMC-500",        4},
  {"GMC-510",        4},
  {"GMC-600+Re 1.",  2},
  {"GMC-600",        4},
};

uint8_t ver_width(const uint8_t* b, uint8_t n) {
  if (!b || n < VER_MIN || n > VER_MAX) return 0;
  for (uint8_t i = 0; i < n; i++) {
    if ((b[i] < 0x20 || b[i] > 0x7E) && b[i] != 0) return 0;   // NUL seen inside
  }
  for (uint8_t i = 0; i < sizeof(MODELS) / sizeof(MODELS[0]); i++) {
    Model m;
    memcpy_P(&m, &MODELS[i], sizeof(m));
    uint8_t len = (uint8_t)strlen(m.pre);
    if (n >= len && memcmp(b, m.pre, len) == 0) return m.width;
  }
  return 0;
}

Read cpm_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cpm) {
  if (!b || !cpm || (width != 2 && width != 4)) return R_SHORT;
  if (n < width) return R_SHORT;
  if (n > width) return R_LONG;
  uint32_t v = 0;
  for (uint8_t i = 0; i < width; i++) v = (v << 8) | b[i];
  if (v > MAX_CPM) return R_RANGE;
  *cpm = v;
  return R_OK;
}

}

#endif
