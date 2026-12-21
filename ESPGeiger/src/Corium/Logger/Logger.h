/*
  Logger.h - Log class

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

#ifndef CORIUM_LOGGER_H
#define CORIUM_LOGGER_H

#include "Arduino.h"
#include "App/AppConfig.h"

// Web log ring in bytes, front coded records
// same RAM as the old 4000 byte text buffer
#ifndef LOG_RING_SIZE
#define LOG_RING_SIZE 3456
#endif
#define LOG_LINE_MAX 255   // chars in a line, without its stamp
#define LOG_STAMP_MAX 12   // room for "HH:MM:SS*" and then some
// rows /cs sends on a first load, after folding. /cs?full=1 sends all
#ifndef LOG_FIRST_ROWS
#define LOG_FIRST_ROWS 100
#endif
// 0 console, 1 error, 2 info, 3 debug. info/debug compile out when LOG_LEVEL is below them
#ifndef LOG_LEVEL
#define LOG_LEVEL    1
#endif

namespace corium {
class Log {
public:
  enum LoggingLevels {LOG_LEVEL_CONSOLE, LOG_LEVEL_ERROR, LOG_LEVEL_INFO, LOG_LEVEL_DEBUG};
  // fmt in flash or SRAM
  static void console(const char* fmt, ...);
  static void vconsole(const char* fmt, va_list ap) { vlog(LOG_LEVEL_CONSOLE, true, fmt, ap); }   // for a lib's log hook
#if LOG_LEVEL >= 2
  static void info(const char* fmt, ...);
#else
  template <class... A> static void info(const char*, A...) {}
#endif
#if LOG_LEVEL >= 3
  static void debug(const char* fmt, ...);
#else
  template <class... A> static void debug(const char*, A...) {}
#endif
  static void banner(const char* fmt, ...);  // Raw serial, no timestamp
  // idx runs 1..65535 and wraps, never 0
  static uint16_t nextIdx();   // idx the next line gets
  enum Kind : uint8_t {KIND_NONE, KIND_CLOCK, KIND_UPTIME};   // no stamp, "HH:MM:SS ", "HH:MM:SS*"
  struct Line {
    char text[LOG_LINE_MAX + 1];   // no stamp, len bytes, not a C string
    uint32_t t;                    // seconds of the day, of the last stamped line
    uint8_t len, tk, k;            // tk = t's stamp kind, k = this line's
    bool same;                     // text and stamp kind as the line before (folds)
  };
  // A reader's place. next() carries on from the oldest if lines dropped
  struct Cursor {
    char room[LOG_STAMP_MAX];   // the stamp goes here, right before l.text
    Line l;
    uint16_t off, want;         // next record, idx of the line next() gives
    uint16_t steps;             // lines since seek, a walk ends at LOG_RING_SIZE
  };
  // next() gives line idx first, 0 or gone = the oldest
  static void seek(Cursor& c, uint16_t idx);
  // next line into c.l, false at end or none left
  static bool next(Cursor& c, uint16_t end);
  // same, only if the text matches c.l, else c stays
  static bool nextSame(Cursor& c, uint16_t end);
  // stamp for t, c.l's text and term in one run of n bytes, term not counted. t = c.l.t,
  // or the first line's after nextSame. Valid until the next call
  static const char* row(Cursor& c, uint32_t t, size_t& n, char term);
  // "HH:MM:SS" and the kind's last char, 9 bytes and a NUL, empty for none
  static void stamp(char* out, uint8_t kind, uint32_t t);
  static void setSerialOn(bool on);
  // For the 8266 tick in SYS context. Lines only go to the ring, serial prints them later
  static void hold(bool on);
  static void flush();   // Called from the console's loop
  static void (*wake)();   // Set by the console, posts to its loop
  static bool serialOn() { return _serial; }

private:
  static void vlog(LoggingLevels level, bool timed, const char* fmt, va_list arg);
  static void AddLog(LoggingLevels level, const char* line, bool timed = true);
  static LoggingLevels _level;
  static bool _serial;
};
}  // namespace corium

#endif
