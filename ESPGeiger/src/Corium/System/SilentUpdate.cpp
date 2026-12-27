/*
  SilentUpdate.cpp - An automatic install makes no sound, nor do the boots after it.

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
#ifndef ESP8266

#include <stdint.h>
#include "Corium/System/SilentUpdate.h"
#include "Corium/System/Clock.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/RtcMap.h"

// Not inline: RtcMap's block moves if a file before BootGuard has it too
namespace corium {
namespace SilentUpdate {

static constexpr uint32_t MAGIC = 0xA0700150u;
static constexpr uint32_t SILENT_S = 3600;   // the install, its trial boots, a rollback
struct Mark { uint32_t magic; uint32_t epoch; };
CORIUM_RTC_SLOT(MarkSlot, Mark, RtcMap::SILENT_AT, RtcMap::SILENT_WORDS);

static Stamp s_run;   // this boot's, needs no clock

void mark(bool on) {
  if (on) s_run.mark(fastMillis());
  else s_run.clear();
  if (on && Clock::synced) MarkSlot::write(Mark{MAGIC, Clock::epoch()});
  else MarkSlot::clear();
}

bool silent() {
  if (s_run.fresh(fastMillis(), SILENT_S * 1000)) return true;
  Mark m;
  if (!Clock::synced || !MarkSlot::read(m) || m.magic != MAGIC) return false;
  return Clock::epoch() - m.epoch < SILENT_S;   // a mark from the future is past it, mod 2^32
}

}
}  // namespace corium

#endif
