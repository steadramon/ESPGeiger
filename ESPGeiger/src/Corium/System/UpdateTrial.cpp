/*
  UpdateTrial.cpp - a new image gets a few boots to prove itself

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

#if CORIUM_UPDATE_TRIAL
#include "UpdateTrialChip.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/BootGuard.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/FastMillis.h"

namespace corium {
namespace UpdateTrial {

enum Step : uint8_t { IDLE, CONFIRM, SAVE };
static constexpr uint8_t CONFIRM_TRIES = 3;

static Chip::Boot s_boot;
static bool s_armed;       // on trial, not confirmed
static bool s_trial;       // this boot is a trial: proven keeps it, not lived
static bool s_lived;       // lived has run
static bool s_stuck;       // out of trials with no previous image
static uint32_t s_rolled;
static uint32_t s_deadline;
static uint32_t s_trial_s = CORIUM_TRIAL_MIN * 60u;
static Step s_step;
static uint8_t s_tries;
static void (*s_confirmed)();

static void confirmed() {
  if (s_confirmed) s_confirmed();
}

class Trial : public Module {
  public:
    const char* name() override { return PSTR("trial"); }
    bool coreModule() override { return true; }   // safe mode still counts its boots
    uint16_t stallMs() override { return 500; }   // a sector erase
    void begin() override;
    void loop(unsigned long now) override;
};
static Trial trial;
CORIUM_REGISTER_MODULE(trial)

void begin() {
  s_stuck = false;
  s_lived = false;
  s_step = IDLE;
  s_tries = 0;
  Chip::begin(s_boot);
  s_rolled = s_boot.rolled;
  s_armed = s_boot.armed;
  s_trial = s_armed && !s_boot.exhausted;
  if (!s_armed || !s_boot.exhausted) return;
  s_armed = false;
  if (Chip::rollBack()) {
    DeviceInfo::safeRestart();
    return;
  }
  s_stuck = true;
  (void)Chip::confirm();   // keep it, no more trials
}

void lived() {
  if (BootGuard::safeMode()) return;
  s_lived = true;
  if (s_trial) return;
  confirmed();
  s_step = SAVE;
  Registry::post(&trial);
}

uint32_t trialS() { return s_trial_s; }

void proven() {
  if (!s_armed || s_step != IDLE || BootGuard::safeMode()) return;
  s_step = CONFIRM;
  Registry::post(&trial);
}

uint32_t rolledFrom() { return s_rolled; }

bool armed() { return s_armed; }

// Before lived the last-good copy may not be made yet, safe mode never lives
bool busy() { return s_armed || s_step != IDLE || (!s_lived && !BootGuard::safeMode() && !Chip::goodSaved()); }

void onConfirmed(void (*fn)()) { s_confirmed = fn; }

// Every way in asks here. A new image while the way back is written would leave none
PGM_P refuses(const uint8_t* head, size_t n, uint32_t size) {
#if CORIUM_TRIAL_HOLD_UPLOAD
  if (busy() && !BootGuard::safeMode()) return PSTR("the new version is still on trial");
#else
  if (s_step != IDLE) return PSTR("saving the way back, try again in a minute");
#endif
  return Chip::refuses(head, n, size);
}

void Trial::begin() {
  if (s_rolled) {
    Log::console(PSTR("Update: rolled back from %08x"), (unsigned)s_rolled);
    Chip::rolledAck();
  }
  if (s_stuck) Log::console(PSTR("Update: failed, no previous image to go back to"));
#if CORIUM_FW_UPDATE
  uint32_t m = Prefs::getUInt("fw", "trial");   // 0 = the group isn't there
  s_trial_s = (m ? m : CORIUM_TRIAL_MIN) * 60u;
#endif
  if (!s_armed) return;
  s_deadline = fastMillis() + s_trial_s * 1000u + CORIUM_TRIAL_GRACE_MS;
  Registry::dueAt(this, s_deadline);
}

void Trial::loop(unsigned long now) {
  if (s_armed && reached(now, s_deadline)) {
    Log::console(PSTR("Update: not confirmed, restarting"));
    DeviceInfo::safeRestart();
    return;
  }
  if (s_step == IDLE) return;
  if (s_step == CONFIRM) {
    if (Chip::confirm()) {
      s_armed = false;
      s_step = SAVE;
      confirmed();
    } else if (++s_tries >= CONFIRM_TRIES) {
      Log::console(PSTR("Update: confirm failed"));
      s_armed = false;
      s_step = IDLE;
    }
  } else {
    Chip::Save r = Chip::save();
    if (r != Chip::SAVE_MORE) s_step = IDLE;
    if (r == Chip::SAVE_FAIL) Log::console(PSTR("Update: last-good not saved"));
  }
  if (s_step != IDLE) Registry::dueIn(this, CORIUM_TRIAL_STEP_MS);
}

}
}  // namespace corium

#endif
