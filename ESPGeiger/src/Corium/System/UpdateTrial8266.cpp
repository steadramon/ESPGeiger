/*
  UpdateTrial8266.cpp - the esp8266 half of UpdateTrial: eboot counts the boots and rolls back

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
#include "UpdateTrialChip.h"
#include "ab_cfg.h"

static_assert(CORIUM_TRIAL_BOOTS == AB_TRIALS, "eboot counts the trial boots");

namespace corium {
namespace UpdateTrial {
namespace Chip {

static constexpr size_t PIECE = 256;   // a page, on the stack
static uint32_t s_off;                 // save: the next sector of the image
static bool s_good;                    // the last-good copy holds this image

void begin(Boot& b) {
  b = Boot();
  s_off = 0;
  s_good = false;
  struct ab_cfg c;
  uint32_t at, len, crc;
  if (ab_cfg_read(&c, &at) || ab_image(0, &len, &crc)) return;   // no config, no eboot-ab
  b.armed = c.trial != 0 && c.trial == crc;
  // eboot's way back test. Without one its trial never ends: stop on the last boot
  b.exhausted = b.armed && !c.boots && (!c.good_len || c.good_crc == c.trial);
  s_good = c.good_crc == crc;
  if (c.rolled != AB_NONE) b.rolled = c.rolled;
}

bool confirm() {
  struct ab_cfg c;
  uint32_t at;
  if (ab_cfg_read(&c, &at) || !c.trial) return true;
  c.trial = 0;
  c.len = 0;
  return ab_cfg_write(&c, &at) == 0;
}

// eboot does it
bool rollBack() { return false; }

void rolledAck() {
  struct ab_cfg c;
  uint32_t at;
  if (ab_cfg_read(&c, &at) || c.rolled == AB_NONE) return;
  c.rolled = AB_NONE;
  (void)ab_cfg_write(&c, &at);   // still there next boot, told again
}

// Each sector of the image from 0 to AB_GOOD, the config says so last
static bool copy_sector(uint32_t off) {
  uint32_t piece[PIECE / 4];
  if (ab_erase((AB_GOOD + off) / AB_SECTOR)) return false;
  for (uint32_t i = 0; i < AB_SECTOR; i += PIECE) {
    if (ab_read(off + i, piece, PIECE) || ab_write(AB_GOOD + off + i, piece, PIECE)) return false;
  }
  return true;
}

Save save() {
  uint32_t len, crc, at = AB_CFG + AB_SECTOR;
  if (ab_image(0, &len, &crc)) return SAVE_FAIL;
  struct ab_cfg c;
  bool have = ab_cfg_read(&c, &at) == 0;
  if (have && c.good_crc == crc) return SAVE_DONE;
  if (s_off < len) {
    // a cut copy then reads as no way back to eboot
    if (!s_off && have && c.good_len) {
      c.good_len = c.good_crc = 0;
      if (ab_cfg_write(&c, &at)) return SAVE_FAIL;
    }
    if (copy_sector(s_off)) {
      s_off += AB_SECTOR;
      return SAVE_MORE;
    }
    s_off = 0;
    return SAVE_FAIL;
  }
  s_off = 0;
  if (!have) {
    c = ab_cfg();
    c.rolled = AB_NONE;
    at = AB_CFG + AB_SECTOR;
  }
  c.good_len = len;
  c.good_crc = crc;
  return ab_cfg_write(&c, &at) ? SAVE_FAIL : SAVE_DONE;
}

bool goodSaved() { return s_good; }

PGM_P refuses(const uint8_t* head, size_t n, uint32_t size) {
  if (n >= 2 && head[0] == 0x1f && head[1] == 0x8b) return PSTR("gzip, send the .bin");
  if (size > AB_MAX) return PSTR("too big");
  return nullptr;
}

}
}
}  // namespace corium
#endif
