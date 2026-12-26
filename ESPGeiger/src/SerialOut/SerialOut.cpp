/*
  SerialOut.cpp - Serial Out class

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
#ifdef SERIALOUT

#include <new>
#include <EGFormat.h>
#include <EGHttpServer.h>
#include "SerialOut.h"
#include "App/AppKeys.h"
#include "App/FeatureBits.h"
#include "App/MeasureIds.h"
#include "Counter/Counter.h"
#include "GeigerInput/SerialFormat.h"
#include "Corium/Console/Console.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Measure/Measure.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Words.h"
#include "Corium/Util/MathUtil.h"

CORIUM_PSTR(K_FLAGS,  "flags");
CORIUM_PSTR(K_FORMAT, "format");
CORIUM_PSTR(K_BAUD,   "baud");

#define SOUT_TPL_MAX 128
#define SOUT_BAUD_BOOT 115200   // as Boot

SerialOut serialout;
CORIUM_REGISTER_FEATURE(serialout, FEAT_SERIALOUT)

CORIUM_PSTR(SO_L_FMT,  "Wire format");
CORIUM_PSTR(SO_O_FMT,  "Labelled|MightyOhm|User template");
CORIUM_PSTR(SO_H_TPL,  "User template. See /vars.json for live values. Escapes: \\n \\r \\t");
CORIUM_PSTR(SO_L_BAUD, "Baud override");
CORIUM_PSTR(SO_H_BAUD, "0 = the format's own");
CORIUM_PSTR(SO_O_BAUD, "0|9600|19200|38400|57600|115200");

static const corium::Pref SOUT_PREF_ITEMS[] PROGMEM = {
  {EG_K_INTERVAL, nullptr, nullptr,  "0",  nullptr, 0, 65535,  0,   corium::P_UINT,   corium::P_HIDDEN},
  {K_FLAGS,       nullptr, nullptr,  "0",  nullptr, 0, 255,    0,   corium::P_UINT,   corium::P_HIDDEN},
  {K_FORMAT,      SO_L_FMT,  nullptr,   "0",  SO_O_FMT, 0, 2,     0,   corium::P_ENUM,   0},
  {K_BAUD,        SO_L_BAUD, SO_H_BAUD, "0",  SO_O_BAUD, 0, 0,  0,   corium::P_UINT,   corium::P_ADVANCED},
  {EG_K_TPL,      EG_L_TPL,  SO_H_TPL,  "{cpm}\\n", nullptr, 0, 0,    SOUT_TPL_MAX, corium::P_STRING, corium::P_ADVANCED},
};
static const corium::PrefGroup SOUT_PREF_GROUP PROGMEM = {
  "sout", "Serial out", 1,
  SOUT_PREF_ITEMS,
  sizeof(SOUT_PREF_ITEMS) / sizeof(SOUT_PREF_ITEMS[0]),
  corium::P_CAT_SYSTEM,
};

const corium::PrefGroup* SerialOut::prefsGroup() { return &SOUT_PREF_GROUP; }

void SerialOut::onPrefsLoaded() {
  _interval_s   = (uint16_t)corium::Prefs::getUInt("sout", EG_K_INTERVAL);
  _show = (uint8_t)corium::Prefs::getUInt("sout", K_FLAGS);
  _format     = (uint8_t)corium::Prefs::getUInt("sout", K_FORMAT);
  _baud       = (uint32_t)corium::Prefs::getUInt("sout", K_BAUD);
  if (_rest) drain(true);   // send the rest now, before going off or changing baud
  applyBaud();   // logs the baud while the log still reaches serial
  resolveFormat();
  quiet_logs();
  corium::Registry::every(this, _interval_s > 0 ? LOOP_MS : 0);
}

// Output format ids, not SerialFormat's input ids
static SerialFormat::FormatFn sout_resolve(uint8_t fmt) {
  switch (fmt) {
    case SerialOut::SO_MIGHTYOHM: return SerialFormat::fmt_mightyohm;
    case SerialOut::SO_TEMPLATE:  return SerialFormat::fmt_user_template;
    default: return nullptr;
  }
}

#if !defined(ARDUINO_USB_CDC_ON_BOOT) || ARDUINO_USB_CDC_ON_BOOT == 0
static uint32_t sout_baud(uint8_t fmt) {
  switch (fmt) {
    case SerialOut::SO_MIGHTYOHM: return 9600;
    default: return SOUT_BAUD_BOOT;
  }
}
#endif

void SerialOut::resolveFormat() {
  _fmt_fn = sout_resolve(_format);
}

void SerialOut::save() {
  bool ok = corium::Prefs::putUInt("sout", EG_K_INTERVAL, _interval_s);
  ok &= corium::Prefs::putUInt("sout", K_FLAGS, _show);
  if (!corium::Prefs::commitSoon(corium::fastMillis()) || !ok) corium::Log::console(PSTR("SerialOut: Not saved"));
}

// Only changes baud while streaming, the console stays at the boot baud for recovery
void SerialOut::applyBaud() {
#if !defined(ARDUINO_USB_CDC_ON_BOOT) || ARDUINO_USB_CDC_ON_BOOT == 0
  static uint32_t s_baud = SOUT_BAUD_BOOT;
  uint32_t b = _interval_s ? (_baud ? _baud : sout_baud(_format)) : SOUT_BAUD_BOOT;
  if (b != s_baud) corium::Log::console(PSTR("Serial: %lu baud"), (unsigned long)b);
  s_baud = b;
  Serial.flush();
  Serial.updateBaudRate(b);
#endif
}

SerialOut::SerialOut() {
}

void SerialOut::print_cpm() {
  char buf[32];
  snprintf_P(buf, sizeof(buf), PSTR("CPM: %d\n"), (int)gcounter.get_cpm());
  Serial.print(buf);
}

void SerialOut::print_usv() {
  char buf[32];
  char f[12];
  format_f(f, sizeof(f), gcounter.get_usv());
  snprintf_P(buf, sizeof(buf), PSTR("uSv: %s\n"), f);
  Serial.print(buf);
}

// While lines stream, logs stay off serial so nothing lands between them
void SerialOut::quiet_logs() { corium::Log::setSerialOn(_interval_s == 0 || (!_fmt_fn && !_show)); }

void SerialOut::set_show(int secs) {
  // a bare show with no flags set shows cpm
  if (secs > 0 && _show == 0) {
    _show = SHOW_CPM;
  }
  setInterval((uint16_t)clamp(secs, 0, (int)UINT16_MAX));
}

void SerialOut::setInterval(uint16_t v) {
  _interval_s = v;
  corium::Registry::dueIn(this, REPLAN_MS);
  applyBaud();
  quiet_logs();
  save();
}

void SerialOut::toggle(uint8_t show) {
  _show ^= show;
  quiet_logs();
  save();
}

// console

struct ShowWord {
  char word[4];
  uint8_t show;   // 0 = taken, does nothing
};
static const ShowWord SHOW_WORDS[] PROGMEM = {
  {"cpm", SerialOut::SHOW_CPM},
  {"usv", SerialOut::SHOW_USV},
  {"cps", SerialOut::SHOW_CPS},
  {"hv",  M_HAS_HV ? SerialOut::SHOW_HV : 0},
};

static bool show_toggle(const char* arg) {
  for (const ShowWord& w : SHOW_WORDS) {
    if (strcmp_P(arg, w.word) != 0) continue;
    uint8_t show = pgm_read_byte(&w.show);
    if (show) serialout.toggle(show);
    return true;
  }
  return false;
}

static void cmd_show() {
  char* arg = corium::Console::next();
  if (arg == NULL) {
    // A bare show toggles, on means every 1 s
    serialout.set_show(serialout.interval() > 0 ? 0 : 1);
    return;
  }
  if (show_toggle(arg)) return;
  int32_t n;
  if (strcmp_P(arg, PSTR("off")) == 0) serialout.set_show(0);
  else if (isDigit(arg[0]) && parseI32(arg, &n)) serialout.set_show((int)n);
  else corium::Log::console(PSTR("Show: Unknown arg '%s'"), arg);
}

static void cmd_cpm() { serialout.print_cpm(); }
static void cmd_usv() { serialout.print_usv(); }

CORIUM_REGISTER_CMD(cpm, cmd_cpm)
CORIUM_REGISTER_CMD(usv, cmd_usv)
CORIUM_REGISTER_CMD(show, cmd_show)

struct Line {
  uint8_t flags;
  int cpm;
  float cps, usv;
  int hv;
};

static size_t labelled_line(char* buf, size_t cap, const Line& v) {
  static const char SP[] PROGMEM = " ";
  char f[12];
  size_t pos = 0;
  int n;
  if (v.flags & SerialOut::SHOW_CPM) {
    n = snprintf_P(buf + pos, cap - pos, PSTR("CPM: %d"), v.cpm);
    advancePos(pos, n, cap);
  }
  if (v.flags & SerialOut::SHOW_CPS) {
    format_f(f, sizeof(f), v.cps);
    n = snprintf_P(buf + pos, cap - pos, PSTR("%sCPS: %s"), pos ? SP : PSTR(""), f);
    advancePos(pos, n, cap);
  }
  if (v.flags & SerialOut::SHOW_USV) {
    format_f(f, sizeof(f), v.usv);
    n = snprintf_P(buf + pos, cap - pos, PSTR("%suSv: %s"), pos ? SP : PSTR(""), f);
    advancePos(pos, n, cap);
  }
  if (M_HAS_HV && (v.flags & SerialOut::SHOW_HV)) {
    n = snprintf_P(buf + pos, cap - pos, PSTR("%sHV: %d"), pos ? SP : PSTR(""), v.hv);
    advancePos(pos, n, cap);
  }
  return pos;
}

// Writes what fits the tx fifo now, the rest over the next passes
void SerialOut::send(const char* s, size_t n) {
  if (Serial.availableForWrite() < (int)n) _rest = new (std::nothrow) char[n];
  if (!_rest) {
    // It fits, or there's no heap, so just a blocking write
    Serial.write((const uint8_t*)s, n);
    return;
  }
  memcpy(_rest, s, n);
  _rest_n = (uint16_t)n;
  _rest_at = 0;
  drain(false);
}

void SerialOut::drain(bool wait) {
  size_t n = _rest_n - _rest_at;
  int room = Serial.availableForWrite();
  if (!wait && room < (int)n) n = room;
  Serial.write((const uint8_t*)_rest + _rest_at, n);
  _rest_at += n;
  if (_rest_at < _rest_n) {
    corium::Registry::dueIn(this, 0);
    return;
  }
  delete[] _rest;
  _rest = nullptr;
}

// Only reads what's shown, get_cps walks the ring
static size_t labelled(char* buf, size_t cap, uint8_t flags) {
  if (flags == 0) return 0;

  Line v = { flags, 0, 0, 0, 0 };
  if (flags & SerialOut::SHOW_CPM) v.cpm = gcounter.get_cpm();
  if (flags & SerialOut::SHOW_CPS) v.cps = gcounter.get_cps();
  if (flags & SerialOut::SHOW_USV) v.usv = gcounter.get_usv();
  if (M_HAS_HV && (flags & SerialOut::SHOW_HV)) {
    int32_t hv;
    if (m_hv_volts(&hv)) v.hv = (int)hv;
    else v.flags &= ~SerialOut::SHOW_HV;   // no adc
  }
  size_t pos = labelled_line(buf, cap, v);
  if (pos == 0) return 0;
  if (pos < cap - 1) buf[pos++] = '\n';
  return pos;
}

void SerialOut::loop(unsigned long now) {
  uint32_t period = (uint32_t)_interval_s * 1000UL;
  bool due = (now - _fired_ms) >= period;
  // If the next line is due or it's off, send the rest now
  if (_rest) {
    drain(due);
    if (_rest) return;
  }
  if (_interval_s == 0) {
    corium::Registry::every(this, 0);
    return;
  }
  if (!due) {
    corium::Registry::dueAt(this, _fired_ms + period);
    return;
  }
  _fired_ms = now;
  corium::Registry::dueAt(this, now + period);

  if (_fmt_fn) {
    char line[SOUT_TPL_MAX * 2];  // vars grow it, cut cleanly past this
    size_t n = _fmt_fn(line, sizeof(line));
    if (n) send(line, n);
    return;
  }
  char buf[80];
  size_t n = labelled(buf, sizeof(buf), _show);
  if (n) send(buf, n);
}

// HTTP routes

static void hSerial(EGHttpRequest& req, EGHttpResponse& res, void*) {
  serialout.set_show(serialout.interval() == 0 ? 1 : 0);
  res.send(200, FPSTR(HTTP_CT_PLAIN), FPSTR(W_OK_TEXT));
}

void SerialOut::registerRoutes(EGHttpServer& http) {
  http.on(F("/serial"), EGHttpRequest::GET, hSerial);
}
#endif
