/*
  DeviceInfo32.h - DeviceInfo, the esp32 half, inline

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
#ifndef CORIUM_DEVICEINFO32_H
#define CORIUM_DEVICEINFO32_H

// Included from DeviceInfo.h
#include <esp_task_wdt.h>
#include "Corium/Platform/Chip.h"
#include "Corium/System/Yield.h"

namespace corium {
namespace DeviceInfo {
  // /info
  inline const char* chipModel()  { return ESP.getChipModel(); }
#if CORIUM_ARDUINO3
  // arduino 3 gives major * 100 + minor, show what 2.0.17 did
  inline uint8_t chipRev() {
    [[maybe_unused]] const uint16_t r = ESP.getChipRevision();
#if defined(CONFIG_IDF_TARGET_ESP32)
    return (uint8_t)(r / 100);
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
    return (uint8_t)(r % 100);
#else
    return 0;
#endif
  }
#else
  inline uint8_t chipRev()        { return ESP.getChipRevision(); }
#endif
  inline const char* sdkVersion() { return ESP.getSdkVersion(); }
  bool efuseMac(uint8_t* out);   // 6 bytes
  bool efuseUser(uint8_t* out, size_t n);   // BLOCK3 from its start

  inline uint32_t hwRandom() { return esp_random(); }

  // Ram left from before boot, used as a seed
  extern uint8_t bootRamBuf[256];   // .noinit
  inline const uint8_t* bootRam(size_t& n) {
    n = sizeof(bootRamBuf);
    return bootRamBuf;
  }
  inline void bootRamSet(const uint8_t* b, size_t n) { memcpy(bootRamBuf, b, n); }

  // raw
  inline uint32_t heapMin() { return ESP.getMinFreeHeap(); }
  inline uint32_t heapMaxBlock() { return ESP.getMaxAllocHeap(); }

  inline uint32_t stackFree() {
    return uxTaskGetStackHighWaterMark(nullptr);   // handlers run on the loop task
  }
  inline uint32_t appMax() { return ESP.getFreeSketchSpace(); }   // the app slot

  float chipTempC();   // die temp, not ambient. The classic esp32 reads high
  extern uint8_t ctWait;
  void chipTempRead();
  // call at 1 Hz
  inline void chipTempSample() {
    if (ctWait) { ctWait--; return; }
    chipTempRead();
  }

  // Just feeds the task wdt, so 5 s from here
  inline void wdtPause() { corium::wdtFeed(); }
  inline void wdtResume() { corium::wdtFeed(); }
}
}  // namespace corium

#endif
