/*
  UpdateTrial32.cpp - the esp32 half of UpdateTrial: otadata gives one trial, this keeps three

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

#if defined(ESP32) && CORIUM_UPDATE_TRIAL
#include "UpdateTrialChip.h"
#include "DeviceInfo.h"
#include <esp_ota_ops.h>
#include <nvs.h>
#include <string.h>

// Arduino marks the image valid in initArduino unless this says later. The bootloader
// keeps its own rollback until begin() below, so a crash before setup() still goes back
#ifdef CONFIG_APP_ROLLBACK_ENABLE
extern "C" bool verifyRollbackLater() { return true; }
#endif

#ifndef CORIUM_TRIAL_NS
#define CORIUM_TRIAL_NS "corium"
#endif

namespace corium {
namespace UpdateTrial {
namespace Chip {

static const char NS[] = CORIUM_TRIAL_NS;
static const char KEY[] = "trial";

// In nvs: a power cut does not forget the boots
struct Rec {
  uint32_t fp;       // the image on trial, 0 = none
  uint32_t n;        // its boots so far
  uint32_t rolled;   // the image rolled back from, until told
};

static Rec load() {
  Rec r;
  memset(&r, 0, sizeof(r));
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return r;
  size_t n = sizeof(r);
  Rec t;
  if (nvs_get_blob(h, KEY, &t, &n) == ESP_OK && n == sizeof(t)) r = t;
  nvs_close(h);
  return r;
}

static bool store(const Rec& r) {
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
  bool ok = nvs_set_blob(h, KEY, &r, sizeof(r)) == ESP_OK && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok;
}

void begin(Boot& b) {
  b = Boot();
  Rec r = load();
  const Rec was = r;
  const esp_partition_t* run = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  bool pending = run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  uint32_t fp = DeviceInfo::fwFingerprint();
  b.rolled = r.rolled;
  // an image just rolled back to has nothing on trial
  if (pending && !r.rolled) {
    r.fp = fp;
    r.n = 0;
  } else if (r.fp != fp) {
    r.fp = 0;
    r.n = 0;
  }
  if (r.fp) {
    r.n++;
    b.armed = true;
    b.exhausted = r.n > CORIUM_TRIAL_BOOTS;
  }
  if (memcmp(&r, &was, sizeof(r)) && !store(r)) b.armed = b.exhausted = false;
  if (pending) (void)esp_ota_mark_app_valid_cancel_rollback();   // else the next reset would roll back
}

bool confirm() {
  Rec r = load();
  if (!r.fp) return true;
  r.fp = 0;
  r.n = 0;
  return store(r);
}

// The other slot, if it was good or never judged. set_boot_partition checks the image
bool rollBack() {
  const esp_partition_t* prev = esp_ota_get_next_update_partition(esp_ota_get_running_partition());
  esp_ota_img_states_t st;
  if (!prev) return false;
  esp_err_t e = esp_ota_get_state_partition(prev, &st);
  if (e == ESP_OK ? st != ESP_OTA_IMG_VALID : e != ESP_ERR_NOT_FOUND) return false;
  if (esp_ota_set_boot_partition(prev) != ESP_OK) return false;
  Rec r;
  memset(&r, 0, sizeof(r));
  r.rolled = DeviceInfo::fwFingerprint();
  (void)store(r);   // gone back anyway, just not told
  return true;
}

void rolledAck() {
  Rec r = load();
  r.rolled = 0;
  (void)store(r);   // told again next boot
}

// The other slot is the last-good one, nothing to copy
Save save() { return SAVE_DONE; }

PGM_P refuses(const uint8_t*, size_t, uint32_t) { return nullptr; }

}
}
}  // namespace corium

#endif
