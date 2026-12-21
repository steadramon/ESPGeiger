/*
  GwKeys.cpp - The gateway's masters.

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

#include "GwKeys.h"
#ifdef ESPG_GATEWAY
#include "Corium/Util/Wipe.h"
#include <string.h>

namespace gw {

// false = same word four times (all zero), no master
static bool fill(uint8_t* out, Keys::Rand rnd) {
  uint32_t first = 0;
  bool same = true;
  for (size_t i = 0; i < radio::MASTER_LEN; i += 4) {
    uint32_t v = rnd();
    memcpy(out + i, &v, 4);
    if (i == 0) first = v;
    same = same && v == first;
    wipe(&v, sizeof(v));
  }
  wipe(&first, sizeof(first));
  return !same;
}

void Keys::settle() {
  _sid = has() ? radio::store_id(_m.cur) : 0;
  _sid_prev = has_prev() ? radio::store_id(_m.prev) : 0;
}

void Keys::load(const Masters& m) {
  _m = m;
  if (!radio::gen_ok(_m.gen)) {
    wipe(&_m, sizeof(_m));
  } else if (!_m.pgen || !radio::gen_ok(_m.pgen) || _m.pgen == _m.gen) {
    wipe(_m.prev, sizeof(_m.prev));
    _m.pgen = 0;
  }
  settle();
}

void Keys::clear() {
  wipe(&_m, sizeof(_m));
  settle();
}

KeyErr Keys::make(Rand rnd) {
  if (has()) return KE_HAVE;
  uint8_t fresh[radio::MASTER_LEN];
  bool ok = fill(fresh, rnd);
  clear();
  if (ok) {
    memcpy(_m.cur, fresh, sizeof(fresh));
    _m.gen = radio::GEN_MIN;
  }
  wipe(fresh, sizeof(fresh));
  settle();
  return ok ? KE_OK : KE_RAND;
}

KeyErr Keys::set(const radio::MasterStr& cur, const radio::MasterStr* prev, bool confirm) {
  if (has() && !confirm) return KE_CONFIRM;
  if (prev && prev->gen == cur.gen) return KE_SAME;
  clear();
  memcpy(_m.cur, cur.master, radio::MASTER_LEN);
  _m.gen = cur.gen;
  if (prev) {
    memcpy(_m.prev, prev->master, radio::MASTER_LEN);
    _m.pgen = prev->gen;
  }
  settle();
  return KE_OK;
}

KeyErr Keys::rotate(Rand rnd) {
  if (!has()) return KE_NONE;
  if (has_prev()) return KE_PREV;
  uint8_t fresh[radio::MASTER_LEN];
  bool ok = fill(fresh, rnd);
  if (!ok) {
    wipe(fresh, sizeof(fresh));
    return KE_RAND;
  }
  memcpy(_m.prev, _m.cur, radio::MASTER_LEN);
  _m.pgen = _m.gen;
  memcpy(_m.cur, fresh, sizeof(fresh));
  wipe(fresh, sizeof(fresh));
  _m.gen = radio::gen_next(_m.gen);
  settle();
  return KE_OK;
}

KeyErr Keys::clear_prev() {
  if (!has_prev()) return KE_NONE;
  wipe(_m.prev, sizeof(_m.prev));
  _m.pgen = 0;
  settle();
  return KE_OK;
}

bool Keys::show(bool previous, char out[radio::MSTR_CHARS + 1]) const {
  uint8_t gen = previous ? _m.pgen : _m.gen;
  if (!gen) return false;
  radio::MasterStr s = {};
  s.gen = gen;
  memcpy(s.master, previous ? _m.prev : _m.cur, radio::MASTER_LEN);
  bool ok = radio::mstr_build(s, out);
  wipe(&s, sizeof(s));
  return ok;
}

}
#endif
