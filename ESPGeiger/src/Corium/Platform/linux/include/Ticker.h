/*
  Ticker.h - fired by the main loop (LinuxMain.cpp), no timer interrupt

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
#ifndef CORIUM_LINUX_TICKER_H
#define CORIUM_LINUX_TICKER_H
#include <stdint.h>

class Ticker {
public:
  void attach_ms(uint32_t, void (*cb)()) { ms_cb = cb; }
  void attach(uint32_t, void (*cb)()) { s_cb = cb; }
  static inline void (*ms_cb)() = nullptr;
  static inline void (*s_cb)() = nullptr;
};

#endif
