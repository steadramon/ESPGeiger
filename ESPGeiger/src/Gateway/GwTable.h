/*
  GwTable.h - The gateway's source table: what a frame is told, where it goes, who is known.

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

#ifndef GW_TABLE_H
#define GW_TABLE_H

#include <stddef.h>
#include <stdint.h>
#include "GwFiles.h"
#include "GwKeys.h"
#include "Radio/RadioFrame.h"
#include "Radio/RadioKey.h"
#include "Radio/RadioLimits.h"

#ifdef ESPG_GATEWAY

namespace gw {

enum Medium : uint8_t { MED_UDP, MED_LORA, MED_433, MED_COUNT };

// The owner's clock. s is the uptime in seconds, ms wraps
struct Now {
  uint32_t ms;
  uint32_t s;
};

// What happened to a frame, one counter each. The first eight are the decoder's, in its order
enum Count : uint8_t {
  C_LEN, C_TYPE, C_ID, C_PLEN, C_FLAG, C_CRC, C_RANGE, C_LABEL,
  C_DIR, C_BLOCKED, C_MAC, C_NOKEY, C_BUSY, C_OLD, C_UNKNOWN, C_FULL,
  C_DUP, C_ACCEPT,
  C_COUNT
};
static_assert(radio::R_COUNT - 1 == C_LABEL + 1, "the decoder's reasons come first");

// What a user action says
enum Op : uint8_t {
  OP_OK, OP_HAVE, OP_NONE, OP_PREV, OP_SAME, OP_CONFIRM, OP_STATE, OP_WRITE, OP_SAVE, OP_FULL, OP_NOROW
};

static constexpr uint16_t RF_KNOWN = 1 << 0;
static constexpr uint16_t RF_PINNED = 1 << 1;
static constexpr uint16_t RF_LATCH = 1 << 2;    // once passed a tag: a plain frame is refused from now on
static constexpr uint16_t RF_UPLINK = 1 << 3;
static constexpr uint16_t RF_L1 = 1 << 4;       // the last frame taken carried a good tag
static constexpr uint16_t RF_OLDKEY = 1 << 5;   // that tag was under the previous master
static constexpr uint16_t RF_C0 = 1 << 6;       // kup[0] holds the key of the current master
static constexpr uint16_t RF_C1 = 1 << 7;       // kup[1], the previous one
static constexpr uint16_t RF_HEARD = 1 << 8;
static constexpr uint16_t RF_ANCHOR = 1 << 9;   // the anchor is from a good tag
static constexpr uint16_t RF_CLICK = 1 << 10;
static constexpr uint16_t RF_STATS = 1 << 11;
static constexpr uint16_t RF_ALERT = 1 << 12;
static constexpr uint16_t RF_FAULT = 1 << 13;
static constexpr uint16_t RF_C_BOTH = RF_C0 | RF_C1;

struct Tally {
  uint32_t rx, dups, lost;
  uint16_t boot, seq;
  bool any;
};

struct Row {
  uint32_t id;   // 0 = free
  uint16_t flags;
  uint8_t media;   // bit per Medium heard on
  uint8_t gen;     // the generation of the last good tag
  uint8_t kup[2][radio::KEY_LEN];
  uint16_t aboot, aseq;
  uint16_t dboot[GW_DUP_WINDOW], dseq[GW_DUP_WINDOW];
  uint8_t dn, dat;
  uint32_t last_s;
  uint16_t cadence;   // seconds between reports, a running average
  uint32_t hw[2];
  uint32_t clash, clash_s;
  uint32_t boots;
  uint32_t total;   // the node's clicks since its boot, as sent
  int8_t rssi;
  uint8_t medium;   // the last frame's
  Tally tally[MED_COUNT];
  char alias[ALIAS_LEN];
  radio::Click click;
  radio::Stats stats;
};

// A frame the gateway refused for a reason a user can act on. RAM, never saved or sent
struct Bad {
  uint32_t id;   // 0 = empty
  uint8_t why;   // a Count
  uint16_t x, y;   // old: the frame's boot and the anchor's. label: the frame's generation and the one held
  uint32_t n;
  uint32_t last_s;
};

class Table {
public:
  Keys keys;
  Blocks blocks;
  bool show_nokey = false;   // the switch: show nodes that send no key
  // Saves the masters, false = not saved. The change is undone then
  bool (*persist)(const Masters&) = nullptr;

  // keys loaded first. Reads both lists, seats the known ids
  void begin(const Now& now);
  // Anchors that moved reach flash now and then
  void tick(const Now& now);
  void shutdown();

  // The one way in. Returns what was done with the frame
  Count ingest(const uint8_t* p, size_t len, uint8_t medium, int8_t rssi, const Now& now);

  // Master and keys. Each runs the key change when it worked
  Op make_master(Keys::Rand rnd);
  Op set_master(const radio::MasterStr& cur, const radio::MasterStr* prev, bool confirm,
                const uint32_t* blocked, size_t n_blocked);
  Op rotate(Keys::Rand rnd);
  Op clear_prev();
  // The key string of a node for the current master, its start boot one past the anchor
  bool show_key(uint32_t id, char out[radio::KEYSTR_CHARS + 1]) const;

  // Nodes
  Op pin(uint32_t id);
  Op forget(uint32_t id);
  Op set_alias(uint32_t id, const char* text);
  Op set_uplink(uint32_t id, bool on);
  Op block(uint32_t id);
  Op unblock(uint32_t id);
  Op new_blocks(const uint32_t* ids, size_t n);

  // 8.3: a verified frame, strictly ahead, on a known node the user put on the uplink, not blocked
  bool uplink_ok(const Row& r) const;

  const Row* find(uint32_t id) const;
  const Row& row(size_t i) const { return _rows[i]; }
  static constexpr size_t rows() { return GW_ROWS; }
  uint16_t known_count() const;
  bool live(const Row& r, uint32_t now_s) const;
  static uint32_t stale_s(const Row& r);
  bool clashing(const Row& r, uint32_t now_s) const;
  // The refusals worth showing, newest last
  const Bad& bad(size_t i) const { return _bad[i]; }
  static constexpr size_t bad_rows() { return GW_BAD_RING; }

  bool blocks_open() const;
  bool known_unsaved() const { return _unsaved; }

  uint32_t cnt[C_COUNT] = {};
  uint32_t derived = 0;   // key derivations made for frames

private:
  Row* find_row(uint32_t id);
  Count bump(Count c);
  Count refuse(Count c, uint32_t id, const Now& now, uint16_t x, uint16_t y);
  struct Rx {
    uint8_t medium;
    int8_t rssi;
  };
  Count tagged(const radio::Frame& f, const uint8_t* p, const Rx& rx, const Now& now);
  Count verify(const radio::Frame& f, const uint8_t* p, const Row* row, radio::Slot slot, const Now& now,
               uint8_t (&key)[radio::KEY_LEN]);
  Count admit(const radio::Frame& f, const Rx& rx, const Now& now, radio::Slot slot, const uint8_t (&key)[radio::KEY_LEN]);
  Count plain(const radio::Frame& f, const Rx& rx, const Now& now);
  bool dup(Row& r, uint16_t boot, uint16_t seq, uint8_t medium);
  Row* alloc(uint32_t id, bool good_tag);
  static void clear(Row& r);
  void accept(Row& r, const radio::Frame& f, const Rx& rx, const Now& now, bool l1, radio::Slot slot);
  void seen(Row& r, uint16_t boot, uint16_t seq, const Rx& rx, const Now& now);
  void values(Row& r, const radio::Frame& f, const Now& now);
  void learn(Row& r);
  void keys_changed();
  void seat(Row& r);
  void derive(Row& r, int slot);
  bool save_known();
  int read_known(Entry* ent, size_t* n);
  void take_known(const Entry& e);
  void load_known();
  void drop_known();
  Op apply_keys(KeyErr e, const Masters& before, bool had, bool keep_known);
  Op blocks_op(BlockErr e) const;
  void note_save(bool ok);

  Row _rows[GW_ROWS] = {};
  Bad _bad[GW_BAD_RING] = {};
  uint8_t _bad_at = 0;
  bool _dirty = false;    // anchors moved since the last save
  bool _unsaved = false;  // a change to who is known has not reached flash
  uint32_t _saved_s = 0;
  uint32_t _now_s = 0;   // the last time the owner gave
  uint32_t _derive_last = 0, _newid_last = 0;
  uint8_t _derive_tokens = GW_DERIVE_BURST, _newid_tokens = GW_NEWID_BURST;
};

}

#endif
#endif
