/*
  TokenBucket.h - A rate cap: one token an interval, a few banked.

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

#ifndef CORIUM_TOKENBUCKET_H
#define CORIUM_TOKENBUCKET_H

#include <stdint.h>

// adds whole intervals only, slack kept. every must be set. A caller idle for the wrap (2^32 units)
// must call from a tick, or the idle reads short
static inline void refillToken(uint32_t now, uint32_t& last, uint8_t& tokens,
                               uint32_t every, uint8_t max) {
  uint32_t elapsed = now - last;
  if (elapsed < every) return;
  uint32_t gained = elapsed < 2u * every ? 1u : elapsed / every;
  tokens = gained >= (uint32_t)(max - tokens) ? max : (uint8_t)(tokens + gained);
  last += gained * every;
}

// With restart, a full bucket starts the clock again
static inline bool takeToken(uint32_t now, uint32_t& last, uint8_t& tokens,
                              uint32_t every, uint8_t max, bool restart = false) {
  if (!every) return true;   // 0 = no cap
  refillToken(now, last, tokens, every, max);
  if (restart && tokens >= max) last = now;   // full, so no credit is banked
  if (tokens == 0) return false;
  tokens--;
  return true;
}

// lines a window, max. Starts at the first call after the last ended, first from 0
struct LogGate {
  uint32_t at = 0;
  uint8_t left;
  explicit LogGate(uint8_t max) : left(max) {}
  bool take(uint32_t now, uint32_t window, uint8_t max) {
    if (now - at >= window) {
      at = now;
      left = max;
    }
    if (!left) return false;
    left--;
    return true;
  }
};

#endif
