/*
  UpdateTrialHost.cpp - UpdateTrial for the host tests, the chip is a fake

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
#if !defined(ESP8266) && !defined(ESP32)
#include "UpdateTrial.h"

#if CORIUM_UPDATE_TRIAL
#include "UpdateTrialChip.h"
#include "UpdateTrialHost.h"

namespace corium {
namespace UpdateTrial {
namespace Chip {

Fake fake;

void begin(Boot& b) {
  fake.began++;
  b = fake.boot;
}
bool confirm() {
  fake.confirms++;
  return !fake.confirm_fails;
}
bool rollBack() {
  fake.rollbacks++;
  return fake.can_roll;
}
void rolledAck() { fake.acks++; }
Save save() {
  fake.saves++;
  return fake.saving ? (fake.saves >= fake.saving ? SAVE_DONE : SAVE_MORE) : fake.save;
}
bool goodSaved() { return fake.good; }
PGM_P refuses(const uint8_t*, size_t, uint32_t) { return nullptr; }

}
}
}  // namespace corium

#endif
#endif
