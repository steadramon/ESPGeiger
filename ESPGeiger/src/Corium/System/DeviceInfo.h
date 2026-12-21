/*
  DeviceInfo.h - Device identity and utility functions.

  Copyright (C) 2025 @steadramon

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
#ifndef CORIUM_DEVICEINFO_H
#define CORIUM_DEVICEINFO_H

#include <Arduino.h>
// Each chip has its own file for the /info extras, random, boot ram, raw heap, stack and wdt
#if defined(ESP8266)
#include "DeviceInfo8266.h"
#elif defined(ESP32)
#include "DeviceInfo32.h"
#else
#include "DeviceInfoHost.h"
#endif

#ifndef GIT_VERSION
#define GIT_VERSION ""
#endif

#include "App/Version.h"
#include "App/AppConfig.h"

#ifndef BUILD_ENV
#define BUILD_ENV "unknown"
#endif

// what people see, BUILD_ENV stays the id
#ifdef CORIUM_LINUX
#include "Corium/Platform/linux/LinuxInfo.h"
#define BUILD_NAME BUILD_ENV " " LX_ARCH
#else
#define BUILD_NAME BUILD_ENV
#endif

#define CHIPID_LEN 6   // low 24 bits, hex

namespace corium {
namespace DeviceInfo {
  void begin();   // Early in setup()
  void factoryReset();

  const char* hostname();
  const char* chipId();
  uint32_t chipHash();   // fnv1a of chipid
  constexpr size_t UA_MAX = sizeof(THING_NAME "/" RELEASE_VERSION " (" GIT_VERSION "; " BUILD_ENV "; )") + CHIPID_LEN;
  void userAgent(char* buf, size_t cap);   // Per request, no buffer kept
  const char* chip();
  const char* board();   // the app's board name, else the chip
  void setBoard(const char* s);   // from setup()
#ifdef CORIUM_BOARD_NAME
  const char* boardName();   // the revision a user sees, nullptr = none
  void setBoardName(const char* s);
#else
  inline const char* boardName() { return nullptr; }
#endif
  const char* friendlyName();
  void setFriendlyName(const char* s);
  inline const char* displayName() {
    const char* fn = friendlyName();
    return (fn && fn[0]) ? fn : hostname();
  }
  const char* mac();
  const char* flashInfo();   // "ef4016 DIO 40MHz"
  PGM_P buildDate();   // one PROGMEM copy
  uint64_t hwId();   // Chip id, efuse mac on esp32

  // /info
  inline uint32_t flashSize()  { return ESP.getFlashChipSize(); }
  inline uint32_t cpuMHz()     { return ESP.getCpuFreqMHz(); }
  inline uint32_t sketchSize() { return ESP.getSketchSize(); }
  inline uint32_t freeSketch() { return ESP.getFreeSketchSpace(); }

  inline __attribute__((always_inline)) uint32_t cycles() { return ESP.getCycleCount(); }
  inline uint32_t heapNow() { return ESP.getFreeHeap(); }   // Raw, freeHeap() is smoothed
  uint32_t heapSize();   // 8266 dram size since the core has no getter, on esp32 free + allocated

  unsigned long uptime();

  char* uptimeString();

  uint32_t freeHeap();

  uint8_t heapFrag();   // %

  uint32_t largestFreeBlock();
  uint32_t largestFreeBlockLow();       // since boot
#ifdef CORIUM_LFB_TAKE
  uint32_t largestFreeBlockLowTake();   // since the last take, only one caller should take it
#endif

  // Sent on the wire, never renumber
  enum ResetReason : uint8_t {
    RR_UNKNOWN    = 0,
    RR_POWER_ON   = 1,
    RR_PIN        = 2,
    RR_RESTART    = 3,
    RR_EXCEPTION  = 4,
    RR_WDT        = 5,
    RR_BROWNOUT   = 6,
    RR_DEEP_SLEEP = 7,
    RR_UPDATE     = 8,   // a restart into other firmware: WebAPI's word, resetReason() never gives it
  };
  uint8_t resetReason();
  uint8_t resetKind();   // From the chip, CrashDump::reset() knows more
  const char* resetText();   // /info text for CrashDump::reset()

  uint32_t fwFingerprint();   // never 0

  void safeRestart(uint32_t delay_ms = 0);

  // false on esp32
  bool resetExc(uint32_t* epc1, uint32_t* excvaddr, uint8_t* exccause,
                uint32_t* epc2 = nullptr, uint32_t* epc3 = nullptr,
                uint32_t* depc = nullptr);
}
}  // namespace corium

#endif
