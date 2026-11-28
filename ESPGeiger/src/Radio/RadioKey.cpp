/*
  RadioKey.cpp - see header.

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

#ifdef RADIO_CODEC

#include "Radio/RadioKey.h"
#include "Corium/Util/ByteIO.h"
#include "Corium/Util/Crc16.h"
#include "Corium/Util/Sha256.h"
#include "Corium/Util/Wipe.h"
#include <new>
#include <string.h>

namespace radio {

static constexpr size_t OFF_FLAGS = 11;
static constexpr size_t OFF_PLEN = 13;
static constexpr size_t KEYSTR_CRC_AT = KEYSTR_BYTES - 2;
static constexpr size_t MSTR_CRC_AT = MSTR_BYTES - 2;

struct Part {
  const uint8_t* p;
  size_t n;
};

// HMAC-SHA256 of the parts, first outn bytes. Hasher keeps the key, wiped after
static void mac(const uint8_t* key, size_t klen, const Part* parts, size_t np, uint8_t* out, size_t outn) {
  alignas(Sha256Class) uint8_t store[sizeof(Sha256Class)];
  Sha256Class* sha = new (store) Sha256Class;
  sha->initHmac(key, (int)klen);
  for (size_t i = 0; i < np; i++) sha->write(parts[i].p, parts[i].n);
  memcpy(out, sha->resultHmac(), outn);
  sha->~Sha256Class();
  wipe(store, sizeof(store));
}

static void label_mac(const uint8_t* key, size_t klen, const char* label, size_t n, uint8_t* out, size_t outn) {
  Part p = {(const uint8_t*)label, n};
  mac(key, klen, &p, 1, out, outn);
}

static bool same(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t diff = 0;
  for (size_t i = 0; i < n; i++) diff |= a[i] ^ b[i];
  return diff == 0;
}

void node_key(const uint8_t master[MASTER_LEN], uint8_t gen, uint32_t id, uint8_t out[KEY_LEN]) {
  uint8_t tail[4];
  ByteWriter w(tail, sizeof(tail));
  w.u8(gen);
  w.le24(id);
  Part p[2] = {{(const uint8_t*)L_NODE, sizeof(L_NODE) - 1}, {tail, sizeof(tail)}};
  mac(master, MASTER_LEN, p, 2, out, KEY_LEN);
}

void up_key(const uint8_t node[KEY_LEN], uint8_t out[KEY_LEN]) {
  label_mac(node, KEY_LEN, L_UP, sizeof(L_UP) - 1, out, KEY_LEN);
}

void dl_key(const uint8_t node[KEY_LEN], uint8_t out[KEY_LEN]) {
  label_mac(node, KEY_LEN, L_DL, sizeof(L_DL) - 1, out, KEY_LEN);
}

uint32_t store_id(const uint8_t master[MASTER_LEN]) {
  uint8_t b[SID_LEN];
  label_mac(master, MASTER_LEN, L_SID, sizeof(L_SID) - 1, b, SID_LEN);
  return rdBe32(b);
}

void tag(const uint8_t key[KEY_LEN], const uint8_t* frame, size_t plen, uint8_t label, uint8_t out[TAG_LEN]) {
  Part p[2] = {{frame, plen}, {&label, LABEL_LEN}};
  mac(key, KEY_LEN, p, 2, out, TAG_LEN);
}

bool tag_ok(const uint8_t key[KEY_LEN], const uint8_t* frame, const Frame& f) {
  if (!f.mac) return false;
  uint8_t t[TAG_LEN];
  tag(key, frame, f.plen, f.label, t);
  return same(t, f.tag, TAG_LEN);
}

bool seal(const uint8_t key[KEY_LEN], uint8_t* frame, size_t len) {
  if (len < HDR_LEN || !(frame[OFF_FLAGS] & F_MAC)) return false;
  size_t plen = frame[OFF_PLEN];
  if (plen + TRAILER_LEN != len) return false;
  tag(key, frame, plen, frame[plen], frame + plen + LABEL_LEN);
  return true;
}

Slot slot_of(const Held& h, uint8_t label) {
  if (!held_ok(h)) return SLOT_NONE;
  if (label == h.cur) return SLOT_CUR;
  if (h.prev && label == h.prev) return SLOT_PREV;
  return SLOT_NONE;
}

bool up_key_for(const Held& h, const uint8_t cur[MASTER_LEN], const uint8_t prev[MASTER_LEN],
                uint32_t id, uint8_t label, uint8_t out[KEY_LEN]) {
  Slot s = slot_of(h, label);
  const uint8_t* master = s == SLOT_CUR ? cur : (s == SLOT_PREV ? prev : nullptr);
  if (!master) return false;
  uint8_t node[KEY_LEN];
  node_key(master, label & LABEL_GEN_MASK, id, node);
  up_key(node, out);
  wipe(node, sizeof(node));
  return true;
}

static int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// What a paste may have between the digits: spaces, dashes, and the line breaks and tabs of a copy
static bool skipped(char c) {
  return c == ' ' || c == '-' || c == '\r' || c == '\n' || c == '\t';
}

// The hex digits of s into want bytes
static StrErr unhex(const char* s, size_t n, uint8_t* out, size_t want) {
  if (n > PASTE_MAX) return S_LEN;
  size_t digits = 0;
  for (size_t i = 0; i < n; i++) {
    if (skipped(s[i])) continue;
    int v = nibble(s[i]);
    if (v < 0) return S_CHAR;
    if (digits >= want * 2) return S_LEN;
    if (digits & 1) out[digits / 2] |= (uint8_t)v;
    else out[digits / 2] = (uint8_t)(v << 4);
    digits++;
  }
  return digits == want * 2 ? S_OK : S_LEN;
}

static void hexout(const uint8_t* b, size_t n, char* out) {
  static const char digit[] = "0123456789ABCDEF";
  for (size_t i = 0; i < n; i++) {
    out[i * 2] = digit[b[i] >> 4];
    out[i * 2 + 1] = digit[b[i] & 15];
  }
  out[n * 2] = 0;
}

static uint8_t head_byte(uint8_t gen) {
  return (uint8_t)((STR_FORMAT << 4) | gen);
}

bool keystr_build(KeyStr& k, char out[KEYSTR_CHARS + 1]) {
  if (!gen_ok(k.gen) || !id_ok(k.id) || k.id > ID_MASK) return false;
  uint8_t b[KEYSTR_BYTES];
  b[0] = head_byte(k.gen);
  b[1] = (uint8_t)(k.id >> 16);
  b[2] = (uint8_t)(k.id >> 8);
  b[3] = (uint8_t)k.id;
  memcpy(b + 4, k.node, KEY_LEN);
  wrBe16(b + 4 + KEY_LEN, k.start);
  k.check = crc16(b, KEYSTR_CRC_AT);
  wrBe16(b + KEYSTR_CRC_AT, k.check);
  hexout(b, sizeof(b), out);
  wipe(b, sizeof(b));
  return true;
}

bool mstr_build(MasterStr& m, char out[MSTR_CHARS + 1]) {
  if (!gen_ok(m.gen)) return false;
  uint8_t b[MSTR_BYTES];
  b[0] = head_byte(m.gen);
  memcpy(b + 1, m.master, MASTER_LEN);
  m.check = crc16(b, MSTR_CRC_AT);
  wrBe16(b + MSTR_CRC_AT, m.check);
  hexout(b, sizeof(b), out);
  wipe(b, sizeof(b));
  return true;
}

// Check, format, generation, in that order
static StrErr head_in(const uint8_t* b, size_t crc_at, uint8_t& gen) {
  if (crc16(b, crc_at) != rdBe16(b + crc_at)) return S_CHECK;
  if ((b[0] >> 4) != STR_FORMAT) return S_FORMAT;
  gen = b[0] & LABEL_GEN_MASK;
  return gen_ok(gen) ? S_OK : S_GEN;
}

static StrErr keystr_in(const char* s, size_t n, uint32_t own_id, KeyStr& out, uint8_t* b) {
  StrErr e = unhex(s, n, b, KEYSTR_BYTES);
  if (e != S_OK) return e;
  uint8_t gen = 0;
  e = head_in(b, KEYSTR_CRC_AT, gen);
  if (e != S_OK) return e;
  uint32_t id = ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
  if (!id_ok(id) || id != own_id) return S_ID;
  out.gen = gen;
  out.id = id;
  memcpy(out.node, b + 4, KEY_LEN);
  out.start = rdBe16(b + 4 + KEY_LEN);
  out.check = rdBe16(b + KEYSTR_CRC_AT);
  return S_OK;
}

static StrErr mstr_in(const char* s, size_t n, MasterStr& out, uint8_t* b) {
  StrErr e = unhex(s, n, b, MSTR_BYTES);
  if (e != S_OK) return e;
  uint8_t gen = 0;
  e = head_in(b, MSTR_CRC_AT, gen);
  if (e != S_OK) return e;
  out.gen = gen;
  memcpy(out.master, b + 1, MASTER_LEN);
  out.check = rdBe16(b + MSTR_CRC_AT);
  return S_OK;
}

// the bytes read are wiped whatever the answer
StrErr keystr_parse(const char* s, size_t n, uint32_t own_id, KeyStr& out) {
  uint8_t b[KEYSTR_BYTES];
  StrErr e = keystr_in(s, n, own_id, out, b);
  wipe(b, sizeof(b));
  return e;
}

StrErr mstr_parse(const char* s, size_t n, MasterStr& out) {
  uint8_t b[MSTR_BYTES];
  StrErr e = mstr_in(s, n, out, b);
  wipe(b, sizeof(b));
  return e;
}

bool apply_start(Applied& s, uint16_t check, uint16_t start) {
  if (s.has && s.applied == check) return false;
  if (start_apply(s.next, start)) s.next = start;
  s.applied = check;
  s.has = true;
  return true;
}

}

#endif
