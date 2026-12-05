/*
  FwUpdateKept - what the update keeps over restarts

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

#include "Corium/Net/FwUpdate.h"

#if CORIUM_FW_UPDATE

#include <string.h>
#include <Arduino.h>
#include "Corium/System/Fs.h"
#include "Corium/Util/Bytes.h"

namespace {

using namespace corium::fwu;

const char KEPT_PATH[] PROGMEM = "/fwkeep";   // not a pref, not in an export
const uint32_t KEPT_MAGIC1 = 0x314B5746;      // "FWK1", no alpha slot, read only
const uint32_t KEPT_MAGIC = 0x324B5746;       // "FWK2"
const uint8_t KEPT_LEN1 = 4 + 1 + 4 + 4 + PUB_LEN + 2 * HASH_LEN + 4;
const uint8_t ALPHA_AT = KEPT_LEN1 - 4;       // FWK2 goes on from here: seq, kid, key
const uint8_t KEPT_LEN = KEPT_LEN1 + 4 + 4 + PUB_LEN;
const uint8_t KEPT_FLAGS = Kept::HAS_KEY | Kept::HAS_TRIED | Kept::HAS_FAILED | Kept::HAS_AKEY;

bool zero(const uint8_t* p, size_t n) {
  uint8_t x = 0;
  for (size_t i = 0; i < n; i++) x |= p[i];
  return x == 0;
}

void pack(const Kept& k, uint8_t* b) {
  wrLe32(b, KEPT_MAGIC);
  b[4] = k.has;
  wrLe32(b + 5, k.seq);
  wrLe32(b + 9, k.kid);
  memcpy(b + 13, k.kpub, PUB_LEN);
  memcpy(b + 13 + PUB_LEN, k.tried, HASH_LEN);
  memcpy(b + 13 + PUB_LEN + HASH_LEN, k.failed, HASH_LEN);
  wrLe32(b + ALPHA_AT, k.aseq);
  wrLe32(b + ALPHA_AT + 4, k.akid);
  memcpy(b + ALPHA_AT + 8, k.akpub, PUB_LEN);
  wrLe32(b + KEPT_LEN - 4, crc32Update(0, b, KEPT_LEN - 4));
}

// A key slot: a serial and a key together, or neither
bool slot_ok(bool has, uint32_t kid, const uint8_t* kpub) {
  return has ? kid != 0 : kid == 0 && zero(kpub, PUB_LEN);
}

// One spelling each: a field that isn't there is zero. FWK1 is the same with the alpha slot empty
bool unpack(const uint8_t* b, size_t n, Kept* k) {
  bool v1 = n == KEPT_LEN1 && rdLe32(b) == KEPT_MAGIC1;
  if (!v1 && !(n == KEPT_LEN && rdLe32(b) == KEPT_MAGIC)) return false;
  if (rdLe32(b + n - 4) != crc32Update(0, b, n - 4)) return false;
  memset(k, 0, sizeof(*k));
  k->has = b[4];
  k->seq = rdLe32(b + 5);
  k->kid = rdLe32(b + 9);
  memcpy(k->kpub, b + 13, PUB_LEN);
  memcpy(k->tried, b + 13 + PUB_LEN, HASH_LEN);
  memcpy(k->failed, b + 13 + PUB_LEN + HASH_LEN, HASH_LEN);
  if (!v1) {
    k->aseq = rdLe32(b + ALPHA_AT);
    k->akid = rdLe32(b + ALPHA_AT + 4);
    memcpy(k->akpub, b + ALPHA_AT + 8, PUB_LEN);
  }
  if (k->has & ~KEPT_FLAGS) return false;   // FWK1 with an alpha flag has no serial for it, slot_ok says no
  if (!slot_ok(k->has & Kept::HAS_KEY, k->kid, k->kpub)) return false;
  if (!slot_ok(k->has & Kept::HAS_AKEY, k->akid, k->akpub)) return false;
  if (!(k->has & Kept::HAS_TRIED) && !zero(k->tried, HASH_LEN)) return false;
  if (!(k->has & Kept::HAS_FAILED) && !zero(k->failed, HASH_LEN)) return false;
  return true;
}

}  // namespace

corium::fwu::Load corium::fwu::keptLoad(Kept* k) {
  memset(k, 0, sizeof(*k));
  File f = corium::Fs::openR(FPSTR(KEPT_PATH));
  if (!f) return LOAD_NONE;
  uint8_t b[KEPT_LEN + 1];
  size_t n = f.read(b, sizeof(b));   // one more than a record, so a long file shows
  f.close();
  Kept got;
  if (!unpack(b, n, &got)) return LOAD_BAD;
  *k = got;
  return LOAD_OK;
}

// Same record as the file holds, in either format: no write
bool corium::fwu::keptSave(const Kept& k) {
  uint8_t b[KEPT_LEN];
  pack(k, b);
  File f = corium::Fs::openR(FPSTR(KEPT_PATH));
  if (f) {
    uint8_t old[KEPT_LEN + 1];
    size_t n = f.read(old, sizeof(old));
    f.close();
    Kept got;
    uint8_t again[KEPT_LEN];
    if (unpack(old, n, &got)) {
      pack(got, again);
      if (memcmp(again, b, KEPT_LEN) == 0) return true;
    }
  }
  return corium::Fs::writeWhole(FPSTR(KEPT_PATH), b, KEPT_LEN);
}

#endif
