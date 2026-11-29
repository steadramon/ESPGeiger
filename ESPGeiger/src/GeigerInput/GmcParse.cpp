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
#ifdef CORIUM_LINUX

#include "GmcParse.h"
#include "Corium/Platform/Flash.h"

namespace Gmc {

struct Model {
  char    pre[15];   // start of the GETVER text
  uint8_t width;
};

// first match wins. 2 byte 500 and 600+ below fw 2.4: GeigerLog. GQ-RFC1801 says 4. Not seen on hardware. OPEN
static const Model MODELS[] PROGMEM = {
  {"GMC-280",        2},
  {"GMC-300",        2},
  {"GMC-320",        2},
  {"GMC-500Re 1.",   2},
  {"GMC-500",        4},
  {"GMC-510",        4},
  {"GMC-600+Re 1.",  2},
  {"GMC-600+Re 2.0", 2},
  {"GMC-600+Re 2.1", 2},
  {"GMC-600+Re 2.2", 2},
  {"GMC-600+Re 2.3", 2},
  {"GMC-600",        4},
  {"GMC-800",        4},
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

Take width_take(uint8_t n, uint8_t* w, uint8_t* cand, bool* lock) {
  if (n != 2 && n != 4) return T_BAD;
  bool same = *cand == n;
  *cand = n;
  if (n == *w) {
    *lock |= same;
    return T_USE;
  }
  if (*lock) return T_BAD;
  if (!same) return T_WAIT;
  *w = n;
  *lock = true;
  return T_ADOPT;
}

// exact length, big endian
static Read be_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* v) {
  if (!b || (width != 2 && width != 4)) return R_SHORT;
  if (n < width) return R_SHORT;
  if (n > width) return R_LONG;
  uint32_t x = 0;
  for (uint8_t i = 0; i < width; i++) x = (x << 8) | b[i];
  *v = x;
  return R_OK;
}

Read cpm_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cpm) {
  uint32_t v;
  Read r = !cpm ? R_SHORT : be_of(b, n, width, &v);
  if (r != R_OK) return r;
  if (width == 4 && v > MAX_CPM) return R_RANGE;
  *cpm = v;
  return R_OK;
}

Read cps_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cps) {
  uint32_t v;
  Read r = !cps ? R_SHORT : be_of(b, n, width, &v);
  if (r != R_OK) return r;
  if (width == 2) v &= 0x3FFF;
  else if (v > MAX_CPS) return R_RANGE;
  *cps = v;
  return R_OK;
}

}

#endif
