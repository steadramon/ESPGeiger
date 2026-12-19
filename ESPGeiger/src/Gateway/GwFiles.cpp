/*
  GwFiles.cpp - The gateway's files.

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

#include "GwFiles.h"
#ifdef ESPG_GATEWAY
#include <stdio.h>
#include <string.h>
#include "Corium/Logger/Logger.h"
#include "Corium/System/Fs.h"
#include "Corium/Util/ByteIO.h"
#include "Corium/Util/Crc16.h"
#include "Radio/RadioFrame.h"

namespace gw {

static constexpr size_t PATH_MAX_LEN = 24;

static bool with_suffix(const char* path, const char* suffix, char (&out)[PATH_MAX_LEN]) {
  return snprintf(out, sizeof(out), "%s%s", path, suffix) < (int)sizeof(out);
}

// the file is what was meant to be in it
static bool holds(const char* path, const uint8_t* buf, size_t len) {
  File f = corium::Fs::openR(path);
  if (!f) return false;
  bool ok = f.size() == len;
  uint8_t chunk[64];
  for (size_t at = 0; ok && at < len; at += sizeof(chunk)) {
    size_t n = len - at < sizeof(chunk) ? len - at : sizeof(chunk);
    ok = (size_t)f.read(chunk, n) == n && memcmp(chunk, buf + at, n) == 0;
  }
  f.close();
  return ok;
}

bool stage_write(const char* path, const uint8_t* buf, size_t len) {
  char staged[PATH_MAX_LEN];
  if (!with_suffix(path, SUFFIX_NEW, staged)) return false;
  if (!corium::Fs::writeWhole(staged, buf, len)) return false;
  if (corium::Fs::rename(staged, path)) return true;
  // renamed, dir sync failed: flash has the new file, caller keeps it
  if (!corium::Fs::exists(staged) && holds(path, buf, len)) {
    corium::Log::console(PSTR("Gateway: %s moved, not synced"), path);
    return true;
  }
  (void)corium::Fs::remove(staged);
  return false;
}

Rd read_whole(const char* path, uint8_t* buf, size_t cap, size_t* n) {
  *n = 0;
  if (!corium::Fs::exists(path)) return RD_NONE;
  File f = corium::Fs::openR(path);
  if (!f) return RD_BAD;
  size_t size = f.size();
  bool ok = size <= cap && (size_t)f.read(buf, size) == size;
  f.close();
  if (!ok) return RD_BAD;
  *n = size;
  return RD_OK;
}

bool set_aside(const char* path) {
  char bad[PATH_MAX_LEN];
  if (!with_suffix(path, SUFFIX_BAD, bad)) return false;
  if (corium::Fs::rename(path, bad)) return true;
  if (!corium::Fs::remove(path)) return false;
  corium::Fs::touch(bad);   // nothing to look at, but a restart finds it was set aside
  return true;
}

// ---- block list

static constexpr uint8_t BLOCK_MAGIC[4] = {'E', 'G', 'B', '1'};

static size_t block_encode(const uint32_t* ids, uint16_t n, uint8_t* out) {
  memcpy(out, BLOCK_MAGIC, sizeof(BLOCK_MAGIC));
  wrLe16(out + 4, n);
  size_t at = BLOCK_HEAD;
  for (uint16_t i = 0; i < n; i++, at += 3) {
    out[at] = (uint8_t)ids[i];
    out[at + 1] = (uint8_t)(ids[i] >> 8);
    out[at + 2] = (uint8_t)(ids[i] >> 16);
  }
  wrLe16(out + at, crc16(out, at));
  return at + 2;
}

// The ids of a list file, all of it checked or none
static bool block_decode(const uint8_t* buf, size_t len, uint32_t* ids, uint16_t* n) {
  if (len < BLOCK_HEAD + 2 || memcmp(buf, BLOCK_MAGIC, sizeof(BLOCK_MAGIC)) != 0) return false;
  uint16_t count = rdLe16(buf + 4);
  if (count > GW_BLOCK_MAX || len != BLOCK_HEAD + 3u * count + 2) return false;
  if (crc16(buf, len - 2) != rdLe16(buf + len - 2)) return false;
  for (uint16_t i = 0; i < count; i++) {
    const uint8_t* p = buf + BLOCK_HEAD + 3u * i;
    ids[i] = p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    if (!radio::id_ok(ids[i])) return false;
    for (uint16_t j = 0; j < i; j++) {
      if (ids[j] == ids[i]) return false;
    }
  }
  *n = count;
  return true;
}

void Blocks::begin() {
  Scratch s(BLOCK_FILE_MAX);
  uint8_t* buf = s.p;
  _n = 0;
  if (!buf) {
    _state = B_NOROOM;   // no room: nothing taken, file untouched
    return;
  }
  size_t len;
  Rd r = read_whole(PATH_BLOCKS, buf, BLOCK_FILE_MAX, &len);
  if (r == RD_NONE) {
    char bad[PATH_MAX_LEN];
    _state = with_suffix(PATH_BLOCKS, SUFFIX_BAD, bad) && corium::Fs::exists(bad) ? B_BAD : B_NONE;
    return;
  }
  if (r != RD_OK || !block_decode(buf, len, _ids, &_n)) {
    _n = 0;
    _state = B_BAD;
    (void)set_aside(PATH_BLOCKS);
    return;
  }
  _state = B_OK;
}

uint16_t Blocks::find(uint32_t id) const {
  for (uint16_t i = 0; i < _n; i++) {
    if (_ids[i] == id) return i;
  }
  return 0xFFFF;
}

bool Blocks::has(uint32_t id) const {
  return find(id) != 0xFFFF;
}

bool Blocks::save() {
  Scratch s(BLOCK_FILE_MAX);
  if (!s.p) return false;
  size_t len = block_encode(_ids, _n, s.p);
  return stage_write(PATH_BLOCKS, s.p, len);
}

BlockErr Blocks::add(uint32_t id, bool no_list) {
  if (_state == B_NOROOM) return BE_NOROOM;
  if (_state == B_BAD || (_state == B_NONE && !no_list)) return BE_STATE;
  if (id > radio::ID_MASK) return BE_STATE;
  if (has(id)) return BE_OK;
  if (_n >= GW_BLOCK_MAX) return BE_FULL;
  _ids[_n++] = id;
  if (save()) {
    _state = B_OK;
    return BE_OK;
  }
  _n--;
  return BE_WRITE;
}

BlockErr Blocks::remove(uint32_t id) {
  if (_state == B_NOROOM) return BE_NOROOM;
  if (_state != B_OK) return BE_STATE;
  uint16_t at = find(id);
  if (at == 0xFFFF) return BE_OK;
  uint32_t gone = _ids[at];
  _ids[at] = _ids[_n - 1];
  _n--;
  if (save()) return BE_OK;
  _ids[_n++] = _ids[at];
  _ids[at] = gone;
  return BE_WRITE;
}

BlockErr Blocks::merge(const uint32_t* ids, size_t n) {
  if (_state == B_NOROOM) return BE_NOROOM;
  if (_state != B_OK) return BE_STATE;
  uint16_t had = _n;
  for (size_t i = 0; i < n; i++) {
    if (!radio::id_ok(ids[i]) || ids[i] > radio::ID_MASK || has(ids[i])) continue;
    if (_n >= GW_BLOCK_MAX) {
      _n = had;
      return BE_FULL;
    }
    _ids[_n++] = ids[i];
  }
  if (_n == had || save()) return BE_OK;
  _n = had;
  return BE_WRITE;
}

bool Blocks::ensure() {
  if (_state == B_OK) return true;
  if (_state == B_BAD || _state == B_NOROOM) return false;
  _n = 0;
  if (!save()) return false;
  _state = B_OK;
  return true;
}

bool Blocks::fresh(const uint32_t* ids, size_t n) {
  if (_state == B_NOROOM) return false;
  uint32_t keep[GW_BLOCK_MAX];
  uint16_t had = _n;
  State was = _state;
  memcpy(keep, _ids, sizeof(uint32_t) * had);
  _n = 0;
  for (size_t i = 0; i < n && _n < GW_BLOCK_MAX; i++) {
    if (radio::id_ok(ids[i]) && !has(ids[i])) _ids[_n++] = ids[i];
  }
  if (save()) {
    char bad[PATH_MAX_LEN];
    if (with_suffix(PATH_BLOCKS, SUFFIX_BAD, bad)) (void)corium::Fs::remove(bad);
    _state = B_OK;
    return true;
  }
  memcpy(_ids, keep, sizeof(uint32_t) * had);
  _n = had;
  _state = was;
  return false;
}

// ---- known list

static constexpr uint8_t KNOWN_MAGIC[4] = {'E', 'G', 'K', '1'};
static constexpr size_t E_FLAGS = 4;
static constexpr size_t E_HW = 5;
static constexpr size_t E_ALIAS = 9;
static constexpr size_t E_BOOT = 25;
static constexpr size_t E_SEQ = 27;
static_assert(E_SEQ + 2 == KNOWN_ENTRY, "entry layout");

size_t known_encode(const Entry* e, size_t n, uint32_t sid, uint8_t* out, size_t cap) {
  size_t need = KNOWN_HEAD + KNOWN_ENTRY * n + 2;
  if (n > GW_KNOWN_MAX || need > cap) return 0;
  memcpy(out, KNOWN_MAGIC, sizeof(KNOWN_MAGIC));
  wrBe32(out + 4, sid);
  wrLe16(out + 8, (uint16_t)n);
  for (size_t i = 0; i < n; i++) {
    uint8_t* p = out + KNOWN_HEAD + KNOWN_ENTRY * i;
    wrLe32(p, e[i].id);
    p[E_FLAGS] = e[i].flags;
    wrLe32(p + E_HW, e[i].hwhash);
    memcpy(p + E_ALIAS, e[i].alias, ALIAS_LEN);
    wrLe16(p + E_BOOT, e[i].boot);
    wrLe16(p + E_SEQ, e[i].seq);
  }
  wrLe16(out + need - 2, crc16(out, need - 2));
  return need;
}

static bool entry_ok(const Entry& x, const Entry* before, size_t n) {
  if (!radio::id_ok(x.id) || x.id > radio::ID_MASK || (x.flags & ~KF_ALL)) return false;
  for (size_t j = 0; j < n; j++) {
    if (before[j].id == x.id) return false;
  }
  return true;
}

bool known_decode(const uint8_t* b, size_t len, uint32_t* sid, Entry* e, size_t cap, size_t* n) {
  if (len < KNOWN_HEAD + 2 || memcmp(b, KNOWN_MAGIC, sizeof(KNOWN_MAGIC)) != 0) return false;
  size_t count = rdLe16(b + 8);
  if (count > cap || len != KNOWN_HEAD + KNOWN_ENTRY * count + 2) return false;
  if (crc16(b, len - 2) != rdLe16(b + len - 2)) return false;
  for (size_t i = 0; i < count; i++) {
    const uint8_t* p = b + KNOWN_HEAD + KNOWN_ENTRY * i;
    Entry& x = e[i];
    x.id = rdLe32(p);
    x.flags = p[E_FLAGS];
    x.hwhash = rdLe32(p + E_HW);
    memcpy(x.alias, p + E_ALIAS, ALIAS_LEN);
    x.boot = rdLe16(p + E_BOOT);
    x.seq = rdLe16(p + E_SEQ);
    if (!entry_ok(x, e, i)) return false;
  }
  *sid = rdBe32(b + 4);
  *n = count;
  return true;
}

}
#endif
