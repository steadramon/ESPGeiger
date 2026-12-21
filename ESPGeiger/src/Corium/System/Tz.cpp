/*
  Tz.cpp - a POSIX TZ rule, and the UTC offset it gives at an instant.
  Parses and counts as the IANA tzcode does (localtime.c tzparse, 2026f), rule hours -167 to 167 included.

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

#include "Tz.h"
#include "Clock.h"

namespace corium {
namespace Tz {

enum : uint8_t { JULIAN, DAY_OF_YEAR, MONTH_WEEK_DAY };

struct Rule {
  int32_t at;     // s past local midnight
  uint16_t day;   // Jn, n, or the weekday of Mm.w.d
  uint8_t type, mon, week;
};

struct Zone {
  int32_t std, dst;   // s east of UTC
  Rule start, end;
  bool has;           // a DST part
};

static const char DEFAULT_RULES[] PROGMEM = ",M3.2.0,M11.1.0";   // EST5EDT with no rule
static const int NAME_MAX_LEN = 254;
static const int YEARS_BACK = 30;   // a year with no changeover of its own looks back this far
static Zone zone;

static uint8_t rd(const char* p) { return pgm_read_byte(p); }
static bool digit(uint8_t c) { return c >= '0' && c <= '9'; }

static bool num(const char*& p, int& v, int lo, int hi) {
  if (!digit(rd(p))) return false;
  int n = 0;
  do {
    n = n * 10 + rd(p++) - '0';
    if (n > hi) return false;
  } while (digit(rd(p)));
  v = n;
  return n >= lo;
}

// hh[:mm[:ss]]
static bool secs(const char*& p, int32_t& s) {
  int n;
  if (!num(p, n, 0, 167)) return false;
  s = n * 3600;
  if (rd(p) != ':') return true;
  p++;
  if (!num(p, n, 0, 59)) return false;
  s += n * 60;
  if (rd(p) != ':') return true;
  p++;
  if (!num(p, n, 0, 60)) return false;
  s += n;
  return true;
}

static bool offset(const char*& p, int32_t& s) {
  uint8_t c = rd(p);
  if (c == '-' || c == '+') p++;
  if (!secs(p, s)) return false;
  if (c == '-') s = -s;
  return true;
}

// ABC or <+05:30>, the text is not kept
static bool name(const char*& p) {
  bool quoted = rd(p) == '<';
  const char* b = p + quoted;
  uint8_t c;
  p = b;
  while ((c = rd(p)) && (quoted ? c != '>' : !digit(c) && c != ',' && c != '-' && c != '+')) p++;
  int n = p - b;
  if (quoted) {
    if (c != '>') return false;
    p++;
  }
  return n > 0 && n <= NAME_MAX_LEN;
}

// Mm.w.d, n is the day
static bool monthWeekDay(const char*& p, Rule& r, int& n) {
  if (!num(p, n, 1, 12)) return false;
  r.mon = (uint8_t)n;
  if (rd(p++) != '.' || !num(p, n, 1, 5)) return false;
  r.week = (uint8_t)n;
  return rd(p++) == '.' && num(p, n, 0, 6);
}

// Jn, n or Mm.w.d, then /time
static bool rule(const char*& p, Rule& r) {
  uint8_t c = rd(p);
  int n;
  r.type = c == 'M' ? MONTH_WEEK_DAY : c == 'J' ? JULIAN : DAY_OF_YEAR;
  if (c == 'M' || c == 'J') p++;
  if (!(c == 'M' ? monthWeekDay(p, r, n) : num(p, n, r.type == JULIAN, 365))) return false;
  r.day = (uint16_t)n;
  r.at = 2 * 3600;
  if (rd(p) != '/') return true;
  p++;
  return offset(p, r.at);
}

// After the std offset: the DST name, its offset, the two rules
static bool dstPart(const char*& p, Zone& z) {
  int32_t w;
  if (!name(p)) return false;
  uint8_t c = rd(p);
  if (c && c != ',' && c != ';') {
    if (!offset(p, w)) return false;
    z.dst = -w;
  } else z.dst = z.std + 3600;
  if (!rd(p)) p = DEFAULT_RULES;
  c = rd(p++);
  return (c == ',' || c == ';') && rule(p, z.start) && rd(p++) == ',' && rule(p, z.end) && !rd(p);
}

bool set(const char* p) {
  Zone z = {};
  int32_t w;
  if (rd(p) == ':') return false;   // a file name to tzcode
  if (rd(p)) {
    if (!name(p) || !offset(p, w)) return false;
    z.std = -w;
    z.has = rd(p) != 0;
    if (z.has && !dstPart(p, z)) return false;
  }
  zone = z;
  return true;
}

static int yearSecs(int y) { return (365 + Clock::leapYear(y)) * 86400; }

// Days before month m (12 = the year's end)
static int monthDays(int m, bool leap) { return Clock::monthStart(m) + (m > 1 && leap); }

// Seconds from Jan 1 00:00 UTC of year to the rule, east = the offset in force before it
static int32_t when(int year, const Rule& r, int32_t east) {
  bool leap = Clock::leapYear(year);
  int d;
  if (r.type != MONTH_WEEK_DAY) {
    d = r.day - (r.type == JULIAN && (!leap || r.day <= 59));
  } else {
    int jf = r.mon <= 2;   // Zeller: Jan, Feb are months 13, 14 of the year before
    int y = (year - jf) % 400;
    int dow = (13 * (r.mon + 12 * jf + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7;   // of the 1st
    d = r.day - dow;
    d += (r.week - (d >= 0)) * 7;
    if (monthDays(r.mon, leap) - monthDays(r.mon - 1, leap) <= d) d -= 7;   // week 5 = the last
    d += monthDays(r.mon - 1, leap);
  }
  return d * 86400 + r.at - east;
}

// latest changeover at or before utc sets the offset. A year's two can fall in the next or previous year
int32_t offsetAt(time_t utc, bool* dst) {
  *dst = false;
  if (!zone.has) return zone.std;
  struct tm tm;
  gmtime_r(&utc, &tm);
  int32_t now = tm.tm_yday * 86400 + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
  int year = tm.tm_year + 1900;
  int32_t base = yearSecs(year);   // Jan 1 of y from Jan 1 of year
  for (int y = year + 1; y >= year - YEARS_BACK; y--) {
    int32_t a = when(y, zone.start, zone.std), b = when(y, zone.end, zone.dst);
    bool rev = b < a;   // DST ends first, the south
    if (rev) {
      int32_t t = a;
      a = b;
      b = t;
    }
    if (rev || (a < b && b - a < yearSecs(y))) {
      int pick = b + base <= now ? 2 : a + base <= now ? 1 : 0;
      if (pick) {
        *dst = pick == 2 ? rev : !rev;
        return *dst ? zone.dst : zone.std;
      }
    }
    base -= yearSecs(y - 1);
  }
  *dst = true;   // no year has a changeover: DST all the time
  return zone.dst;
}

}
}  // namespace corium
