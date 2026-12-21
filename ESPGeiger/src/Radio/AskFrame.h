/*
  AskFrame.h - RadioHead ASK carriage for 433 MHz OOK: the bit train and the deframer.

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

#ifndef ASK_FRAME_H
#define ASK_FRAME_H

#include <stddef.h>
#include <stdint.h>

namespace radio {

// Wire values: 2000 bps, 4b6b, CRC-16/X-25, what rtl_433 decodes. A change is a format change
static constexpr uint32_t ASK_BIT_US = 500;
static constexpr size_t ASK_SYM_BITS = 6;
static constexpr size_t ASK_BYTE_BITS = 2 * ASK_SYM_BITS;
// 36 alternating bits, then the start symbol (two symbols)
static constexpr size_t ASK_PRE_SYMS = 6;
static constexpr uint8_t ASK_SYM_PRE = 0x2A;
static constexpr uint8_t ASK_SYM_START0 = 0x38;
static constexpr uint8_t ASK_SYM_START1 = 0x2C;
static constexpr size_t ASK_HEAD_BITS = (ASK_PRE_SYMS + 2) * ASK_SYM_BITS;
// What rtl_433 searches for: 28 alternating bits and the start symbol
static constexpr uint64_t ASK_SYNC = 0x55555551CDULL;
static constexpr size_t ASK_SYNC_BITS = 40;
static constexpr uint16_t ASK_CRC_POLY = 0x8408;
static constexpr uint16_t ASK_CRC_INIT = 0xFFFF;

// count byte, to, from, id, flags, data, fcs
static constexpr size_t ASK_HDR_LEN = 4;
static constexpr size_t ASK_FCS_LEN = 2;
static constexpr size_t ASK_OVERHEAD = 1 + ASK_HDR_LEN + ASK_FCS_LEN;
// rtl_433 refuses a count past 60, so 53 data bytes. RadioHead itself would send 60
static constexpr size_t ASK_COUNT_MAX = 60;
static constexpr size_t ASK_DATA_MIN = 1;
static constexpr size_t ASK_DATA_MAX = ASK_COUNT_MAX - ASK_OVERHEAD;
static constexpr size_t ASK_BITS_MAX = ASK_HEAD_BITS + ASK_BYTE_BITS * ASK_COUNT_MAX;
static constexpr size_t ASK_TRAIN_MAX = (ASK_BITS_MAX + 7) / 8;

// Header bytes on TX: to is everyone, from and id are the id and seq low bytes
static constexpr uint8_t ASK_TO = 0xFF;
static constexpr uint8_t ASK_FLAGS = 0x00;

// 2 repeats default, 3 at most. Duty 10 percent: verify against EU 433.05-434.79 MHz SRD rules at step 3
static constexpr uint8_t ASK_REPEATS_DEF = 2;
static constexpr uint8_t ASK_REPEATS_MAX = 3;
static constexpr uint32_t ASK_DUTY_PERMILLE = 100;

struct AskHdr {
  uint8_t to, from, id, flags;
};

struct AskMsg {
  AskHdr hdr;
  uint8_t len;
  uint8_t body[ASK_DATA_MAX];
};

// Why a row was refused. pre: no sync. sym: not a 4b6b symbol. short: count below 8 or the row ends first
enum AskReason : uint8_t { AR_OK, AR_PRE, AR_SYM, AR_SHORT, AR_LONG, AR_CRC, AR_COUNT };

inline AskHdr ask_hdr(uint32_t id, uint16_t seq) {
  return AskHdr{ASK_TO, (uint8_t)id, (uint8_t)seq, ASK_FLAGS};
}

// A length a train can carry
constexpr bool ask_len_ok(size_t len) {
  return len >= ASK_DATA_MIN && len <= ASK_DATA_MAX;
}

// Bits on the air for len data bytes, preamble and start included. len must be ask_len_ok
constexpr size_t ask_bits(size_t len) {
  return ASK_HEAD_BITS + ASK_BYTE_BITS * (len + ASK_OVERHEAD);
}

// One train in us. False and 0 when len is not ask_len_ok
inline bool ask_airtime_us(size_t len, uint32_t& us) {
  us = ask_len_ok(len) ? (uint32_t)ask_bits(len) * ASK_BIT_US : 0;
  return us != 0;
}

// least ms between reports of reps repeats, for the duty. False when out of range
bool ask_gap_ms(size_t len, size_t reps, uint32_t& ms);

// CRC-16/X-25
uint16_t ask_crc(const uint8_t* p, size_t len);

// bits of the train, first bit in top of out[0], tail of last byte 0 (idle low).
// returns bit count, 0 if len not 1 to 53 or cap too small (out untouched)
size_t ask_train(const AskHdr& h, const uint8_t* data, size_t len, uint8_t* out, size_t cap);

// row of nbits packed the same way: sync, bytes, CRC. out set only on AR_OK.
// row needs the idle bits after the last pulse (2 enough), a cut last symbol is AR_SHORT
AskReason ask_deframe(const uint8_t* bits, size_t nbits, AskMsg& out);

}

#endif
