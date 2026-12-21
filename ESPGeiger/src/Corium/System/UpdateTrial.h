/*
  UpdateTrial.h - a new image gets a few boots to prove itself, else the last one comes back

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
#ifndef CORIUM_UPDATETRIAL_H
#define CORIUM_UPDATETRIAL_H

#include <stddef.h>
#include <stdint.h>
#include "App/AppConfig.h"
#include "Corium/Platform/Flash.h"

// where the chip goes back to the last image: 8266 eboot, esp32 otadata
#ifndef CORIUM_UPDATE_TRIAL
#if (defined(ESP8266) || defined(ESP32)) && !defined(NATIVE_TEST)
#define CORIUM_UPDATE_TRIAL 1
#else
#define CORIUM_UPDATE_TRIAL 0
#endif
#endif

#ifndef CORIUM_TRIAL_BOOTS
#define CORIUM_TRIAL_BOOTS 3   // BootGuard's crashes to safe mode
#endif
#ifndef CORIUM_TRIAL_MIN
#define CORIUM_TRIAL_MIN 10   // fw.trial default: minutes up, network steady, before a new image is kept
#endif
#ifndef CORIUM_TRIAL_GRACE_MS
#define CORIUM_TRIAL_GRACE_MS 300000   // past the trial and not kept, restart for another
#endif
#ifndef CORIUM_TRIAL_STEP_MS
#define CORIUM_TRIAL_STEP_MS 250   // the last-good copy, a sector a step
#endif
#ifndef CORIUM_TRIAL_HOLD_UPLOAD
#define CORIUM_TRIAL_HOLD_UPLOAD 0   // 1 = no upload all trial, safe mode excepted. 0 = only while the way back is written
#endif

namespace corium {
namespace UpdateTrial {

#if CORIUM_UPDATE_TRIAL
// After BootGuard::onBoot. Out of trials it goes back to the previous image and restarts
void begin();
// BootGuard's lived point
void lived();
// Up and steady this long, from fw.trial. Once the modules have begun
uint32_t trialS();
// Up and steady for trialS: the image on trial is kept
void proven();
// The image the last trial rolled back from, 0 = none
uint32_t rolledFrom();
// This boot is the trial of a new image, not confirmed yet
bool armed();
// trial running, or last-good copy not saved yet: no new image now
bool busy();
// Called when this image is confirmed, or lived with nothing on trial
void onConfirmed(void (*fn)());
// nullptr = this update can be taken. head is the first bytes of the image, n may be 0
PGM_P refuses(const uint8_t* head, size_t n, uint32_t size);
#else
inline void begin() {}
inline void lived() {}
inline uint32_t trialS() { return 0; }
inline void proven() {}
inline uint32_t rolledFrom() { return 0; }
inline bool armed() { return false; }
inline bool busy() { return false; }
inline void onConfirmed(void (*)()) {}
inline PGM_P refuses(const uint8_t*, size_t, uint32_t) { return nullptr; }
#endif

}
}  // namespace corium

#endif
