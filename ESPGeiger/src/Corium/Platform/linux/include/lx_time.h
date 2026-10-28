/*
  lx_time.h - the app's time(NULL) is the OS wall clock, plus the step a test asks for (LinuxMain.cpp)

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
#ifndef CORIUM_LINUX_TIME_H
#define CORIUM_LINUX_TIME_H

// forced in front of every file (build.sh): the system headers first, then the call is ours. A function-like macro, so only
// system headers first: <ctime> undefines time, and only time(x) calls change
#include <time.h>
#include <sys/time.h>
#ifdef __cplusplus
#include <ctime>
#include <chrono>
#include <thread>
#include <mutex>
#include <string>
#include <functional>
#include <memory>
#include <atomic>
time_t lx_time(time_t* t);
#endif
#define time(t) lx_time(t)

#endif
