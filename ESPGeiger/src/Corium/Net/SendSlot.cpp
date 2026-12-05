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
#include "Corium/System/Spread.h"

// 64 claim bits kept as two halves, so no uint64 shift helper is needed
static uint32_t s_claimed_lo = 0;
static uint32_t s_claimed_hi = 0;

static inline bool slot_taken(uint8_t s) {
  return s < 32 ? ((s_claimed_lo >> s) & 1u) != 0
                : ((s_claimed_hi >> (s - 32)) & 1u) != 0;
}
static inline void slot_claim(uint8_t s) {
  if (s < 32) s_claimed_lo |= (1u << s);
  else        s_claimed_hi |= (1u << (s - 32));
}

// 60 / gcd(step, 60)
static uint8_t orbit_length(uint8_t step60) {
  if (step60 == 0) return 1;
  uint8_t a = step60, b = 60;
  while (b) { uint8_t t = a % b; a = b; b = t; }
  return 60 / a;
}

// With claims, seconds other modules took clash too, else only the app's seconds do
static bool orbit_clashes(uint16_t sec, uint8_t step60, uint8_t orbit_n, bool claims) {
  uint8_t s = sec % 60;
  for (uint8_t k = 0; k < orbit_n; k++) {
    if (s < CORIUM_SENDSLOT_FIRST || (claims && slot_taken(s))) return true;
    s += step60; if (s >= 60) s -= 60;
  }
  return false;
}

// A full 60 orbit meets all the others anyway, so it only claims its start
static void orbit_claim(uint16_t sec, uint8_t step60, uint8_t orbit_n) {
  if (orbit_n == 60) orbit_n = 1;
  uint8_t s = sec % 60;
  for (uint8_t k = 0; k < orbit_n; k++) {
    slot_claim(s);
    s += step60; if (s >= 60) s -= 60;
  }
}

// 0xFFFF = none. The seconds of a minute are all there is to try, 64 in a row covers them
static uint16_t first_clear(uint16_t start, uint16_t avail, uint8_t step60, uint8_t orbit_n, bool claims) {
  uint16_t sec = start;
  for (uint8_t tried = 0; tried < 64 && tried <= avail - CORIUM_SENDSLOT_FIRST; tried++) {
    if (!orbit_clashes(sec, step60, orbit_n, claims)) return sec;
    sec++; if (sec > avail) sec = CORIUM_SENDSLOT_FIRST;
  }
  return 0xFFFF;
}

uint32_t corium::SendSlot::initialOffset(const char* mod_name, uint32_t interval_ms) {
  if (interval_ms == 0 || !mod_name) return 0;

  const uint32_t chip = corium::DeviceInfo::chipHash();
  const uint16_t jitter = (uint16_t)((chip >> 8) % 1000u);   // 0-999 ms, per chip

  uint16_t interval_s = interval_ms < 1000 ? 0 : (uint16_t)(interval_ms / 1000);
  if (interval_s < 2) return interval_ms >> 1;

  // Any second of the interval, the claims go by the second of the minute
  uint16_t avail = interval_s - 1;
  if (avail < CORIUM_SENDSLOT_FIRST) return interval_ms >> 1;
  uint16_t span = avail - CORIUM_SENDSLOT_FIRST + 1;
  uint8_t step60 = (uint8_t)(interval_s % 60);
  uint8_t orbit_n = orbit_length(step60);

  uint16_t start = (uint16_t)(CORIUM_SENDSLOT_FIRST + corium::spread(mod_name, span));
  // Take a free second, else one clear of the app's seconds, else just the hashed one
  uint16_t sec = first_clear(start, avail, step60, orbit_n, true);
  if (sec == 0xFFFF) sec = first_clear(start, avail, step60, orbit_n, false);
  if (sec == 0xFFFF) sec = start;
  orbit_claim(sec, step60, orbit_n);
  uint32_t off = (uint32_t)sec * 1000UL + jitter;
  if (off >= interval_ms) off = (uint32_t)sec * 1000UL;
  return off;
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
  const uint32_t s = interval_ms / 1000;
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const uint32_t r = (uint32_t)(tv.tv_sec % (s * 60UL));
  const uint32_t ms = (uint32_t)tv.tv_usec / 1000;
  return { r % s * 1000 + ms, r % 60 * 1000 + ms };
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

bool corium::SendSlot::place(uint32_t now, uint32_t& at, uint32_t& offset, const char* name, uint32_t interval_ms) {
  if (at) return false;
  if (offset == UNSET) offset = initialOffset(name, interval_ms);
  at = pingFromOffset(offset, now, interval_ms);
  return true;
}

// sends go by own clock, each fixes what the wall moved: crystal, step, boot before set
bool corium::SendSlot::due(uint32_t now, uint32_t& at, uint32_t offset, uint32_t interval_ms) {
  if (!reachedMax(now, at, interval_ms * 2)) return false;   // a stale one is due, it can't be further off than the next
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
