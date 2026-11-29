/*
  RadioLimits.h - Every number of the gateway's design, in one place.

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

#ifndef RADIO_LIMITS_H
#define RADIO_LIMITS_H

// A -D before this wins, the tests use that. Frame and string formats are in RadioFrame.h and RadioKey.h

// ESP32 / Linux
#ifdef CORIUM_LINUX
#define GW_LINUX 1
#else
#define GW_LINUX 0
#endif

#ifndef GW_ROWS
#define GW_ROWS (GW_LINUX ? 256 : 16)
#endif
// open admission always has this many rows left, so the known ids are the rest
#ifndef GW_ROOM_OPEN
#define GW_ROOM_OPEN 4
#endif
#ifndef GW_BLOCK_MAX
#define GW_BLOCK_MAX (GW_LINUX ? 256 : 32)
#endif
#ifndef GW_BAD_RING
#define GW_BAD_RING 8
#endif
// (boot, seq) pairs a row remembers
#ifndef GW_DUP_WINDOW
#define GW_DUP_WINDOW 4
#endif
// stale after this many report intervals, never under the floor or over the cap
#ifndef GW_STALE_MULT
#define GW_STALE_MULT 3
#endif
#ifndef GW_STALE_MIN_S
#define GW_STALE_MIN_S 90
#endif
#ifndef GW_STALE_MAX_S
#define GW_STALE_MAX_S 3600
#endif
// new ids with no key: one a period, a few banked
#ifndef GW_NEWID_EVERY_S
#define GW_NEWID_EVERY_S 10
#endif
#ifndef GW_NEWID_BURST
#define GW_NEWID_BURST 4
#endif
// key derivations for ids with no row: a token every so many ms, a few banked
#ifndef GW_DERIVE_EVERY_MS
#define GW_DERIVE_EVERY_MS (GW_LINUX ? 1 : 31)
#endif
#ifndef GW_DERIVE_BURST
#define GW_DERIVE_BURST 64
#endif
// a clash shows this long
#ifndef GW_CLASH_SHOW_S
#define GW_CLASH_SHOW_S 600
#endif
// anchors go to flash at shutdown and this often while dirty
#ifndef GW_ANCHOR_FLUSH_S
#define GW_ANCHOR_FLUSH_S 600
#endif

// no frame taken for this long is a gateway that is not hearing anything
#ifndef GW_QUIET_S
#define GW_QUIET_S 900
#endif

// known list damaged or foreign: 0 = tagless frames refused, 1 = taken as if fine
#ifndef GW_BADKNOWN_PLAIN
#define GW_BADKNOWN_PLAIN 0
#endif

// what ends it: 0 = a user's save (pin, name, uplink, key change, Carry on), 1 = any clean save
#ifndef GW_BADKNOWN_END
#define GW_BADKNOWN_END 0
#endif

static_assert(GW_ROWS > GW_ROOM_OPEN && GW_ROWS <= 256, "row numbers are 8 bit");
static_assert(GW_BLOCK_MAX >= 1 && GW_BLOCK_MAX <= 1024, "the block file counts in 16 bits");
static_assert(GW_DERIVE_BURST <= 255 && GW_NEWID_BURST <= 255, "buckets count in a byte");
static_assert(GW_STALE_MIN_S > 0 && GW_STALE_MIN_S <= GW_STALE_MAX_S, "stale is never 0");

#endif
