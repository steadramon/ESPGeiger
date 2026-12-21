/*
  UpdateTrialChip.h - what each chip does for UpdateTrial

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
#ifndef CORIUM_UPDATETRIALCHIP_H
#define CORIUM_UPDATETRIALCHIP_H

#include <stddef.h>
#include <stdint.h>
#include "Corium/Platform/Flash.h"

namespace corium {
namespace UpdateTrial {
namespace Chip {

struct Boot {
  bool armed;       // this image is on trial
  bool exhausted;   // and out of boots
  uint32_t rolled;  // the image rolled back from, 0 = none
};
enum Save : uint8_t { SAVE_MORE, SAVE_DONE, SAVE_FAIL };

void begin(Boot& b);   // once, first thing. Counts this boot
bool confirm();        // the image is good, no more trials
bool rollBack();       // the previous image boots next. false = there is none
void rolledAck();      // told, forget it
Save save();           // one step of keeping the image as the last-good one
bool goodSaved();      // the last-good copy has this image already, or there is none to make
PGM_P refuses(const uint8_t* head, size_t n, uint32_t size);

}
}
}  // namespace corium

#endif
