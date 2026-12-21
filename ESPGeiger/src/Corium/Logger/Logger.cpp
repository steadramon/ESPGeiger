/*
  Logger.cpp - Log class

  Copyright (C) 2022 @steadramon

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

#include <stdarg.h>
#include "Logger.h"
#include "Corium/System/Clock.h"
#include "Corium/System/Uptime.h"
#include "Corium/Util/ByteIO.h"

corium::Log::LoggingLevels corium::Log::_level = (corium::Log::LoggingLevels)LOG_LEVEL;
bool corium::Log::_serial = true;

// On esp32 other tasks log too, so it needs a lock
#ifdef ESP32
#include <freertos/semphr.h>
static SemaphoreHandle_t s_lock = nullptr;   // made on the first log, which is in setup
#define LOG_LOCK()   do { if (!s_lock) s_lock = xSemaphoreCreateMutex(); \
                          xSemaphoreTake(s_lock, portMAX_DELAY); } while (0)
#define LOG_UNLOCK() xSemaphoreGive(s_lock)
#else
#define LOG_LOCK()
#define LOG_UNLOCK()
#endif

// Only used under LOG_LOCK
static char s_line[256];

void corium::Log::vlog(LoggingLevels level, bool timed, const char* fmt, va_list arg)
{
  if (level > _level) return;
  LOG_LOCK();
  vsnprintf_P(s_line, sizeof(s_line), fmt, arg);
  // Bytes from a peer (an SSID say) can't split the ring or fake a line
  for (char* c = s_line; *c; c++) {
    if ((uint8_t)*c < ' ' || *c == 0x7f) *c = '?';  // DEL
  }
  AddLog(level, s_line, timed);
  LOG_UNLOCK();
}

void corium::Log::console(const char* fmt, ...)
{
  va_list arg;
  va_start(arg, fmt);
  vlog(LOG_LEVEL_CONSOLE, true, fmt, arg);
  va_end(arg);
}


#if LOG_LEVEL >= 2
void corium::Log::info(const char* fmt, ...)
{
  va_list arg;
  va_start(arg, fmt);
  vlog(LOG_LEVEL_INFO, true, fmt, arg);
  va_end(arg);
}
#endif

#if LOG_LEVEL >= 3
void corium::Log::debug(const char* fmt, ...)
{
  va_list arg;
  va_start(arg, fmt);
  vlog(LOG_LEVEL_DEBUG, true, fmt, arg);
  va_end(arg);
}
#endif

void corium::Log::banner(const char* fmt, ...)
{
  va_list arg;
  va_start(arg, fmt);
  vlog(LOG_LEVEL_CONSOLE, false, fmt, arg);
  va_end(arg);
}

static const uint16_t NOOFF = 0xFFFF;   // not walked yet
static const uint32_t DAY = 86400;
static const size_t HDR_MAX = 12;   // longest record header is 9 bytes

static_assert(LOG_RING_SIZE >= 2 * (LOG_LINE_MAX + HDR_MAX) && LOG_RING_SIZE < NOOFF, "LOG_RING_SIZE");
static_assert(offsetof(corium::Log::Cursor, l) == LOG_STAMP_MAX, "stamp room");

// Ring of front coded records, one per line after the oldest:
//   uvar t      0 = stamp follows: u8 kind, then uvar secs of day (none = no secs)
//               else secs of day since the last stamped line, +1, mod a day
//   uvar keep   chars shared with the line before
//   uvar add    chars after those, then the add bytes
// oldest and newest line are kept decoded, to drop and to code against
// a line's idx is its place: s_hidx for the oldest, +1 each
static uint8_t s_ring[LOG_RING_SIZE];
static uint16_t s_off = 0, s_used = 0;   // oldest record, bytes of records
static uint16_t s_hidx = 1, s_next = 1;  // idx of the oldest, idx of the next. Equal = none
static corium::Log::Line s_head, s_tail;

static bool s_held = false;
static uint16_t s_owed = 0;   // first line serial hasn't printed yet, 0 = none

void (*corium::Log::wake)() = nullptr;

void corium::Log::hold(bool on) {
  s_held = on;
  if (!on && s_owed && wake) wake();
}

static uint16_t inc(uint16_t i) { return i == 0xFFFF ? 1 : i + 1; }
static uint16_t dec(uint16_t i) { return i == 1 ? 0xFFFF : i - 1; }
// Lines from a to b, idx run 1..65535 and round
static uint16_t dist(uint16_t a, uint16_t b) { return b >= a ? b - a : (uint16_t)(b - a + 0xFFFF); }
static uint16_t wrap(uint32_t o) { return o >= LOG_RING_SIZE ? o - LOG_RING_SIZE : o; }

static void ring_put(uint16_t off, const uint8_t* src, size_t n)
{
  size_t a = LOG_RING_SIZE - off;
  if (n <= a) { memcpy(s_ring + off, src, n); return; }
  memcpy(s_ring + off, src, a);
  memcpy(s_ring, src + a, n - a);
}

static void ring_get(uint8_t* dst, uint16_t off, size_t n)
{
  size_t a = LOG_RING_SIZE - off;
  if (n <= a) { memcpy(dst, s_ring + off, n); return; }
  memcpy(dst, s_ring + off, a);
  memcpy(dst + a, s_ring, n - a);
}

// Bytes of records from off to the last one
static uint16_t ring_left(uint16_t off)
{
  uint16_t e = wrap((uint32_t)s_off + s_used);
  uint16_t n = e >= off ? e - off : e + LOG_RING_SIZE - off;
  return n ? n : s_used;
}

struct Head {
  uint32_t t, keep, add;
  uint8_t tk, k, size;
};

// header at off, left = bytes of records from there. false = not a record
static bool read_head(const corium::Log::Line& l, uint16_t off, uint16_t left, Head& h)
{
  uint8_t b[HDR_MAX];
  uint16_t n = left < sizeof(b) ? left : sizeof(b);
  ring_get(b, off, n);
  ByteReader r(b, n);
  h.t = l.t;
  h.tk = h.k = l.tk;
  uint32_t d = r.uvar();
  if (d) {
    if (!h.tk || d > DAY) return false;
    h.t += d - 1;
    if (h.t >= DAY) h.t -= DAY;
  } else {
    h.k = r.u8();
    if (h.k > corium::Log::KIND_UPTIME) return false;
    if (h.k) {
      h.t = r.uvar();
      h.tk = h.k;
    }
  }
  h.keep = r.uvar();
  h.add = r.uvar();
  h.size = (uint8_t)r.at();
  return r.ok() && h.t < DAY && h.keep <= l.len && h.add <= LOG_LINE_MAX - h.keep && h.size + h.add <= left;
}

// Decodes the record at off onto l. Returns its size, 0 = bad record
// same: false if the text differs, l untouched
static uint16_t step(corium::Log::Line& l, uint16_t off, uint16_t left, bool same)
{
  Head h;
  if (!read_head(l, off, left, h)) return 0;
  bool same_text = !h.add && h.keep == l.len && h.k == l.k && h.k;
  if (same && !same_text) return 0;
  ring_get((uint8_t*)l.text + h.keep, wrap((uint32_t)off + h.size), h.add);
  l.len = (uint8_t)(h.keep + h.add);
  l.t = h.t;
  l.tk = h.tk;
  l.k = h.k;
  l.same = same_text;
  return (uint16_t)(h.size + h.add);
}

// Drops the oldest line. A bad record leaves only the newest
static void drop()
{
  uint16_t n = step(s_head, s_off, s_used, false);
  if (n) {
    s_off = wrap((uint32_t)s_off + n);
    s_used -= n;
    s_hidx = inc(s_hidx);
  } else {
    s_head = s_tail;
    s_used = 0;
    s_hidx = dec(s_next);
  }
}

static void load(corium::Log::Line& l, const char* text, size_t len, uint8_t k, uint32_t t)
{
  memcpy(l.text, text, len);
  l.len = (uint8_t)len;
  l.k = k;
  l.same = false;
  if (k) {
    l.tk = k;
    l.t = t;
  }
}

// A timed line: clock or uptime stamp, and its seconds of the day
static uint8_t stamp_now(uint32_t& t)
{
#ifndef DISABLE_LOG_TS
  struct tm tm;
  if (corium::Clock::localTm(&tm)) {
    t = (uint32_t)tm.tm_hour * 3600 + (uint32_t)tm.tm_min * 60 + (uint32_t)tm.tm_sec;
    return corium::Log::KIND_CLOCK;
  }
  // * = uptime, not clock
  corium::Uptime::Split u = corium::Uptime::split((uint32_t)corium::Uptime::seconds());
  t = (uint32_t)u.h * 3600 + (uint32_t)u.m * 60 + u.s;
  return corium::Log::KIND_UPTIME;
#else
  return corium::Log::KIND_NONE;
#endif
}

// stamp: step from the newest line if same kind, else kind and time
static void put_stamp(ByteWriter& w, uint8_t k, uint32_t t)
{
  if (k && k == s_tail.tk) {
    w.uvar((t >= s_tail.t ? t - s_tail.t : t + DAY - s_tail.t) + 1);
  } else {
    w.uvar(0);
    w.u8(k);
    if (k) w.uvar(t);
  }
}

// Based on arendst/Tasmota addLog (support.ino)
void corium::Log::AddLog(corium::Log::LoggingLevels level, const char* line, bool timed)
{
  uint32_t t = 0;
  uint8_t k = timed ? stamp_now(t) : KIND_NONE;
  if (_serial && s_held) {
    if (!s_owed) s_owed = s_next;
  } else if (_serial) {
    flush();   // print the held lines first
    char st[LOG_STAMP_MAX];
    stamp(st, k, t);
    Serial.print(st);
    Serial.println(line);
  }

  size_t len = strlen(line);
  if (s_next == s_hidx) {   // the first line
    load(s_head, line, len, k, t);
    load(s_tail, line, len, k, t);
    s_next = inc(s_next);
    return;
  }
  size_t keep = 0;
  while (keep < len && keep < s_tail.len && line[keep] == s_tail.text[keep]) keep++;
  uint8_t h[HDR_MAX];
  ByteWriter w(h, sizeof(h));
  put_stamp(w, k, t);
  w.uvar((uint32_t)keep);
  w.uvar((uint32_t)(len - keep));
  size_t need = w.at() + len - keep;
  while ((size_t)(LOG_RING_SIZE - s_used) < need) drop();
  uint16_t at = wrap((uint32_t)s_off + s_used);
  ring_put(at, h, w.at());
  ring_put(wrap((uint32_t)at + w.at()), (const uint8_t*)line + keep, len - keep);
  s_used += (uint16_t)need;
  memcpy(s_tail.text + keep, line + keep, len - keep);
  s_tail.len = (uint8_t)len;
  s_tail.k = k;
  if (k) {
    s_tail.tk = k;
    s_tail.t = t;
  }
  s_next = inc(s_next);
}

void corium::Log::stamp(char* out, uint8_t kind, uint32_t t)
{
  if (!kind) {
    out[0] = '\0';
    return;
  }
  snprintf_P(out, LOG_STAMP_MAX, PSTR("%02u:%02u:%02u%c"), (unsigned)(t / 3600), (unsigned)(t / 60 % 60),
             (unsigned)(t % 60), kind == KIND_CLOCK ? ' ' : '*');
}

uint16_t corium::Log::nextIdx()
{
  LOG_LOCK();
  uint16_t i = s_next;
  LOG_UNLOCK();
  return i;
}

void corium::Log::seek(Cursor& c, uint16_t idx)
{
  c.want = idx;
  c.off = NOOFF;
  c.steps = 0;
}

// from c.want on, count = lines in the ring, end = where the reply stops
// same = only a line with the text c holds
static bool read(corium::Log::Cursor& c, uint16_t end, uint16_t count, bool same)
{
  uint16_t d = dist(s_hidx, c.want);
  if (same) {
    if (c.off == NOOFF || !d || d >= count) return false;
  } else if (d >= count) {   // gone, take the oldest
    uint16_t e = dist(s_hidx, end);
    if (!e || e > count) return false;
    c.want = s_hidx;
    d = 0;
  }
  if (!d) {
    c.l = s_head;
    c.l.same = false;
    c.off = s_off;
    return true;
  }
  if (c.off == NOOFF) {   // walk to the line before it
    c.l = s_head;
    c.off = s_off;
    for (uint16_t i = 1; i < d; i++) {
      uint16_t n = step(c.l, c.off, ring_left(c.off), false);
      if (!n) {
        c.off = NOOFF;
        return false;
      }
      c.off = wrap((uint32_t)c.off + n);
    }
  }
  uint16_t n = step(c.l, c.off, ring_left(c.off), same);
  c.off = wrap((uint32_t)c.off + n);
  return n != 0;
}

static bool advance(corium::Log::Cursor& c, uint16_t end, bool same)
{
  LOG_LOCK();
  if (!c.want) c.want = s_hidx;
  uint16_t count = dist(s_hidx, s_next);
  bool got = count && c.steps < LOG_RING_SIZE && c.want != end && c.want != s_next && read(c, end, count, same);
  if (got) {
    c.want = inc(c.want);
    c.steps++;
  }
  LOG_UNLOCK();
  return got;
}

bool corium::Log::next(Cursor& c, uint16_t end)
{
  return advance(c, end, false);
}

bool corium::Log::nextSame(Cursor& c, uint16_t end)
{
  return advance(c, end, true);
}

const char* corium::Log::row(Cursor& c, uint32_t t, size_t& n, char term)
{
  char st[LOG_STAMP_MAX];
  stamp(st, c.l.k, t);
  size_t sl = strlen(st);
  char* p = (char*)&c + offsetof(Cursor, l) - sl;
  memcpy(p, st, sl);
  c.l.text[c.l.len] = term;
  n = sl + c.l.len;
  return p;
}

// Prints the owed lines, any the ring already dropped are lost
__attribute__((noinline)) static void print_owed()
{
  corium::Log::Cursor c;
  uint16_t end = s_next;
  corium::Log::seek(c, s_owed);
  s_owed = 0;
  size_t n;
  while (corium::Log::next(c, end)) Serial.println(corium::Log::row(c, c.l.t, n, '\0'));
}

void corium::Log::flush()
{
  if (s_owed && !s_held) print_owed();
}

void corium::Log::setSerialOn(bool on)
{
  _serial = on;
}
