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
#include <stdint.h>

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

#endif
