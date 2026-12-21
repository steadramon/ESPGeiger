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
#include "Corium/System/Fs.h"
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
  if (c == C_ACCEPT) _accept_s = _now_s;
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

Count Table::note_dgram() {
  return bump(C_DGRAM);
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
  // plain frames can be forged, counts once a good tag anchors the row
  if (row && (row->flags & RF_ANCHOR) && dup(*row, boot, f.seq, rx.medium)) return bump(C_DUP);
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
  if (_known_bad != KB_OK && !GW_BADKNOWN_PLAIN) return refuse(C_BADLIST, f.id, now, 0, 0);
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

// first good tag: what unchecked frames left in the row goes
void Table::unseen(Row& r) {
  r.dn = r.dat = 0;
  memset(r.tally, 0, sizeof(r.tally));
  r.boots = 0;
  r.cadence = 0;
  r.media = 0;
  r.flags &= ~RF_HEARD;
}

// The frame is taken
void Table::accept(Row& r, const Frame& f, const Rx& rx, const Now& now, bool l1, radio::Slot slot) {
  if (l1 && !(r.flags & RF_ANCHOR)) unseen(r);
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
    if (known_count() >= GW_KNOWN_MAX) return;   // shown, not learned: the page says the list is full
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
  if (!ok) {
    corium::Log::console(PSTR("Gateway: Known list not saved"));
    return;
  }
  _dirty = false;
  if (_known_bad != KB_OK && (GW_BADKNOWN_END || _user)) {   // saved whole again: the set aside one is not wanted
    _known_bad = KB_OK;
    if (!corium::Fs::remove(PATH_KNOWN_BAD)) corium::Log::console(PSTR("Gateway: Old known list stays"));
  }
}

static uint8_t kflags(uint16_t f) {
  return (uint8_t)(((f & RF_PINNED) ? KF_PINNED : 0) | ((f & RF_LATCH) ? KF_LATCH : 0) | ((f & RF_UPLINK) ? KF_UPLINK : 0));
}

bool Table::save_known() {
  if (!keys.has()) return true;   // pins stay in RAM
  if (_known_bad == KB_NOROOM) {   // the file was never read, what is held now is not all of it
    _unsaved = true;
    return false;
  }
  Scratch es(sizeof(Entry) * GW_KNOWN_MAX), bs(KNOWN_FILE_MAX);
  if (!es.p || !bs.p) {
    note_save(false);
    return false;
  }
  Entry* ent = reinterpret_cast<Entry*>(es.p);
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
  size_t len = known_encode(ent, n, keys.sid(), bs.p, KNOWN_FILE_MAX);
  bool ok = len && stage_write(PATH_KNOWN, bs.p, len);
  note_save(ok);
  return ok;
}

// false = something to save did not save. A list that was never read has nothing to flush
bool Table::flush_anchors() {
  if (!(_dirty || _unsaved) || !keys.has() || _known_bad == KB_NOROOM) return true;
  return save_known();
}

void Table::drop_known() {
  for (Row& r : _rows) {
    if (r.id && (r.flags & RF_KNOWN)) clear(r);
  }
}

// list on flash: 1 = taken, 2 = previous master's, 3 = another's, 0 = none.
// unreadable, cut, over size or damaged: set aside, gateway says so
int Table::read_known(Entry* ent, size_t* n) {
  Scratch bs(KNOWN_FILE_MAX);
  if (!bs.p) {
    _known_bad = KB_NOROOM;
    return 0;
  }
  size_t len;
  Rd rd = read_whole(PATH_KNOWN, bs.p, KNOWN_FILE_MAX, &len);
  if (rd == RD_NONE) {   // none = first boot, unless one was set aside
    if (corium::Fs::exists(PATH_KNOWN_BAD)) _known_bad = KB_DAMAGED;
    return 0;
  }
  uint32_t sid = 0;
  if (rd != RD_OK || !known_decode(bs.p, len, &sid, ent, GW_KNOWN_MAX, n)) {
    corium::Log::console(PSTR("Gateway: Known list damaged, set aside"));
    (void)set_aside(PATH_KNOWN);
    _known_bad = KB_DAMAGED;
    return 0;
  }
  bool cur = sid == keys.sid();
  if (cur || (keys.has_prev() && sid == keys.sid_prev())) {
    if (corium::Fs::exists(PATH_KNOWN_BAD)) _known_bad = KB_DAMAGED;   // the old one is still not dealt with
    return cur ? 1 : 2;
  }
  corium::Log::console(PSTR("Gateway: Known list is for another master, not used"));
  _known_bad = KB_FOREIGN;   // the save that replaces it fixes this
  return 3;
}

// An entry of the list joined with what is in RAM
void Table::take_known(const Entry& e) {
  if (blocks.has(e.id)) return;
  Row* r = find_row(e.id);
  if ((!r || !(r->flags & RF_KNOWN)) && known_count() >= GW_KNOWN_MAX) return;
  if (!r) {
    r = alloc(e.id, true);
    if (!r) return;
  }
  r->flags |= RF_KNOWN | ((e.flags & KF_PINNED) ? RF_PINNED : 0) | ((e.flags & KF_UPLINK) ? RF_UPLINK : 0);
  r->hw[0] = e.hwhash;
  memcpy(r->alias, e.alias, ALIAS_LEN);
  r->alias[ALIAS_LEN - 1] = 0;
  if (e.flags & KF_LATCH) {
    if (!(r->flags & RF_ANCHOR)) unseen(*r);
    r->flags |= RF_LATCH | RF_ANCHOR;
    r->aboot = e.boot;
    r->aseq = e.seq;
  }
}

struct KnownPin {
  uint32_t id;
  uint8_t flags;
  char alias[ALIAS_LEN];
};

// Pins made with no master are set aside, so the file gets the room first
uint16_t Table::stash_pins(KnownPin* pins) {
  uint16_t np = 0;
  for (Row& r : _rows) {
    if (!r.id || !(r.flags & RF_KNOWN) || np >= GW_KNOWN_MAX) continue;
    pins[np].id = r.id;
    pins[np].flags = kflags(r.flags);
    memcpy(pins[np].alias, r.alias, ALIAS_LEN);
    np++;
    r.flags &= ~(RF_KNOWN | RF_PINNED | RF_UPLINK | RF_LATCH);
  }
  return np;
}

// What room is left takes them. Gives the pins that did not fit
uint16_t Table::restore_pins(const KnownPin* pins, uint16_t np) {
  uint16_t lost = 0;
  for (uint16_t i = 0; i < np; i++) {
    Row* r = find_row(pins[i].id);
    if (r && (r->flags & RF_KNOWN)) continue;   // the file had it
    if (blocks.has(pins[i].id)) continue;
    if (!r || known_count() >= GW_KNOWN_MAX) {
      lost++;
      continue;
    }
    r->flags |= RF_KNOWN | ((pins[i].flags & KF_PINNED) ? RF_PINNED : 0) | ((pins[i].flags & KF_UPLINK) ? RF_UPLINK : 0);
    memcpy(r->alias, pins[i].alias, ALIAS_LEN);
  }
  return lost;
}

// The file first, then the pins. Gives the pins that did not fit
uint16_t Table::load_known(bool boot) {
  _known_bad = KB_OK;
  if (!keys.has()) return 0;
  Scratch es(sizeof(Entry) * GW_KNOWN_MAX), ps(sizeof(KnownPin) * GW_KNOWN_MAX);
  if (!es.p || !ps.p) {
    _known_bad = KB_NOROOM;
    return 0;
  }
  Entry* ent = reinterpret_cast<Entry*>(es.p);
  KnownPin* pins = reinterpret_cast<KnownPin*>(ps.p);
  uint16_t np = stash_pins(pins);
  size_t n = 0;
  int from = read_known(ent, &n);
  for (size_t i = 0; (from == 1 || from == 2) && i < n; i++) take_known(ent[i]);
  uint16_t lost = restore_pins(pins, np);
  if (lost) corium::Log::console(PSTR("Gateway: %u pins did not fit the known list"), (unsigned)lost);
  if (from == 2 || (from == 3 && !boot)) (void)save_known();   // stamped with the new master
  return lost;
}

void Table::reload_keys(const Masters& m) {
  (void)flush_anchors();
  keys.load(m);
  drop_known();
  (void)load_known(false);
  keys_changed();
}

void Table::begin(const Now& now) {
  _now_s = now.s;
  _accept_s = now.s;
  _saved_s = now.s;
  _nforget = 0;
  blocks.begin();
  (void)load_known(true);
  keys_changed();
}

void Table::tick(const Now& now) {
  _now_s = now.s;
  refillToken(now.ms, _derive_last, _derive_tokens, GW_DERIVE_EVERY_MS, GW_DERIVE_BURST);   // idle across the ms wrap
  run_forgets();
  if ((_dirty || _unsaved) && keys.has() && now.s - _saved_s >= GW_ANCHOR_FLUSH_S) (void)save_known();
}

void Table::shutdown() {
  run_forgets();
  if ((_dirty || _unsaved) && keys.has()) (void)save_known();
}

// ---- what a user does

Op Table::blocks_op(BlockErr e) const {
  switch (e) {
    case BE_OK: return OP_OK;
    case BE_FULL: return OP_FULL;
    case BE_WRITE: return OP_WRITE;
    case BE_NOROOM: return OP_NOROOM;
    default: return OP_STATE;
  }
}

Op Table::key_op(KeyErr e) const {
  switch (e) {
    case KE_OK: return OP_OK;
    case KE_HAVE: return OP_HAVE;
    case KE_NONE: return OP_NONE;
    case KE_PREV: return OP_PREV;
    case KE_SAME: return OP_SAME;
    case KE_RAND:
      corium::Log::console(PSTR("Gateway: The random source gave nothing usable, no master made"));
      return OP_RAND;
    default: return OP_CONFIRM;
  }
}

// A key change that worked is saved, then runs. One that did not save is taken back
Op Table::apply_keys(KeyErr e, const Masters& before, bool had, bool keep_known) {
  if (e != KE_OK) return key_op(e);
  if (!persist_keys(before)) return OP_SAVE;
  return run_keys(had, keep_known);
}

bool Table::persist_keys(const Masters& before) {
  Masters now = keys.save();
  bool saved = !persist || persist(now);
  wipe(&now, sizeof(now));
  if (!saved) keys.load(before);
  return saved;
}

Op Table::run_keys(bool had, bool keep_known) {
  if (!keep_known && had) drop_known();
  uint16_t lost = keep_known ? 0 : load_known(false);
  keys_changed();
  if (!keep_known && known_count()) (void)save_known();   // pins from before the master are kept now
  if (keep_known) (void)save_known();   // a cut before this is covered, list reads with previous master too
  return lost ? OP_PINS : OP_OK;
}

// A new master: a list first, the master saved, then the ids blocked. Ids that fail leave the master in place
Op Table::new_master(KeyErr e, const Masters& before, bool had, const uint32_t* blocked, size_t n) {
  if (e != KE_OK) return key_op(e);
  if (!blocks.ensure()) {
    keys.load(before);
    return lists_op();
  }
  if (!persist_keys(before)) return OP_SAVE;
  Op op = add_blocked(blocked, n);
  Op ran = run_keys(had, false);
  if (op == OP_WRITE) return OP_MWRITE;
  if (op == OP_FULL) return OP_MFULL;
  return op != OP_OK ? op : ran;
}

// Why a list could not be had
Op Table::lists_op() const {
  switch (blocks.state()) {
    case Blocks::B_BAD: return OP_STATE;
    case Blocks::B_NOROOM: return OP_NOROOM;
    default: return OP_WRITE;
  }
}

// The ids go in the list, and their rows are gone
Op Table::add_blocked(const uint32_t* blocked, size_t n) {
  BlockErr be = blocks.merge(blocked, n);
  if (be != BE_OK) return blocks_op(be);
  bool known = false;
  for (size_t i = 0; i < n; i++) {   // what the master brings in is saved after it, these just go
    Row* r = radio::id_ok(blocked[i]) ? find_row(blocked[i]) : nullptr;
    if (!r) continue;
    known = known || (r->flags & RF_KNOWN);
    clear(*r);
  }
  if (known) _unsaved = true;   // master's save has none to write, the tick sees to it
  return OP_OK;
}

Op Table::make_master(Keys::Rand rnd) {
  Act act(_user);
  Masters before = keys.save();
  Op op = new_master(keys.make(rnd), before, false, nullptr, 0);
  wipe(&before, sizeof(before));
  return op;
}

Op Table::set_master(const radio::MasterStr& cur, const radio::MasterStr* prev, bool confirm,
                     const uint32_t* blocked, size_t n_blocked) {
  if (!flush_anchors()) return OP_WRITE;
  Act act(_user);
  bool had = keys.has();
  Masters before = keys.save();
  Op op = new_master(keys.set(cur, prev, confirm), before, had, blocked, n_blocked);
  wipe(&before, sizeof(before));
  return op;
}

Op Table::rotate(Keys::Rand rnd) {
  Act act(_user);
  Masters before = keys.save();
  Op r = apply_keys(keys.rotate(rnd), before, true, true);
  wipe(&before, sizeof(before));
  return r;
}

Op Table::clear_prev() {
  // list is stamped with previous master till the restamp lands, else it would go
  if (keys.has_prev() && _unsaved && !save_known()) return OP_WRITE;
  Act act(_user);
  Masters before = keys.save();
  Op r = apply_keys(keys.clear_prev(), before, true, true);
  wipe(&before, sizeof(before));
  return r;
}

bool Table::id_free(uint32_t id) const {
  return radio::id_ok(id) && id <= radio::ID_MASK && blocks_open() && !blocks.has(id);
}

bool Table::show_key(uint32_t id, char out[radio::KEYSTR_CHARS + 1]) const {
  if (!keys.has() || !id_free(id)) return false;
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
  Act act(_user);
  if (!id_free(id)) return OP_NOROW;
  Row* r = find_row(id);
  if (r && (r->flags & RF_KNOWN)) return OP_OK;
  if (known_count() >= GW_KNOWN_MAX) return OP_FULL;
  if (!r) r = alloc(id, true);
  if (!r) return OP_FULL;
  r->flags |= RF_KNOWN | RF_PINNED;
  if (keys.has()) seat(*r);
  return save_known() ? OP_OK : OP_WRITE;
}

// The row goes. known = it was known, the list wants a save
bool Table::drop_row(uint32_t id, bool* known) {
  Row* r = find_row(id);
  if (!r) return false;
  if (r->flags & RF_KNOWN) *known = true;
  clear(*r);
  return true;
}

Op Table::forget(uint32_t id) {
  bool known = false;
  if (!drop_row(id, &known)) return OP_NOROW;
  keys_changed();
  if (known && !save_known()) return OP_WRITE;
  return OP_OK;
}

// Everything queued goes at once: the caches and the list are done once
void Table::run_forgets() {
  uint8_t n = _nforget;
  _nforget = 0;
  bool known = false, any = false;
  for (uint8_t i = 0; i < n; i++) any = drop_row(_forget[i], &known) || any;
  if (!any) return;
  keys_changed();
  if (known && !save_known()) corium::Log::console(PSTR("Gateway: Forget not saved"));
}

Op Table::queue_forget(uint32_t id) {
  if (!find_row(id)) return OP_NOROW;
  for (uint8_t i = 0; i < _nforget; i++) {
    if (_forget[i] == id) return OP_OK;
  }
  if (_nforget >= sizeof(_forget) / sizeof(_forget[0])) return OP_QUEUE;
  _forget[_nforget++] = id;
  return OP_OK;
}

Op Table::carry_on() {
  if (_known_bad == KB_NOROOM) return OP_NOROOM;
  if (_known_bad == KB_OK) return OP_OK;
  Act act(_user);
  return save_known() ? OP_OK : OP_WRITE;
}

Op Table::set_alias(uint32_t id, const char* text) {
  Act act(_user);
  Row* r = find_row(id);
  if (!r || !(r->flags & RF_KNOWN)) return OP_NOROW;
  char a[ALIAS_LEN] = {};
  size_t n = 0;
  for (const char* c = text; *c && n < ALIAS_LEN - 1; c++) {
    if (*c >= 0x20 && *c <= 0x7E) a[n++] = *c;
  }
  if (!_unsaved && memcmp(a, r->alias, ALIAS_LEN) == 0) return OP_OK;
  memcpy(r->alias, a, ALIAS_LEN);
  return save_known() ? OP_OK : OP_WRITE;
}

Op Table::set_uplink(uint32_t id, bool on) {
  Act act(_user);
  Row* r = find_row(id);
  if (!r || !(r->flags & RF_KNOWN)) return OP_NOROW;
  uint16_t f = (r->flags & ~RF_UPLINK) | (on ? RF_UPLINK : 0);
  if (!_unsaved && f == r->flags) return OP_OK;
  r->flags = f;
  return save_known() ? OP_OK : OP_WRITE;
}

// Ids that were just blocked lose their rows and entries, and the caches go
Op Table::after_blocks(const uint32_t* ids, size_t n) {
  bool known = false;
  for (size_t i = 0; i < n; i++) {
    Row* r = radio::id_ok(ids[i]) ? find_row(ids[i]) : nullptr;
    if (!r) continue;
    known = known || (r->flags & RF_KNOWN);
    clear(*r);
  }
  keys_changed();
  if (known && !save_known()) return OP_WRITE;
  return OP_OK;
}

Op Table::block(uint32_t id) {
  if (!radio::id_ok(id) || id > radio::ID_MASK) return OP_NOROW;
  BlockErr e = blocks.add(id, !keys.has());
  if (e != BE_OK) return blocks_op(e);
  return after_blocks(&id, 1);
}

Op Table::unblock(uint32_t id) {
  return blocks_op(blocks.remove(id));
}

Op Table::merge_blocks(const uint32_t* ids, size_t n) {
  if (!keys.has() && !blocks.ensure()) return lists_op();   // no master: a list is started, as Block does
  BlockErr e = blocks.merge(ids, n);
  if (e != BE_OK) return blocks_op(e);
  return after_blocks(ids, n);
}

// Only where there is no good list: a good one is not thrown away by a button
Op Table::new_blocks(const uint32_t* ids, size_t n) {
  if (blocks.state() == Blocks::B_OK) return OP_STATE;
  if (!blocks.fresh(ids, n)) return blocks.state() == Blocks::B_NOROOM ? OP_NOROOM : OP_WRITE;
  return after_blocks(ids, n);
}

}
#endif
