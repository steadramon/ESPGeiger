/*
  DeviceInfoLinux.cpp - DeviceInfo's chip half for a process, next to DeviceInfo8266.cpp and DeviceInfo32.cpp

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
#if defined(CORIUM_LINUX) && !defined(ESP8266) && !defined(ESP32)
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/DeviceInfoChip.h"
#include "Corium/System/CrashDump.h"
#include "Corium/Net/WifiSetup.h"

uint8_t corium::DeviceInfo::bootRamBuf[256];   // zero, seed is hwRandom
extern "C" void* umm_last_fail_alloc_addr = nullptr;   // nothing sets it here

uint32_t corium::DeviceInfo::heapSize() { return lx_heap_budget(); }   // no arena

const char* corium::DeviceInfo::chip() { return "Linux"; }

uint32_t corium::DeviceInfo::Chip::id() { return ESP.getChipId(); }   // MAC, else machine id, else random

void corium::DeviceInfo::Chip::flashText(char* buf, size_t cap) { snprintf_P(buf, cap, PSTR("none")); }

void corium::DeviceInfo::Chip::macText(char* buf, size_t cap) {
  strlcpy(buf, corium::Wifi::macStr().c_str(), cap);
}

uint8_t corium::DeviceInfo::Chip::heapRead(uint32_t* lfb) {
  *lfb = ESP.getMaxFreeBlockSize();
  return 0;
}

// every start is a power on
static const corium::DeviceInfo::Chip::ResetRow RESETS[] PROGMEM = {
  {0, corium::DeviceInfo::RR_POWER_ON, corium::CrashDump::K_POWER_ON},
};

const corium::DeviceInfo::Chip::ResetRow* corium::DeviceInfo::Chip::resets(size_t* n) {
  *n = sizeof(RESETS) / sizeof(RESETS[0]);
  return RESETS;
}

uint32_t corium::DeviceInfo::Chip::resetCause() { return 0; }

bool corium::DeviceInfo::resetExc(uint32_t*, uint32_t*, uint8_t*, uint32_t*, uint32_t*, uint32_t*) { return false; }
#endif
