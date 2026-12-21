/*
  AskFrame.cpp - see header.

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

#include "Radio/AskFrame.h"
#include <string.h>

namespace radio {

// 4b6b: 3 ones and 3 zeros each, a run of 3 at most
static constexpr uint8_t SYMS[16] = {0x0D, 0x0E, 0x13, 0x15, 0x16, 0x19, 0x1A, 0x1C,
                                     0x23, 0x25, 0x26, 0x29, 0x2A, 0x2C, 0x32, 0x34};
static constexpr uint8_t NIB_NONE = 0xFF;
static constexpr uint64_t SYNC_MASK = (1ULL << ASK_SYNC_BITS) - 1;
static constexpr uint32_t PERMILLE = 1000;
static constexpr uint32_t US_PER_MS = 1000;

uint16_t ask_crc(const uint8_t* p, size_t len) {
  uint16_t c = ASK_CRC_INIT;
  for (size_t i = 0; i < len; i++) {
    c ^= p[i];
    for (int j = 0; j < 8; j++) {
      c = (c & 1) ? (uint16_t)((c >> 1) ^ ASK_CRC_POLY) : (uint16_t)(c >> 1);
    }
  }
  return (uint16_t)~c;
}

// the longest gap, in 32 bits
static_assert((uint64_t)ASK_REPEATS_MAX * ask_bits(ASK_DATA_MAX) * ASK_BIT_US * PERMILLE <= 0xFFFFFFFFULL,
              "ask_gap_ms wraps");

bool ask_gap_ms(size_t len, size_t reps, uint32_t& ms) {
  if (!ask_len_ok(len) || reps < 1 || reps > ASK_REPEATS_MAX) return false;
  uint32_t air = (uint32_t)ask_bits(len) * ASK_BIT_US;
  uint32_t us = (uint32_t)reps * air * PERMILLE / ASK_DUTY_PERMILLE;
  ms = (us + US_PER_MS - 1) / US_PER_MS;
  return true;
}

// out is zero first, a 1 sets its bit
namespace {
class BitOut {
public:
  explicit BitOut(uint8_t* p) : _p(p) {}

  // low bit first
  void sym(uint8_t s) {
    for (size_t i = 0; i < ASK_SYM_BITS; i++) bit((s >> i) & 1);
  }
  void byte(uint8_t b) {
    sym(SYMS[b >> 4]);
    sym(SYMS[b & 0x0F]);
  }
  size_t at() const { return _n; }

private:
  void bit(unsigned v) {
    if (v) _p[_n >> 3] |= (uint8_t)(0x80 >> (_n & 7));
    _n++;
  }

  uint8_t* _p;
  size_t _n = 0;
};
}

size_t ask_train(const AskHdr& h, const uint8_t* data, size_t len, uint8_t* out, size_t cap) {
  if (!ask_len_ok(len)) return 0;
  size_t bytes = (ask_bits(len) + 7) / 8;
  if (cap < bytes) return 0;
  memset(out, 0, bytes);
  BitOut w(out);
  for (size_t i = 0; i < ASK_PRE_SYMS; i++) w.sym(ASK_SYM_PRE);
  w.sym(ASK_SYM_START0);
  w.sym(ASK_SYM_START1);

  uint8_t body[ASK_COUNT_MAX];
  size_t n = 0;
  body[n++] = (uint8_t)(len + ASK_OVERHEAD);
  body[n++] = h.to;
  body[n++] = h.from;
  body[n++] = h.id;
  body[n++] = h.flags;
  memcpy(body + n, data, len);
  n += len;
  uint16_t fcs = ask_crc(body, n);
  body[n++] = (uint8_t)fcs;
  body[n++] = (uint8_t)(fcs >> 8);
  for (size_t i = 0; i < n; i++) w.byte(body[i]);
  return w.at();
}

static unsigned bit_at(const uint8_t* b, size_t i) {
  return (b[i >> 3] >> (7 - (i & 7))) & 1;
}

static uint8_t nib_of(uint8_t sym) {
  for (uint8_t i = 0; i < 16; i++) {
    if (SYMS[i] == sym) return i;
  }
  return NIB_NONE;
}

// The first sync wins. Returns the bit after it, 0 when there is none
static size_t sync_end(const uint8_t* b, size_t nbits) {
  uint64_t w = 0;
  for (size_t i = 0; i < nbits; i++) {
    w = ((w << 1) | bit_at(b, i)) & SYNC_MASK;
    if (i + 1 >= ASK_SYNC_BITS && w == ASK_SYNC) return i + 1;
  }
  return 0;
}

// Two symbols at pos, low bit first
static bool byte_at(const uint8_t* b, size_t pos, uint8_t& out) {
  uint8_t nib[2];
  for (size_t k = 0; k < 2; k++) {
    uint8_t s = 0;
    for (size_t i = 0; i < ASK_SYM_BITS; i++) s |= (uint8_t)(bit_at(b, pos + k * ASK_SYM_BITS + i) << i);
    nib[k] = nib_of(s);
    if (nib[k] == NIB_NONE) return false;
  }
  out = (uint8_t)(nib[0] << 4 | nib[1]);
  return true;
}

AskReason ask_deframe(const uint8_t* bits, size_t nbits, AskMsg& out) {
  size_t pos = sync_end(bits, nbits);
  if (!pos) return AR_PRE;

  uint8_t buf[ASK_COUNT_MAX];
  size_t count = ASK_COUNT_MAX;
  for (size_t i = 0; i < count; i++, pos += ASK_BYTE_BITS) {
    // rtl_433 zero fills a row that ends early and can take it, this refuses
    if (pos + ASK_BYTE_BITS > nbits) return AR_SHORT;
    if (!byte_at(bits, pos, buf[i])) return AR_SYM;
    if (i == 0) {
      count = buf[0];
      if (count < ASK_OVERHEAD + ASK_DATA_MIN) return AR_SHORT;
      if (count > ASK_COUNT_MAX) return AR_LONG;
    }
  }

  uint16_t got = (uint16_t)(buf[count - 2] | (uint16_t)buf[count - 1] << 8);
  if (ask_crc(buf, count - ASK_FCS_LEN) != got) return AR_CRC;
  out.hdr = AskHdr{buf[1], buf[2], buf[3], buf[4]};
  out.len = (uint8_t)(count - ASK_OVERHEAD);
  memcpy(out.body, buf + 1 + ASK_HDR_LEN, out.len);
  return AR_OK;
}

}

#endif
