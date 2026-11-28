/*
  GwTable.cpp - The gateway's source table.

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

#include "GwTable.h"
#ifdef ESPG_GATEWAY
#include <string.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Util/TokenBucket.h"
#include "Corium/Util/Wipe.h"

namespace gw {

using radio::Frame;

static uint16_t frame_boot(const Frame& f) {
  if (f.type == radio::T_CLICK) return f.click.boot;
  if (f.type == radio::T_STATS) return f.stats.boot;
  return f.ack.boot;
}

void Table::clear(Row& r) {
  wipe(r.kup, sizeof(r.kup));
  memset(&r, 0, sizeof(r));
}

Row* Table::find_row(uint32_t id) {
  for (Row& r : _rows) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

const Row* Table::find(uint32_t id) const {
  for (const Row& r : _rows) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

uint16_t Table::known_count() const {
  uint16_t n = 0;
  for (const Row& r : _rows) n += (r.id && (r.flags & RF_KNOWN)) ? 1 : 0;
  return n;
}

uint32_t Table::stale_s(const Row& r) {
  if (!r.cadence) return GW_STALE_MAX_S;
  uint32_t s = (uint32_t)r.cadence * GW_STALE_MULT;
  return s < GW_STALE_MIN_S ? GW_STALE_MIN_S : (s > GW_STALE_MAX_S ? GW_STALE_MAX_S : s);
}

bool Table::live(const Row& r, uint32_t now_s) const {
  return (r.flags & RF_HEARD) && now_s - r.last_s <= stale_s(r);
}

bool Table::clashing(const Row& r, uint32_t now_s) const {
  return r.clash && now_s - r.clash_s <= GW_CLASH_SHOW_S;
}

// A missing list is nobody blocked only while there is no master to tie a list to
bool Table::blocks_open() const {
  return blocks.state() == Blocks::B_OK || (blocks.state() == Blocks::B_NONE && !keys.has());
}

bool Table::uplink_ok(const Row& r) const {
  const uint16_t need = RF_KNOWN | RF_LATCH | RF_UPLINK | RF_L1 | RF_ANCHOR;
  return r.id && (r.flags & need) == need && blocks_open() && !blocks.has(r.id) && !_unsaved;
}

Count Table::bump(Count c) {
  cnt[c]++;
  return c;
}

Count Table::refuse(Count c, uint32_t id, const Now& now, uint16_t x, uint16_t y) {
  cnt[c]++;
  Bad* at = nullptr;
  for (Bad& b : _bad) {
    if (b.id == id) at = &b;
  }
  if (!at) {
    at = &_bad[_bad_at];
    _bad_at = (uint8_t)((_bad_at + 1) % GW_BAD_RING);
    *at = Bad{};
    at->id = id;
  }
  at->why = c;
  at->x = x;
  at->y = y;
  at->n++;
  at->last_s = now.s;
  return c;
}

// ---- what the frame is

Count Table::ingest(const uint8_t* p, size_t len, uint8_t medium, int8_t rssi, const Now& now) {
  _now_s = now.s;
  if (medium >= MED_COUNT) return bump(C_RANGE);
  Frame f;
  radio::Reason r = radio::decode(p, len, f);
  if (r != radio::R_GOOD) return bump((Count)(r - 1));
  if (!radio::gateway_takes(f.type)) return bump(C_DIR);
  if (!blocks_open() || blocks.has(f.id)) return bump(C_BLOCKED);
  Rx rx = {medium, rssi};
  return f.mac ? tagged(f, p, rx, now) : plain(f, rx, now);
}

bool Table::dup(Row& r, uint16_t boot, uint16_t seq, uint8_t medium) {
  for (uint8_t i = 0; i < r.dn; i++) {
    if (r.dboot[i] == boot && r.dseq[i] == seq) {
      r.tally[medium].dups++;
      return true;
    }
  }
  return false;
}

// The key for the frame's id and generation, and whether its tag is right
Count Table::verify(const Frame& f, const uint8_t* p, const Row* row, radio::Slot slot, const Now& now,
                    uint8_t (&key)[radio::KEY_LEN]) {
  if (row && (row->flags & (RF_C0 << slot))) {
    memcpy(key, row->kup[slot], sizeof(key));
  } else {
    if (!takeToken(now.ms, _derive_last, _derive_tokens, GW_DERIVE_EVERY_MS, GW_DERIVE_BURST, true)) return bump(C_BUSY);
    radio::up_key_for(keys.held(), keys.cur(), keys.prev(), f.id, f.label, key);
    derived++;
  }
  return radio::tag_ok(key, p, f) ? C_ACCEPT : refuse(C_MAC, f.id, now, 0, 0);
}

// A frame with a tag
Count Table::tagged(const Frame& f, const uint8_t* p, const Rx& rx, const Now& now) {
  radio::Held held = keys.held();
  if (!keys.has()) return refuse(C_LABEL, f.id, now, f.label, 0);
  radio::Slot slot = radio::slot_of(held, f.label);
  if (slot == radio::SLOT_NONE) return refuse(C_LABEL, f.id, now, f.label, held.cur);
  uint8_t key[radio::KEY_LEN];
  Count c = verify(f, p, find_row(f.id), slot, now, key);
  if (c == C_ACCEPT) c = admit(f, rx, now, slot, key);
  wipe(key, sizeof(key));
  return c;
}

// A good tag: the window, the order, a row for it, then it is known
Count Table::admit(const Frame& f, const Rx& rx, const Now& now, radio::Slot slot, const uint8_t (&key)[radio::KEY_LEN]) {
  Row* row = find_row(f.id);
  uint16_t boot = frame_boot(f);
  if (row && dup(*row, boot, f.seq, rx.medium)) return bump(C_DUP);
  if (row && (row->flags & RF_ANCHOR) && !radio::ahead(boot, f.seq, row->aboot, row->aseq)) {
    return refuse(C_OLD, f.id, now, boot, row->aboot);
  }
  if (!row) row = alloc(f.id, true);
  if (!row) return bump(C_FULL);
  if (!(row->flags & (RF_C0 << slot))) {
    memcpy(row->kup[slot], key, sizeof(key));
    row->flags |= RF_C0 << slot;
  }
  accept(*row, f, rx, now, true, slot);
  learn(*row);
  return bump(C_ACCEPT);
}

// A frame with no tag
Count Table::plain(const Frame& f, const Rx& rx, const Now& now) {
  Row* row = find_row(f.id);
  // latched: no tag, no frame, whatever the switch
  if (row && (row->flags & (RF_LATCH | RF_ANCHOR))) return refuse(C_MAC, f.id, now, 0, 0);
  if (!show_nokey) return refuse(C_NOKEY, f.id, now, 0, 0);
  if (row && dup(*row, frame_boot(f), f.seq, rx.medium)) return bump(C_DUP);
  if (!row) {
    if (!takeToken(now.s, _newid_last, _newid_tokens, GW_NEWID_EVERY_S, GW_NEWID_BURST, true)) return bump(C_UNKNOWN);
    row = alloc(f.id, false);
    if (!row) return bump(C_FULL);
  }
  accept(*row, f, rx, now, false, radio::SLOT_NONE);
  return bump(C_ACCEPT);
}

// free row, else a level 0 one nobody keeps: stale first, longest quiet for a good tag
Row* Table::alloc(uint32_t id, bool good_tag) {
  Row* pick = nullptr;
  bool pick_stale = false;
  for (Row& r : _rows) {
    if (!r.id) {
      pick = &r;
      break;
    }
    if (r.flags & (RF_KNOWN | RF_L1 | RF_ANCHOR)) continue;
    bool st = !live(r, _now_s);
    if (!st && !good_tag) continue;
    bool better = !pick || (st && !pick_stale) || (st == pick_stale && r.last_s < pick->last_s);
    if (better) {
      pick = &r;
      pick_stale = st;
    }
  }
  if (!pick) return nullptr;
  clear(*pick);
  pick->id = id;
  return pick;
}

// Counts, window and anchor of a frame that is taken
void Table::seen(Row& r, uint16_t boot, uint16_t seq, const Rx& rx, const Now& now) {
  Tally& t = r.tally[rx.medium];
  t.rx++;
  if (t.any && t.boot == boot) {
    uint16_t d = (uint16_t)(seq - t.seq);
    if (d >= 1 && d < 0x8000) {
      t.lost += d - 1u;
      t.seq = seq;
    }
  } else {
    t.boot = boot;
    t.seq = seq;
  }
  t.any = true;
  r.media |= (uint8_t)(1u << rx.medium);
  r.medium = rx.medium;
  r.rssi = rx.rssi;
  if (r.flags & RF_HEARD) {
    uint32_t dt = now.s - r.last_s;
    if (dt) {
      if (dt > 0xFFFF) dt = 0xFFFF;
      r.cadence = r.cadence ? (uint16_t)((3u * r.cadence + dt) / 4) : (uint16_t)dt;
    }
    if (boot != r.aboot) r.boots++;
  }
  r.last_s = now.s;
  r.flags |= RF_HEARD;
  r.dboot[r.dat] = boot;
  r.dseq[r.dat] = seq;
  r.dat = (uint8_t)((r.dat + 1) % GW_DUP_WINDOW);
  if (r.dn < GW_DUP_WINDOW) r.dn++;
  r.aboot = boot;
  r.aseq = seq;
}

// What a click or stats frame says, and the clash check on its hardware hash
void Table::values(Row& r, const Frame& f, const Now& now) {
  r.total = f.total;
  r.flags = (r.flags & ~(RF_ALERT | RF_FAULT)) | (f.alert ? RF_ALERT : 0) | (f.fault ? RF_FAULT : 0);
  if (f.type == radio::T_CLICK) {
    r.click = f.click;
    r.flags |= RF_CLICK;
    return;
  }
  r.stats = f.stats;
  r.flags |= RF_STATS;
  uint32_t h = f.stats.hwhash;
  if (h == r.hw[0]) return;
  if (h == r.hw[1] && r.hw[1]) {
    r.clash++;
    r.clash_s = now.s;
  }
  r.hw[1] = r.hw[0];
  r.hw[0] = h;
}

// The frame is taken
void Table::accept(Row& r, const Frame& f, const Rx& rx, const Now& now, bool l1, radio::Slot slot) {
  seen(r, frame_boot(f), f.seq, rx, now);
  if (l1) {
    r.flags |= RF_L1 | RF_ANCHOR;
    r.gen = f.label & radio::LABEL_GEN_MASK;
    r.flags = (r.flags & ~RF_OLDKEY) | (slot == radio::SLOT_PREV ? RF_OLDKEY : 0);
    if (r.flags & RF_KNOWN) _dirty = true;
  } else {
    r.flags &= ~(RF_L1 | RF_OLDKEY);
  }
  if (f.type != radio::T_ACK) values(r, f, now);
}

// A good tag that moved the anchor: known now, and latched
void Table::learn(Row& r) {
  if (!(r.flags & RF_KNOWN)) {
    if (known_count() >= GW_KNOWN_MAX) {
      bump(C_FULL);
      return;
    }
    r.flags |= RF_KNOWN;
  } else if (r.flags & RF_LATCH) {
    return;
  }
  r.flags |= RF_LATCH;
  (void)save_known();
}

// ---- keys and files

void Table::derive(Row& r, int slot) {
  radio::Held h = keys.held();
  uint8_t label = slot == 0 ? h.cur : h.prev;
  if (radio::up_key_for(h, keys.cur(), keys.prev(), r.id, label, r.kup[slot])) {
    r.flags |= RF_C0 << slot;
    derived++;
  }
}

void Table::seat(Row& r) {
  derive(r, 0);
  if (keys.has_prev()) derive(r, 1);
}

// Every cache goes, known ids get theirs back at once
void Table::keys_changed() {
  for (Row& r : _rows) {
    r.flags &= ~(RF_C_BOTH | RF_OLDKEY);
    wipe(r.kup, sizeof(r.kup));
  }
  if (!keys.has()) return;
  for (Row& r : _rows) {
    if (r.id && (r.flags & RF_KNOWN)) seat(r);
  }
}

void Table::note_save(bool ok) {
  _unsaved = !ok;
  _saved_s = _now_s;
  if (ok) {
    _dirty = false;
  } else {
    corium::Log::console(PSTR("Gateway: Known list not saved"));
  }
}

static uint8_t kflags(uint16_t f) {
  return (uint8_t)(((f & RF_PINNED) ? KF_PINNED : 0) | ((f & RF_LATCH) ? KF_LATCH : 0) | ((f & RF_UPLINK) ? KF_UPLINK : 0));
}

bool Table::save_known() {
  if (!keys.has()) return true;   // pins stay in RAM
  static uint8_t buf[KNOWN_FILE_MAX];
  static Entry ent[GW_KNOWN_MAX];
  size_t n = 0;
  for (const Row& r : _rows) {
    if (!r.id || !(r.flags & RF_KNOWN) || n >= GW_KNOWN_MAX) continue;
    Entry& e = ent[n++];
    e.id = r.id;
    e.flags = kflags(r.flags);
    e.hwhash = r.hw[0];
    memcpy(e.alias, r.alias, ALIAS_LEN);
    bool anchored = (r.flags & RF_ANCHOR) != 0;
    e.boot = anchored ? r.aboot : 0;
    e.seq = anchored ? r.aseq : 0;
  }
  size_t len = known_encode(ent, n, keys.sid(), buf, sizeof(buf));
  bool ok = len && stage_write(PATH_KNOWN, buf, len);
  note_save(ok);
  return ok;
}

void Table::drop_known() {
  for (Row& r : _rows) {
    if (r.id && (r.flags & RF_KNOWN)) clear(r);
  }
}

// The list on flash if it is this master's or the one before it. 1 = taken, 2 = the previous master's
int Table::read_known(Entry* ent, size_t* n) {
  static uint8_t buf[KNOWN_FILE_MAX];
  size_t len;
  Rd rd = read_whole(PATH_KNOWN, buf, sizeof(buf), &len);
  if (rd == RD_NONE) return 0;
  uint32_t sid = 0;
  if (rd != RD_OK || !known_decode(buf, len, &sid, ent, GW_KNOWN_MAX, n)) {
    corium::Log::console(PSTR("Gateway: Known list damaged, set aside"));
    (void)set_aside(PATH_KNOWN);
    return 0;
  }
  if (sid == keys.sid()) return 1;
  if (keys.has_prev() && sid == keys.sid_prev()) return 2;
  corium::Log::console(PSTR("Gateway: Known list is for another master, not used"));
  return 0;
}

// An entry of the list joined with what is in RAM
void Table::take_known(const Entry& e) {
  Row* r = find_row(e.id);
  if (!r) {
    if (known_count() >= GW_KNOWN_MAX) return;
    r = alloc(e.id, true);
    if (!r) return;
  }
  r->flags |= RF_KNOWN | ((e.flags & KF_PINNED) ? RF_PINNED : 0) | ((e.flags & KF_UPLINK) ? RF_UPLINK : 0);
  r->hw[0] = e.hwhash;
  memcpy(r->alias, e.alias, ALIAS_LEN);
  r->alias[ALIAS_LEN - 1] = 0;
  if (e.flags & KF_LATCH) {
    r->flags |= RF_LATCH | RF_ANCHOR;
    r->aboot = e.boot;
    r->aseq = e.seq;
  }
}

void Table::load_known() {
  if (!keys.has()) return;
  static Entry ent[GW_KNOWN_MAX];
  size_t n = 0;
  int from = read_known(ent, &n);
  for (size_t i = 0; from && i < n; i++) take_known(ent[i]);
  if (from == 2) (void)save_known();   // stamped with the new master
}

void Table::begin(const Now& now) {
  _now_s = now.s;
  _saved_s = now.s;
  blocks.begin();
  load_known();
  keys_changed();
}

void Table::tick(const Now& now) {
  _now_s = now.s;
  if ((_dirty || _unsaved) && keys.has() && now.s - _saved_s >= GW_ANCHOR_FLUSH_S) (void)save_known();
}

void Table::shutdown() {
  if ((_dirty || _unsaved) && keys.has()) (void)save_known();
}

// ---- what a user does

Op Table::blocks_op(BlockErr e) const {
  switch (e) {
    case BE_OK: return OP_OK;
    case BE_FULL: return OP_FULL;
    case BE_WRITE: return OP_WRITE;
    default: return OP_STATE;
  }
}

// A key change that worked is saved, then runs. One that did not save is taken back
Op Table::apply_keys(KeyErr e, const Masters& before, bool had, bool keep_known) {
  switch (e) {
    case KE_OK: break;
    case KE_HAVE: return OP_HAVE;
    case KE_NONE: return OP_NONE;
    case KE_PREV: return OP_PREV;
    case KE_SAME: return OP_SAME;
    default: return OP_CONFIRM;
  }
  if (persist && !persist(keys.save())) {
    keys.load(before);
    return OP_SAVE;
  }
  if (!keep_known && had) drop_known();
  if (!keep_known) load_known();
  keys_changed();
  if (!keep_known && known_count()) (void)save_known();   // pins from before the master are kept now
  if (keep_known) (void)save_known();   // a cut before this is covered, list reads with previous master too
  return OP_OK;
}

Op Table::make_master(Keys::Rand rnd) {
  if (keys.has()) return OP_HAVE;
  if (!blocks.ensure()) return blocks.state() == Blocks::B_BAD ? OP_STATE : OP_WRITE;
  Masters before = keys.save();
  Op r = apply_keys(keys.make(rnd), before, false, false);
  wipe(&before, sizeof(before));
  return r;
}

Op Table::set_master(const radio::MasterStr& cur, const radio::MasterStr* prev, bool confirm,
                     const uint32_t* blocked, size_t n_blocked) {
  if (keys.has() && !confirm) return OP_CONFIRM;
  if (prev && prev->gen == cur.gen) return OP_SAME;
  if (!blocks.ensure()) return blocks.state() == Blocks::B_BAD ? OP_STATE : OP_WRITE;
  BlockErr be = blocks.merge(blocked, n_blocked);
  if (be != BE_OK) return blocks_op(be);
  bool had = keys.has();
  Masters before = keys.save();
  Op r = apply_keys(keys.set(cur, prev, confirm), before, had, false);
  wipe(&before, sizeof(before));
  return r;
}

Op Table::rotate(Keys::Rand rnd) {
  Masters before = keys.save();
  Op r = apply_keys(keys.rotate(rnd), before, true, true);
  wipe(&before, sizeof(before));
  return r;
}

Op Table::clear_prev() {
  Masters before = keys.save();
  Op r = apply_keys(keys.clear_prev(), before, true, true);
  wipe(&before, sizeof(before));
  return r;
}

bool Table::show_key(uint32_t id, char out[radio::KEYSTR_CHARS + 1]) const {
  if (!keys.has() || !radio::id_ok(id) || id > radio::ID_MASK || blocks.has(id)) return false;
  radio::KeyStr k = {};
  k.gen = keys.held().cur;
  k.id = id;
  radio::node_key(keys.cur(), k.gen, id, k.node);
  const Row* r = find(id);
  k.start = (r && (r->flags & RF_ANCHOR)) ? (uint16_t)(r->aboot + 1) : 1;
  bool ok = radio::keystr_build(k, out);
  wipe(&k, sizeof(k));
  return ok;
}

Op Table::pin(uint32_t id) {
  if (!radio::id_ok(id) || id > radio::ID_MASK) return OP_NOROW;
  Row* r = find_row(id);
  if (r && (r->flags & RF_KNOWN)) return OP_OK;
  if (known_count() >= GW_KNOWN_MAX) return OP_FULL;
  if (!r) r = alloc(id, true);
  if (!r) return OP_FULL;
  r->flags |= RF_KNOWN | RF_PINNED;
  if (keys.has()) seat(*r);
  return save_known() ? OP_OK : OP_WRITE;
}

Op Table::forget(uint32_t id) {
  Row* r = find_row(id);
  if (!r) return OP_NOROW;
  bool known = (r->flags & RF_KNOWN) != 0;
  clear(*r);
  keys_changed();
  if (known && !save_known()) return OP_WRITE;
  return OP_OK;
}

Op Table::set_alias(uint32_t id, const char* text) {
  Row* r = find_row(id);
  if (!r || !(r->flags & RF_KNOWN)) return OP_NOROW;
  memset(r->alias, 0, ALIAS_LEN);
  size_t n = 0;
  for (const char* c = text; *c && n < ALIAS_LEN - 1; c++) {
    if (*c >= 0x20 && *c <= 0x7E) r->alias[n++] = *c;
  }
  return save_known() ? OP_OK : OP_WRITE;
}

Op Table::set_uplink(uint32_t id, bool on) {
  Row* r = find_row(id);
  if (!r || !(r->flags & RF_KNOWN)) return OP_NOROW;
  r->flags = (r->flags & ~RF_UPLINK) | (on ? RF_UPLINK : 0);
  return save_known() ? OP_OK : OP_WRITE;
}

Op Table::block(uint32_t id) {
  if (!radio::id_ok(id) || id > radio::ID_MASK) return OP_NOROW;
  BlockErr e = blocks.add(id, !keys.has());
  if (e != BE_OK) return blocks_op(e);
  Row* r = find_row(id);
  bool known = r && (r->flags & RF_KNOWN);
  if (r) clear(*r);
  keys_changed();
  if (known && !save_known()) return OP_WRITE;
  return OP_OK;
}

Op Table::unblock(uint32_t id) {
  return blocks_op(blocks.remove(id));
}

Op Table::new_blocks(const uint32_t* ids, size_t n) {
  return blocks.fresh(ids, n) ? OP_OK : OP_WRITE;
}

}
#endif
