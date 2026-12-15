/*
  BoardId.h - the serial and name burned into the board.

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
#ifndef BOARDID_H
#define BOARDID_H

#include <stddef.h>
#include <stdint.h>

namespace BoardId {
  // eFuse BLOCK3: format, rev, flags, number (2, LE), name, crc
  constexpr size_t NAME_LEN = 19;
  constexpr size_t REC_LEN = 5 + NAME_LEN + 1;
  constexpr uint8_t FORMAT = 1;

  enum Rev : uint8_t { PROTO = 1, V1 = 2 };

  struct Rec {
    uint8_t rev;
    uint16_t num;
    char name[NAME_LEN + 1];   // empty = none
  };

  constexpr size_t PREFIX = 5;   // "HW32-"
  constexpr size_t TEXT_MAX = sizeof("HW32-V1-65535 ()") + NAME_LEN;

  bool parse(const uint8_t raw[REC_LEN], Rec* r);   // false = blank or damaged
  bool read(Rec* r);   // from the chip
  void text(const Rec& r, char out[TEXT_MAX], bool dash = false);   // HW32-P07 (Name), or HW32-P07 - Name
}

#endif
