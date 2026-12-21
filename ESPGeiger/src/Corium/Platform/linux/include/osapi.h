/*
  osapi.h - os_timer for Reactor: 1 ms and 1 s slots, fired by the main loop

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
#ifndef CORIUM_LINUX_OSAPI_H
#define CORIUM_LINUX_OSAPI_H
#include <stdint.h>
#include "Ticker.h"
struct os_timer_t { void (*fn)(void*); void* arg; };
inline os_timer_t* lx_os_slot(uint32_t ms) { static os_timer_t t[2]; return &t[ms == 1 ? 0 : 1]; }
inline void os_timer_setfn(os_timer_t* t, void (*fn)(void*), void* arg) { t->fn = fn; t->arg = arg; }
inline void os_timer_arm(os_timer_t* t, uint32_t ms, bool) {
  *lx_os_slot(ms) = *t;
  if (ms == 1) Ticker::ms_cb = [] { os_timer_t* x = lx_os_slot(1); x->fn(x->arg); };
  else Ticker::s_cb = [] { os_timer_t* x = lx_os_slot(1000); x->fn(x->arg); };
}
#endif
