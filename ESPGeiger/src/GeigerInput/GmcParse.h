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
// Compiled with the GMC serial type only (EG_SERIAL_GMC)

#ifndef GEIGER_GMC_PARSE_H
#define GEIGER_GMC_PARSE_H

#include <stdint.h>

namespace Gmc {

// cpm above this is a fault, as gqgmctomqtt has it. OPEN: fault or clamp
static const uint32_t MAX_CPM = 5000;

// GETVER replies taken: RFC1201 sends 14, a GMC-500+ 15. A half reply is not one
static const uint8_t VER_MIN = 14;
static const uint8_t VER_MAX = 24;

enum Read : uint8_t { R_OK, R_SHORT, R_LONG, R_RANGE };

// GETVER reply: bytes a GETCPM reply has, 2 (RFC1201) or 4 (RFC1801), 0 if not a GMC we know
uint8_t ver_width(const uint8_t* b, uint8_t n);

// GETCPM reply, big endian: exactly width bytes, cpm 0..MAX_CPM
Read cpm_of(const uint8_t* b, uint8_t n, uint8_t width, uint32_t* cpm);

}

#endif
