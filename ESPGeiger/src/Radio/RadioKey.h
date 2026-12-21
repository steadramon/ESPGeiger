/*
  RadioKey.h - Radio keys: derive, tag, the key and master strings.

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

#ifndef RADIO_KEY_H
#define RADIO_KEY_H

#include <stddef.h>
#include <stdint.h>
#include "Radio/RadioFrame.h"

namespace radio {

static constexpr size_t KEY_LEN = 16;
static constexpr size_t MASTER_LEN = 16;
static constexpr size_t SID_LEN = 4;

// Derivation labels, permanent once released. Each used once
static constexpr char L_NODE[] = "espg-node-1";
static constexpr char L_UP[] = "up";
static constexpr char L_DL[] = "dl";
static constexpr char L_SID[] = "espg-sid";
static constexpr char L_PAIR[] = "espg-pair-1";  // later, not used yet

// The strings: a format nibble, then the bytes, then the check, all printed high byte first
static constexpr uint8_t STR_FORMAT = 1;
static constexpr size_t KEYSTR_BYTES = 24;
static constexpr size_t MSTR_BYTES = 19;
static constexpr size_t KEYSTR_CHARS = KEYSTR_BYTES * 2;
static constexpr size_t MSTR_CHARS = MSTR_BYTES * 2;
// the longest paste looked at, groups and dashes included
static constexpr size_t PASTE_MAX = 128;

// A boot is a u16 on a circle. The gateway takes a boot 1 to this far ahead of its anchor
static constexpr uint16_t BOOT_AHEAD_MAX = 0x7FFF;
// A node keeps its next boot when it is 0 to this far ahead of a pasted start (start = anchor + 1)
static constexpr uint16_t START_KEEP_MAX = BOOT_AHEAD_MAX - 1;

void node_key(const uint8_t master[MASTER_LEN], uint8_t gen, uint32_t id, uint8_t out[KEY_LEN]);
void up_key(const uint8_t node[KEY_LEN], uint8_t out[KEY_LEN]);
void dl_key(const uint8_t node[KEY_LEN], uint8_t out[KEY_LEN]);

// First 4 bytes of HMAC(M, label), as the number they print as
uint32_t store_id(const uint8_t master[MASTER_LEN]);

// First 8 bytes of HMAC(key, frame[0, plen) || label)
void tag(const uint8_t key[KEY_LEN], const uint8_t* frame, size_t plen, uint8_t label, uint8_t out[TAG_LEN]);

// frame is what decoded into f, f.mac set. Constant time
bool tag_ok(const uint8_t key[KEY_LEN], const uint8_t* frame, const Frame& f);

// Fills in the tag of an encoded frame that has its label, len = plen + the trailer
bool seal(const uint8_t key[KEY_LEN], uint8_t* frame, size_t len);

inline bool gen_ok(uint8_t gen) {
  return gen >= GEN_MIN && gen <= GEN_MAX;
}

// After 15 comes 1, a generation is only ever compared for equal
inline uint8_t gen_next(uint8_t gen) {
  return gen >= GEN_MAX ? GEN_MIN : gen + 1;
}

// The generations a gateway holds, prev 0 = none. They must differ
struct Held {
  uint8_t cur, prev;
};

inline bool held_ok(const Held& h) {
  return gen_ok(h.cur) && (h.prev == 0 || (gen_ok(h.prev) && h.prev != h.cur));
}

enum Slot : int8_t { SLOT_NONE = -1, SLOT_CUR = 0, SLOT_PREV = 1 };

// Which held master a label points at
Slot slot_of(const Held& h, uint8_t label);

// K_up of node id for the master its label points at, false when it points at none
bool up_key_for(const Held& h, const uint8_t cur[MASTER_LEN], const uint8_t prev[MASTER_LEN],
                uint32_t id, uint8_t label, uint8_t out[KEY_LEN]);

// Why a pasted string was refused, none echoes the string
enum StrErr : uint8_t { S_OK, S_LEN, S_CHAR, S_CHECK, S_FORMAT, S_GEN, S_ID };

struct KeyStr {
  uint8_t gen;
  uint32_t id;
  uint8_t node[KEY_LEN];
  uint16_t start;
  uint16_t check;
};

struct MasterStr {
  uint8_t gen;
  uint8_t master[MASTER_LEN];
  uint16_t check;
};

// out gets KEYSTR_CHARS upper case hex and a NUL. Sets k.check. false for a gen or id that cannot be printed
bool keystr_build(KeyStr& k, char out[KEYSTR_CHARS + 1]);
bool mstr_build(MasterStr& m, char out[MSTR_CHARS + 1]);

// Spaces and dashes are skipped, either case. own_id is the chip's. out is only set on S_OK
StrErr keystr_parse(const char* s, size_t n, uint32_t own_id, KeyStr& out);
StrErr mstr_parse(const char* s, size_t n, MasterStr& out);

// The boot a gateway accepts: 1 to BOOT_AHEAD_MAX past its anchor
inline bool boot_ahead(uint16_t boot, uint16_t anchor) {
  uint16_t d = (uint16_t)(boot - anchor);
  return d >= 1 && d <= BOOT_AHEAD_MAX;
}

// Strictly ahead of an anchor: a newer boot, or the same boot and a higher seq
inline bool ahead(uint16_t boot, uint16_t seq, uint16_t anchor_boot, uint16_t anchor_seq) {
  return boot_ahead(boot, anchor_boot) || (boot == anchor_boot && seq > anchor_seq);
}

// The complement of the gateway's window: move next to start when the gateway would not take next
inline bool start_apply(uint16_t next, uint16_t start) {
  return (uint16_t)(next - start) > START_KEEP_MAX;
}

// The node's state file words that a pasted string touches
struct Applied {
  uint16_t next;
  uint16_t applied;
  bool has;
};

// A string whose check was applied before changes nothing. Else next may move, and true
bool apply_start(Applied& s, uint16_t check, uint16_t start);

}

#endif
