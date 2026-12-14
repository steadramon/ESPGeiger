/*
  LinuxMain.h - what LinuxMain.cpp gives a build that wraps it: the one hook a test build fills, and the exit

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
#ifndef CORIUM_LINUX_MAIN_H
#define CORIUM_LINUX_MAIN_H
#include <stddef.h>
#include <stdint.h>

// app side of the loop, AppHooks.cpp
uint32_t lx_app_due(uint32_t now);        // ms to the input's deadline, UINT32_MAX = none
void lx_app_wake();                       // tty or datagram has data: input pass now
void lx_app_woke();                       // pass done
void lx_app_counts(char* b, size_t n);    // counts for the minute line

// test builds fill this in a strong lx_hooks()
struct LinuxHooks {
  bool (*option)(int argc, char** argv, int* i) = nullptr;   // unknown option; true = taken, *i on its last word
  void (*start)() = nullptr;                                 // before setup()
  void (*second)() = nullptr;                                // each second
  int64_t (*wall_ms)() = nullptr;                            // wall ms, instead of the OS's
};
void lx_hooks(LinuxHooks& h);
class LinuxClock;
class LinuxNet;
LinuxClock& lx_clock();   // clock and link
LinuxNet& lx_net();
const char* lx_data_dir();   // --data-dir
void lx_exit(int code);   // flush, close data dir, no destructors

#ifdef CORIUM_LINUX_STATION
// counter options, GeigerPrefs.cpp; false = unknown or bad value
bool lx_app_opt(const char* option, const char* value);
const char* lx_opt_tty();   // --geiger-tty, nullptr = not given
uint32_t lx_opt_baud();     // --geiger-baud, 0 = not given
// tty copied (nullptr = none), baud 0 = the type's own
void lx_gser_set(const char* tty, uint32_t baud);
// no port named: find() asked before every open
void lx_gser_find(bool (*find)(char* path, size_t cap), const char* where);
bool lx_gser_held();   // last open refused, another program has it
#endif

#endif
