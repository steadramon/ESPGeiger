/*
  Scratch.h - A heap buffer for one job, given back when the scope ends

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

#ifndef CORIUM_SCRATCH_H
#define CORIUM_SCRATCH_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

namespace corium {

// p is null when there was no room
struct Scratch {
  uint8_t* p;
  explicit Scratch(size_t n) : p((uint8_t*)malloc(n)) {}
  ~Scratch() { free(p); }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
  char* text() const { return (char*)p; }
  // Handed on, the new owner frees it
  uint8_t* give() { uint8_t* r = p; p = nullptr; return r; }
};

}  // namespace corium

#endif
