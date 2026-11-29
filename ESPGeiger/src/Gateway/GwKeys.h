/*
  GwKeys.h - The gateway's masters: the current one, and the previous one while a rotation is on.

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

#ifndef GW_KEYS_H
#define GW_KEYS_H

#include <stdint.h>
#include "Radio/RadioKey.h"

#ifdef ESPG_GATEWAY

namespace gw {

// What a change to the masters can say no with
enum KeyErr : uint8_t { KE_OK, KE_HAVE, KE_NONE, KE_PREV, KE_SAME, KE_CONFIRM, KE_RAND };

// Gen 0 = none. The two held generations always differ
struct Masters {
  uint8_t cur[radio::MASTER_LEN];
  uint8_t prev[radio::MASTER_LEN];
  uint8_t gen;
  uint8_t pgen;
};

// RAM only: the owner saves, and puts a Masters back when that fails
class Keys {
public:
  typedef uint32_t (*Rand)();

  bool has() const { return _m.gen != 0; }
  bool has_prev() const { return _m.pgen != 0; }
  radio::Held held() const { return radio::Held{_m.gen, _m.pgen}; }
  const uint8_t* cur() const { return _m.cur; }
  const uint8_t* prev() const { return _m.prev; }
  uint32_t sid() const { return _sid; }          // the store id of each master, 0 = none
  uint32_t sid_prev() const { return _sid_prev; }
  Masters save() const { return _m; }

  // bad master (gen out of range, two the same) dropped, previous alone
  void load(const Masters& m);
  void clear();

  KeyErr make(Rand rnd);
  // confirm = user ticked the orphans-every-node box
  KeyErr set(const radio::MasterStr& cur, const radio::MasterStr* prev, bool confirm);
  KeyErr rotate(Rand rnd);
  KeyErr clear_prev();

  // The strings, a gen 0 gives false
  bool show(bool previous, char out[radio::MSTR_CHARS + 1]) const;

private:
  void settle();
  Masters _m = {};
  uint32_t _sid = 0;
  uint32_t _sid_prev = 0;
};

}

#endif
#endif
