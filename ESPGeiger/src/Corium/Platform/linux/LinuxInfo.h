/*
  LinuxInfo.h - what the Info and About pages say about the host a Linux station runs on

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
#ifndef CORIUM_LINUX_INFO_H
#define CORIUM_LINUX_INFO_H
#include <stddef.h>
#include <stdint.h>

// as the packages are named
#if defined(__x86_64__)
#define LX_ARCH "amd64"
#elif defined(__aarch64__)
#define LX_ARCH "arm64"
#else
#define LX_ARCH "other"
#endif

class EGHttpResponse;
class EGJson;

// best effort: no value, no row
uint32_t lx_cpu_mhz();                            // 0 = unknown
uint32_t lx_resident_bytes();
uint32_t lx_cpu_permille();                       // one core since the last call, unclamped
bool lx_disk(uint64_t* used, uint64_t* total);    // volume of the data dir
void lx_info_rows(EGHttpResponse& res);           // System table rows
void lx_about_json(EGJson& j);

#endif
