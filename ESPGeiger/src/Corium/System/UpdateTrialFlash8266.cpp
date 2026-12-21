/*
  UpdateTrialFlash8266.cpp - the core's flash for ab_cfg.c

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
#include "UpdateTrial.h"

#if defined(ESP8266) && CORIUM_UPDATE_TRIAL
#include <Arduino.h>
#include "ab_cfg.h"

// whole words, as every caller has them
extern "C" {
int ab_read(uint32_t addr, void* dst, size_t n) { return ESP.flashRead(addr, (uint32_t*)dst, n) ? 0 : 1; }
int ab_write(uint32_t addr, const void* src, size_t n) { return ESP.flashWrite(addr, (const uint32_t*)src, n) ? 0 : 1; }
int ab_erase(uint32_t sector) { return ESP.flashEraseSector(sector) ? 0 : 1; }
}
#endif
