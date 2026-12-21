/*
  SendSlot.cpp - sends spread round the minute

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
#include "SendSlot.h"
#include <sys/time.h>
#include "Corium/System/Clock.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/DeviceInfo.h"

// 64 claim bits kept as two halves, so no uint64 shift helper is needed
static uint32_t s_claimed_lo = 0;
static uint32_t s_claimed_hi = 0;
static uint8_t s_last = 0;   // second of the claim before

static inline bool slot_taken(uint8_t s) {
  return s < 32 ? ((s_claimed_lo >> s) & 1u) != 0
                : ((s_claimed_hi >> (s - 32)) & 1u) != 0;
}
static inline void slot_claim(uint8_t s, bool on) {
  uint32_t& half = s < 32 ? s_claimed_lo : s_claimed_hi;
  const uint32_t bit = 1u << (s & 31);
  half = on ? half | bit : half & ~bit;
}

// 60 / gcd(step, 60)
__attribute__((noinline)) static uint8_t orbit_length(uint8_t step60) {
  if (step60 == 0) return 1;
  uint8_t a = step60, b = 60;
  while (b) { uint8_t t = a % b; a = b; b = t; }
  return 60 / a;
}

// A full 60 orbit meets all the others anyway, so it only claims its start
static void orbit_claim(uint16_t sec, uint8_t step60, bool on) {
  uint8_t orbit_n = orbit_length(step60);
  if (orbit_n == 60) orbit_n = 1;
  uint8_t s = sec % 60;
  for (uint8_t k = 0; k < orbit_n; k++) {
    slot_claim(s, on);
    s += step60; if (s >= 60) s -= 60;
  }
}

// Round the minute, the shorter way from a to b
static uint8_t apart(uint8_t a, uint8_t b) {
  uint8_t g = a > b ? a - b : b - a;
  return g > 30 ? 60 - g : g;
}

// Seconds from each second of the minute to the nearest claimed one, 60 when none
static void claim_gaps(uint8_t* gap) {
  for (uint8_t t = 0; t < 60; t++) gap[t] = 60;
  for (uint8_t s = 0; s < 60; s++) {
    if (!slot_taken(s)) continue;
    for (uint8_t t = 0; t < 60; t++) {
      const uint8_t g = apart(t, s);
      if (g < gap[t]) gap[t] = g;
    }
  }
}

// nearness of an orbit from s to a claimed second, +1. 0 = hits an app second
static uint8_t orbit_dist(uint8_t s, uint8_t orbit_n, uint8_t step60, const uint8_t* gap) {
  uint8_t dist = 61;
  for (uint8_t k = 0; k < orbit_n; k++) {
    if (s < CORIUM_SENDSLOT_FIRST) dist = 0;
    else if (gap[s] + 1 < dist) dist = gap[s] + 1;
    s += step60; if (s >= 60) s -= 60;
  }
  return dist;
}

// second of the minute (up to last) farthest from the claimed ones, middle of the largest gap
// orbit = as near as its nearest second, app seconds as near as can be
// ties: farthest from the claim before, then by chip. First is the chip's own second
static uint16_t farthest(uint16_t last, uint8_t step60) {
  const uint8_t orbit_n = orbit_length(step60);
  uint8_t gap[60];
  uint16_t key[60], best = 0;   // 0 = not a second to take
  claim_gaps(gap);
  const bool claims = s_claimed_lo || s_claimed_hi;
  // level ones counted on from the claim before
  const uint8_t from = claims ? (s_last + 1) % 60 : 0;
  for (uint8_t i = 0; i < 60; i++) {
    const uint8_t c = (from + i) % 60;
    key[i] = 0;
    if (c < CORIUM_SENDSLOT_FIRST || c > last) continue;
    key[i] = 1 + orbit_dist(c, orbit_n, step60, gap) * 32 + (claims ? apart(c, s_last) : 0);
    if (key[i] > best) best = key[i];
  }
  uint16_t level = 0;
  for (uint8_t i = 0; i < 60; i++) level += key[i] == best;
  level = (corium::DeviceInfo::chipHash() >> (claims ? 20 : 16)) % level;   // other bits, or the later ones follow the first
  uint8_t i = 0;
  for (; key[i] != best || level; i++) level -= key[i] == best;
  return (from + i) % 60;
}

uint32_t corium::SendSlot::initialOffset(uint32_t interval_ms) {
  if (interval_ms == 0) return 0;

  const uint32_t chip = corium::DeviceInfo::chipHash();
  const uint16_t jitter = (uint16_t)((chip >> 8) % 1000u);   // 0-999 ms, per chip

  uint16_t interval_s = interval_ms < 1000 ? 0 : (uint16_t)(interval_ms / 1000);
  if (interval_s < 2) return interval_ms >> 1;

  uint16_t avail = interval_s - 1;
  if (avail < CORIUM_SENDSLOT_FIRST) return interval_ms >> 1;
  const uint8_t step60 = (uint8_t)(interval_s % 60);

  // claims go by second of the minute, long interval has the whole of it
  uint16_t sec = farthest(avail < 59 ? avail : 59, step60);
  sec += 60 * ((chip >> 12) % ((avail - sec) / 60 + 1));
  orbit_claim(sec, step60, true);
  s_last = sec % 60;
  uint32_t off = (uint32_t)sec * 1000UL + jitter;
  if (off >= interval_ms) off = (uint32_t)sec * 1000UL;
  return off;
}

void corium::SendSlot::release(uint32_t offset, uint32_t interval_ms) {
  const uint16_t interval_s = interval_ms / 1000;
  if (interval_s < 2 || interval_s - 1 < CORIUM_SENDSLOT_FIRST) return;   // it claimed nothing
  orbit_claim(offset / 1000, interval_s % 60, false);
}

// offset for a longer interval still fits this one, clear of app seconds
static uint32_t in_interval(uint32_t offset, uint32_t interval_ms) {
  offset %= interval_ms;
#if CORIUM_SENDSLOT_FIRST > 0
  if (interval_ms >= 2000 && offset < CORIUM_SENDSLOT_FIRST * 1000UL) offset += CORIUM_SENDSLOT_FIRST * 1000UL;
#endif
  return offset;
}

// one wall clock read: ms into the interval, ms into the minute
// only the one % is 64 bit (time_t), by whole minutes and intervals
struct Phase { uint32_t iv, min; };
static Phase phase_now(uint32_t interval_ms) {
  const uint32_t s = interval_ms < 1000 ? 1 : interval_ms / 1000;   // under a second is the second's
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const uint32_t r = (uint32_t)(tv.tv_sec % (s * 60UL));
  const uint32_t ms = (uint32_t)tv.tv_usec / 1000;
  return { (r % s * 1000 + ms) % interval_ms, r % 60 * 1000 + ms };
}

// app seconds stay free, a send landing in one goes later. Odd intervals walk through them
static uint32_t clear_of_app(uint32_t until, const Phase& p, uint32_t interval_ms) {
#if CORIUM_SENDSLOT_FIRST > 0
  const uint32_t m = interval_ms >> CORIUM_SENDSLOT_DRIFT_SHIFT;   // the crystal's drift over the wait
  const uint32_t x = (p.min + until) % 60000;
  if (x >= 60000 - m || x < CORIUM_SENDSLOT_FIRST * 1000UL + m) until += (CORIUM_SENDSLOT_FIRST * 1000UL + m + 60000 - x) % 60000;
#else
  (void)p; (void)interval_ms;
#endif
  return until;
}

// ms to target on the wall clock. First send takes the next one, others the nearest
// to expect, never under the guard from this one
static uint32_t wall_next(uint32_t target, uint32_t interval_ms, uint32_t expect, bool first) {
  const Phase p = phase_now(interval_ms);
  int32_t next = (int32_t)corium::SendSlot::untilPhase(target, p.iv, interval_ms);
  if (!first) {
    const int32_t iv = interval_ms;
    int32_t way = next - (int32_t)expect;
    if (way < -iv / 2) way += iv;
    else if (way >= iv / 2) way -= iv;
    next = (int32_t)expect + way;
    const int32_t least = iv / CORIUM_SENDSLOT_GUARD_DIV;
    if (next < least) next = least;
  }
  return clear_of_app(next, p, interval_ms);
}

// where the wall clock puts target, short way round from expect
uint32_t corium::SendSlot::wallNext(uint32_t target, uint32_t interval_ms, uint32_t expect) {
  return corium::Clock::synced ? wall_next(target, interval_ms, expect, false) : expect;
}

bool corium::SendSlot::place(uint32_t now, uint32_t& at, uint32_t& offset, uint32_t interval_ms) {
  if (at) return false;
  if (offset == UNSET) offset = initialOffset(interval_ms);
  at = pingFromOffset(offset, now, interval_ms);
  return true;
}

// sends go by own clock, each fixes what the wall moved: crystal, step, boot before set
bool corium::SendSlot::due(uint32_t now, uint32_t& at, uint32_t offset, uint32_t interval_ms) {
  // stale one due: none further off than the next, app seconds after it
  if (!reachedMax(now, at, interval_ms * 2 + CORIUM_SENDSLOT_FIRST * 1000UL)) return false;
  if (!interval_ms) return true;   // each call
  uint32_t gone = now - at;
  uint32_t expect = interval_ms - gone % interval_ms;   // the next slot by the device clock
  bool stall = gone > interval_ms / CORIUM_SENDSLOT_STALL_DIV;
  if (!stall) expect = wallNext(in_interval(offset, interval_ms), interval_ms, expect);
  else {
    if (expect < interval_ms / CORIUM_SENDSLOT_GUARD_DIV) expect += interval_ms;
#if CORIUM_SENDSLOT_FIRST > 0
    if (corium::Clock::synced) expect = clear_of_app(expect, phase_now(interval_ms), interval_ms);
#endif
  }
  at = now + expect;
  return true;
}

unsigned long corium::SendSlot::pingFromOffset(uint32_t offset, unsigned long now, uint32_t interval_ms) {
  if (interval_ms == 0) return now;
  if (!corium::Clock::synced) return now + in_interval(offset, interval_ms);
  return now + wall_next(in_interval(offset, interval_ms), interval_ms, 0, true);
}
