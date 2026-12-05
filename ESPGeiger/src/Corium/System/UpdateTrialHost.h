/*
  UpdateTrialHost.h - the fake chip, for the host tests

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
#ifndef CORIUM_UPDATETRIALHOST_H
#define CORIUM_UPDATETRIALHOST_H

#include "UpdateTrialChip.h"

namespace corium {
namespace UpdateTrial {
namespace Chip {

struct Fake {
  Boot boot;                // what begin() reports
  bool can_roll = false;    // rollBack() has a previous image
  bool confirm_fails = false;
  bool good = true;         // goodSaved()
  Save save = SAVE_DONE;
  uint8_t saving = 0;       // else save() says MORE until this many calls
  uint32_t began = 0, confirms = 0, rollbacks = 0, acks = 0, saves = 0;
};
extern Fake fake;

}
}
}  // namespace corium

#endif
