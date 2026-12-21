/*
  GRNG.cpp - RNG wrapper

  Copyright (C) 2023 @steadramon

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
// Keep this host-buildable, web stuff lives in GRNGWeb.cpp

#include "GRNG.h"
#include "Corium/Platform/Chip.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Util/MathUtil.h"
#include "Corium/Util/Sha256.h"
#include <stdlib.h>
#include <string.h>

static uint32_t s_pool[8] = {0};
static uint8_t s_mix_idx = 0;

// Its own hasher, since this can run inside uECC_sign
static Sha256Class s_sha;

GRNG::GRNG() {
};

// Seeded from RAM left over from before the boot, then the cycle count
void GRNG::begin() {
  s_sha.init();
  size_t n;
  const uint8_t* ram = corium::DeviceInfo::bootRam(n);
  s_sha.write(ram, n);
  uint32_t cc = corium::DeviceInfo::cycles();
  s_sha.write((const uint8_t*)&cc, sizeof(cc));
  uint8_t* h = s_sha.result();
  for (uint8_t i = 0; i < 8; i++) s_pool[i] ^= ((uint32_t*)h)[i];
  for (uint8_t i = 0; i < 8; i++) mix(corium::DeviceInfo::hwRandom());
  stir();
}

void GRNG::mix(uint32_t bits) {
  s_pool[s_mix_idx++ & 7] ^= bits;
}

// The pool, what this draw read, and a tag: one input, a different hash for each use
static const uint8_t* hash_pool(uint8_t tag, const uint8_t* in, size_t n) {
  s_sha.init();
  s_sha.write((const uint8_t*)s_pool, sizeof(s_pool));
  s_sha.write(in, n);
  s_sha.write(tag);
  const uint8_t* h = s_sha.result();
  s_sha.wipe();
  return h;
}

uint32_t GRNG::stir() {
  uint32_t e = corium::DeviceInfo::hwRandom() ^ corium::DeviceInfo::cycles();
  mix(e);
  srand(fast_uint32());   // rand() for the 8266 mDNS, random() stays on hw
#if CORIUM_HAS_BOOT_RAM
  corium::DeviceInfo::bootRamSet(hash_pool('s', nullptr, 0), 32);   // a warm restart starts from here
#endif
  return e;
}

static constexpr uint8_t EXTRACT_HW_WORDS = 4;
// One SHA block holds 55 bytes, any more costs two
static_assert(sizeof(s_pool) + sizeof(uint32_t) + EXTRACT_HW_WORDS * sizeof(uint32_t) + 1 <= 55,
              "extract() input past one SHA-256 block");

// Out and the next pool from the same read, neither tells the other
void GRNG::extract(uint8_t* out, size_t n) {
  while (n > 0) {
    uint32_t in[1 + EXTRACT_HW_WORDS];
    in[0] = corium::DeviceInfo::cycles();
    for (uint8_t i = 1; i <= EXTRACT_HW_WORDS; i++) in[i] = corium::DeviceInfo::hwRandom();
    size_t take = n > 32 ? 32 : n;
    memcpy(out, hash_pool('o', (const uint8_t*)in, sizeof(in)), take);
    memcpy(s_pool, hash_pool('p', (const uint8_t*)in, sizeof(in)), sizeof(s_pool));
    volatile uint32_t* v = in;   // volatile, else dropped as a dead store
    for (uint8_t i = 0; i <= EXTRACT_HW_WORDS; i++) v[i] = 0;
    out += take;
    n -= take;
  }
}

// 0..n-1, the short top range dropped so there's no modulo bias
uint32_t GRNG::below(uint32_t n) {
  if (n < 2) return 0;
  const uint32_t top = (0u - n) % n;   // 2^32 % n
  uint32_t r;
  do extract((uint8_t*)&r, sizeof(r)); while (r < top);
  return r % n;
}

// No modulo bias, bytes past the last whole multiple of the set length are dropped
void GRNG::pick(char* out, size_t n, PGM_P set, uint8_t set_len) {
  const uint16_t top = 256 - 256 % set_len;
  uint8_t buf[32];
  while (n > 0) {
    extract(buf, sizeof(buf));
    for (size_t i = 0; i < sizeof(buf) && n > 0; i++) {
      if (buf[i] >= top) continue;
      *out++ = pgm_read_byte(&set[buf[i] % set_len]);
      n--;
    }
  }
}

uint32_t GRNG::fast_uint32() {
  static uint8_t s_buf[32];
  static uint8_t s_pos = sizeof(s_buf);
  if (s_pos >= sizeof(s_buf)) {
    extract(s_buf, sizeof(s_buf));
    s_pos = 0;
  }
  uint32_t r;
  memcpy(&r, s_buf + s_pos, sizeof(r));
  s_pos += sizeof(r);
  return r;
}

void GRNG::extract_fast(uint8_t* out, size_t n) {
  static uint32_t s_xs = 0;
  uint32_t x = s_xs ^ fast_uint32();
  if (x == 0) x = 0x6b8b4567;
  while (n > 0) {
    x = xorshift32(x);
    size_t take = n > 4 ? 4 : n;
    memcpy(out, &x, take);
    out += take;
    n -= take;
  }
  s_xs = x;
}
