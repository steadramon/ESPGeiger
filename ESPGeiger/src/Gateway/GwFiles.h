/*
  GwFiles.h - The gateway's files: the block list and the known list, both written staged.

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

#ifndef GW_FILES_H
#define GW_FILES_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "Radio/RadioLimits.h"

#ifdef ESPG_GATEWAY

namespace gw {

static constexpr char PATH_BLOCKS[] = "/blocks";
static constexpr char PATH_KNOWN[] = "/known";
static constexpr char PATH_KNOWN_BAD[] = "/known.bad";
static constexpr char SUFFIX_NEW[] = ".new";   // a write that did not land, never read back
static constexpr char SUFFIX_BAD[] = ".bad";   // a file that failed its check, kept to look at

// A buffer for one read or write of a file, given back when done. p is null when there was no room
struct Scratch {
  uint8_t* p;
  explicit Scratch(size_t n) : p((uint8_t*)malloc(n)) {}
  ~Scratch() { free(p); }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

// Whole file or none. The old file stands until the rename
bool stage_write(const char* path, const uint8_t* buf, size_t len);

enum Rd : uint8_t { RD_NONE, RD_OK, RD_BAD };
// RD_BAD = there, but cut, too big for cap or unreadable
Rd read_whole(const char* path, uint8_t* buf, size_t cap, size_t* n);
// path to path.bad, true = moved. With no .bad left an empty one marks it, restart still knows
bool set_aside(const char* path);

// ---- the block list
// magic, count (16 bit), 3 byte ids low byte first, crc16
static constexpr size_t BLOCK_HEAD = 6;
static constexpr size_t BLOCK_FILE_MAX = BLOCK_HEAD + 3 * GW_BLOCK_MAX + 2;

enum BlockErr : uint8_t { BE_OK, BE_FULL, BE_WRITE, BE_STATE, BE_NOROOM };

class Blocks {
public:
  // B_NOROOM: no memory to read it, file may be good, not overwritten
  enum State : uint8_t { B_NONE, B_OK, B_BAD, B_NOROOM };

  void begin();
  State state() const { return _state; }
  bool has(uint32_t id) const;
  uint16_t count() const { return _n; }
  uint32_t at(uint16_t i) const { return i < _n ? _ids[i] : 0; }

  // block an id, new list or old. no_list = may start one, no master to tie it to
  BlockErr add(uint32_t id, bool no_list);
  BlockErr remove(uint32_t id);
  // Backup ids joined in, one write. Needs a list
  BlockErr merge(const uint32_t* ids, size_t n);
  // An empty list when there is none. false = a list is unreadable or the write failed
  bool ensure();
  // The user's way out of an unreadable or missing list: the ids given, or none
  bool fresh(const uint32_t* ids, size_t n);

private:
  bool save();
  uint16_t find(uint32_t id) const;
  State _state = B_NONE;
  uint16_t _n = 0;
  uint32_t _ids[GW_BLOCK_MAX] = {};
};

// ---- the known list
// magic, store id (big endian), count (16 bit), entries, crc16
static constexpr size_t ALIAS_LEN = 16;
static constexpr size_t KNOWN_ENTRY = 29;
static constexpr size_t KNOWN_HEAD = 10;
static constexpr uint16_t GW_KNOWN_MAX = GW_ROWS - GW_ROOM_OPEN;
static constexpr size_t KNOWN_FILE_MAX = KNOWN_HEAD + KNOWN_ENTRY * GW_KNOWN_MAX + 2;

static constexpr uint8_t KF_PINNED = 1 << 0;
static constexpr uint8_t KF_LATCH = 1 << 1;
static constexpr uint8_t KF_UPLINK = 1 << 2;
static constexpr uint8_t KF_ALL = KF_PINNED | KF_LATCH | KF_UPLINK;

struct Entry {
  uint32_t id;
  uint8_t flags;
  uint32_t hwhash;
  char alias[ALIAS_LEN];   // text, the rest NUL
  uint16_t boot, seq;      // the anchor, 0 0 until a good tag
};

size_t known_encode(const Entry* e, size_t n, uint32_t sid, uint8_t* out, size_t cap);
// Everything checked or nothing taken: magic, length, crc, count, ids, flags, no id twice
bool known_decode(const uint8_t* b, size_t len, uint32_t* sid, Entry* e, size_t cap, size_t* n);

}

#endif
#endif
