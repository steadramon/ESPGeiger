/*
  GeigerInput/GmcParse.h - GQ GMC serial replies: which counter, how wide a CPM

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

// Replies have no framing, only their length tells them apart

#ifndef GEIGER_GMC_PARSE_H
#define GEIGER_GMC_PARSE_H

#include <stdint.h>
#include "SerialParse.h"

namespace Gmc {

// GQ states no maximum. 2 bytes: any value (cpm 16 bit, cps 14 bit)
// 4 bytes: serial input ceiling, over it is a garbled frame (0xFFFFFFFF)
static const uint32_t MAX_CPM = SerialFormat::SERIAL_MAX_COUNT;
static const uint32_t MAX_CPS = MAX_CPM / 60;

// GETVER lengths: RFC1201 sends 14, a GMC-500+ 15, a GMC-800 13
// (GQTERM/SFGL14 both name it; RFC1801 states no fixed length)
static const uint8_t VER_MIN = 13;
static const uint8_t VER_MAX = 24;

enum Read : uint8_t { R_OK, R_SHORT, R_LONG, R_RANGE };

// GETVER reply to count width, 2 (RFC1201) or 4 (RFC1801), 0 if not a known GMC
// Only a start, the unit's replies decide: see width_take
uint8_t ver_width(const uint8_t* b, uint8_t n);

// *w table width, *cand last reply length, *lock set when two in a row matched
// table length used. Another waits (no fault), twice in a row it becomes the width (T_ADOPT)
// A locked width stays. Not 2 or 4 is bad
enum Take : uint8_t { T_USE, T_WAIT, T_BAD, T_ADOPT };
Take width_take(uint8_t n, uint8_t* w, uint8_t* cand, bool* lock);

// GETCPM reply, big endian: exactly width bytes; 4 bytes 0..MAX_CPM
Read cpm_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cpm);

// GETCPS reply: exactly width bytes; 2 bytes low 14 bits (RFC1201 style, GeigerLog masks 0x3FFF), 4 bytes 0..MAX_CPS
Read cps_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cps);

}

#endif
