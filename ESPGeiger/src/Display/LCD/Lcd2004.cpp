/*
  Lcd2004.cpp - 20x4 HD44780 on a PCF8574 backpack, display backend.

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
#include "Lcd2004.h"
#ifdef SSD1306_DISPLAY
#if DISP_HAS(DISP_LCD)
#include <stdarg.h>
#include <EGFormat.h>
#include "Counter/Counter.h"
#include "Corium/Net/SetupCode.h"
#include "Counter/CounterMaths.h"
#include "Display/Display.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Measure/Measure.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/Clock.h"
#include "Corium/System/I2CBus.h"
#include "Corium/Util/MathUtil.h"
#include "Corium/Util/Words.h"
#include "App/AppKeys.h"
#include "App/MeasureIds.h"
#include "App/Notice.h"

Lcd2004 lcd2004;
static bool s_added = Display::add(&lcd2004);

static const uint8_t ADDRS[] = { 0x27, 0x3F };   // PCF8574, PCF8574A
static const uint32_t CLOCK = 100000;
static const uint16_t STEP_MS = 6;     // init needs 4.1
static const uint16_t RETRY_MS = 1000;
// by what work() returned: nothing, sent, didn't go
static const uint16_t WAIT_MS[] = { 0, STEP_MS, RETRY_MS };
static const uint8_t RESYNC_S = 30;
static const uint8_t SHOT_S = 5;
// glyph codes in the text, 1-5 are bars that wide, 0 stays free
static const char G_MU = 6;
static const char G_DEG = 7;
static const uint8_t MARK_COL = 13;   // # alert, ! warn

// After 3 bad transfers in a row nothing goes out, apart from one try a minute
static const uint8_t BUS_FAILS = 3;
static const uint32_t BUS_RETRY_MS = 60000;
static uint8_t s_addr = 0;
static uint8_t s_bus_fails = 0;
static uint32_t s_bus_retry = 0;
static bool s_lost = false;   // a transfer failed, EN edges may be half latched

static bool lcd_write(const uint8_t* b, uint8_t n) {
  if (s_bus_fails >= BUS_FAILS && !corium::reached(corium::fastMillis(), s_bus_retry)) return false;
  if (corium::I2CBus::write(s_addr, b, n, CLOCK)) {
    if (s_bus_fails >= BUS_FAILS) corium::Log::console(PSTR("LCD: Back"));
    s_bus_fails = 0;
    return true;
  }
  s_lost = true;
  s_bus_retry = corium::fastMillis() + BUS_RETRY_MS;
  if (s_bus_fails < BUS_FAILS && ++s_bus_fails == BUS_FAILS) {
    corium::Log::console(PSTR("LCD: Not answering"));
  }
  return false;
}

// mu and degree, 8 rows each
static const uint8_t GLYPHS[] PROGMEM = {
  0x00, 0x12, 0x12, 0x12, 0x12, 0x1D, 0x10, 0x10,
  0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00, 0x00,
};
// the same two as /screen columns
static const uint8_t GLYPH_COLS[] PROGMEM = {
  0xFE, 0x20, 0x20, 0x1E, 0x20,
  0x06, 0x09, 0x09, 0x06, 0x00,
};

// 5x7 from space to ~, a column a byte, lsb on top
static const uint8_t FONT[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00,  0x00, 0x00, 0x5F, 0x00, 0x00,  0x00, 0x07, 0x00, 0x07, 0x00,
  0x14, 0x7F, 0x14, 0x7F, 0x14,  0x24, 0x2A, 0x7F, 0x2A, 0x12,  0x23, 0x13, 0x08, 0x64, 0x62,
  0x36, 0x49, 0x56, 0x20, 0x50,  0x00, 0x05, 0x03, 0x00, 0x00,  0x00, 0x1C, 0x22, 0x41, 0x00,
  0x00, 0x41, 0x22, 0x1C, 0x00,  0x14, 0x08, 0x3E, 0x08, 0x14,  0x08, 0x08, 0x3E, 0x08, 0x08,
  0x00, 0x50, 0x30, 0x00, 0x00,  0x08, 0x08, 0x08, 0x08, 0x08,  0x00, 0x60, 0x60, 0x00, 0x00,
  0x20, 0x10, 0x08, 0x04, 0x02,  0x3E, 0x51, 0x49, 0x45, 0x3E,  0x00, 0x42, 0x7F, 0x40, 0x00,
  0x42, 0x61, 0x51, 0x49, 0x46,  0x21, 0x41, 0x45, 0x4B, 0x31,  0x18, 0x14, 0x12, 0x7F, 0x10,
  0x27, 0x45, 0x45, 0x45, 0x39,  0x3C, 0x4A, 0x49, 0x49, 0x30,  0x01, 0x71, 0x09, 0x05, 0x03,
  0x36, 0x49, 0x49, 0x49, 0x36,  0x06, 0x49, 0x49, 0x29, 0x1E,  0x00, 0x36, 0x36, 0x00, 0x00,
  0x00, 0x56, 0x36, 0x00, 0x00,  0x08, 0x14, 0x22, 0x41, 0x00,  0x14, 0x14, 0x14, 0x14, 0x14,
  0x00, 0x41, 0x22, 0x14, 0x08,  0x02, 0x01, 0x51, 0x09, 0x06,  0x32, 0x49, 0x79, 0x41, 0x3E,
  0x7E, 0x11, 0x11, 0x11, 0x7E,  0x7F, 0x49, 0x49, 0x49, 0x36,  0x3E, 0x41, 0x41, 0x41, 0x22,
  0x7F, 0x41, 0x41, 0x22, 0x1C,  0x7F, 0x49, 0x49, 0x49, 0x41,  0x7F, 0x09, 0x09, 0x09, 0x01,
  0x3E, 0x41, 0x49, 0x49, 0x7A,  0x7F, 0x08, 0x08, 0x08, 0x7F,  0x00, 0x41, 0x7F, 0x41, 0x00,
  0x20, 0x40, 0x41, 0x3F, 0x01,  0x7F, 0x08, 0x14, 0x22, 0x41,  0x7F, 0x40, 0x40, 0x40, 0x40,
  0x7F, 0x02, 0x0C, 0x02, 0x7F,  0x7F, 0x04, 0x08, 0x10, 0x7F,  0x3E, 0x41, 0x41, 0x41, 0x3E,
  0x7F, 0x09, 0x09, 0x09, 0x06,  0x3E, 0x41, 0x51, 0x21, 0x5E,  0x7F, 0x09, 0x19, 0x29, 0x46,
  0x46, 0x49, 0x49, 0x49, 0x31,  0x01, 0x01, 0x7F, 0x01, 0x01,  0x3F, 0x40, 0x40, 0x40, 0x3F,
  0x1F, 0x20, 0x40, 0x20, 0x1F,  0x3F, 0x40, 0x38, 0x40, 0x3F,  0x63, 0x14, 0x08, 0x14, 0x63,
  0x07, 0x08, 0x70, 0x08, 0x07,  0x61, 0x51, 0x49, 0x45, 0x43,  0x00, 0x7F, 0x41, 0x41, 0x00,
  0x02, 0x04, 0x08, 0x10, 0x20,  0x00, 0x41, 0x41, 0x7F, 0x00,  0x04, 0x02, 0x01, 0x02, 0x04,
  0x40, 0x40, 0x40, 0x40, 0x40,  0x00, 0x01, 0x02, 0x04, 0x00,  0x20, 0x54, 0x54, 0x54, 0x78,
  0x7F, 0x48, 0x44, 0x44, 0x38,  0x38, 0x44, 0x44, 0x44, 0x20,  0x38, 0x44, 0x44, 0x48, 0x7F,
  0x38, 0x54, 0x54, 0x54, 0x18,  0x08, 0x7E, 0x09, 0x01, 0x02,  0x0C, 0x52, 0x52, 0x52, 0x3E,
  0x7F, 0x08, 0x04, 0x04, 0x78,  0x00, 0x44, 0x7D, 0x40, 0x00,  0x20, 0x40, 0x44, 0x3D, 0x00,
  0x7F, 0x10, 0x28, 0x44, 0x00,  0x00, 0x41, 0x7F, 0x40, 0x00,  0x7C, 0x04, 0x18, 0x04, 0x78,
  0x7C, 0x08, 0x04, 0x04, 0x78,  0x38, 0x44, 0x44, 0x44, 0x38,  0x7C, 0x14, 0x14, 0x14, 0x08,
  0x08, 0x14, 0x14, 0x18, 0x7C,  0x7C, 0x08, 0x04, 0x04, 0x08,  0x48, 0x54, 0x54, 0x54, 0x20,
  0x04, 0x3F, 0x44, 0x40, 0x20,  0x3C, 0x40, 0x40, 0x20, 0x7C,  0x1C, 0x20, 0x40, 0x20, 0x1C,
  0x3C, 0x40, 0x30, 0x40, 0x3C,  0x44, 0x28, 0x10, 0x28, 0x44,  0x0C, 0x50, 0x50, 0x50, 0x3C,
  0x44, 0x64, 0x54, 0x4C, 0x44,  0x00, 0x08, 0x36, 0x41, 0x00,  0x00, 0x00, 0x7F, 0x00, 0x00,
  0x00, 0x41, 0x36, 0x08, 0x00,  0x10, 0x08, 0x08, 0x10, 0x08,
};
static_assert(sizeof(FONT) == 95 * 5, "font is space to ~");
static const uint8_t FONT_FIRST = ' ';
static const uint8_t FONT_LAST = '~';
static const uint8_t FONT_W = 5;
static const uint8_t CELL_W = FONT_W + 1;
static const uint16_t SHOT_W = Lcd2004::COLS * CELL_W;

// A glyph row, slots 1-5 are bars that many columns wide
static uint8_t glyph_row(uint8_t i) {
  uint8_t slot = i >> 3, row = i & 7;
  if (slot >= G_MU) return pgm_read_byte(GLYPHS + ((slot - G_MU) << 3) + row);
  if (!slot) return 0;
  return row < 7 ? (uint8_t)(0x1F & ~(0x1F >> slot)) : 0;
}

void Lcd2004::start() {
  // the oled's unchosen() has set the pins
  if (!corium::I2CBus::begin()) return;
  for (uint8_t a : ADDRS) {
    if (corium::I2CBus::probe(a)) {
      s_addr = a;
      break;
    }
  }
  if (!s_addr) {
    corium::Log::console(PSTR("LCD: No display at 0x27/0x3F"));
    return;
  }
  _mem = (uint8_t*)malloc(2 * TEXT);
  if (!_mem) {
    corium::Log::console(PSTR("LCD: No memory"));
    return;
  }
  memset(_mem, 0xFF, TEXT);   // unknown, so all of it goes out
  blank();
  _lcd.begin(lcd_write);
  _present = true;
  corium::Log::console(PSTR("LCD: Detected at 0x%02X"), s_addr);
  corium::Registry::on(Display::TOPIC_POWER, &display);
  _redraw = true;
  reload();
}

// 0 = backlight off, the lcd has no levels
void Lcd2004::reload() {
  _bright = (uint8_t)corium::Prefs::getUInt("display", EG_K_BRIGHTNESS);
  if (_present) corium::Registry::post(&display);
}

// lost its place, start again. A waiting request keeps its steps
void Lcd2004::resync(uint16_t skip) {
  _skip = _step < Hd44780I2c::INIT_STEPS ? (_skip & skip) : skip;
  _step = 0;
  _cg = 0;
  _pw = UNKNOWN;
  _pos = 0;
  memset(_mem, 0xFF, TEXT);
}

// A send or a wake, and the lcd lit or dark
void Lcd2004::events(uint16_t ev) {
  if (s_lost) {
    s_lost = false;
    resync();   // reset, redraw. Keeps asking in an outage
  }
  if (ev & (1u << Counter::TOPIC_COUNTS)) second();
  if (ev & (1u << Display::TOPIC_POWER)) {
    _redraw = true;
    if (display.lit()) resync();   // it may have lost power while dark
  }
}

void Lcd2004::loop(unsigned long) {
  uint16_t ev = display.events();
  if (!_present) return;
  events(ev);
  if (_redraw && display.lit()) {
    _redraw = false;
    render();
  }
  uint32_t ms = corium::fastMillis();
  if (_sent.fresh(ms, STEP_MS)) {
    corium::Registry::dueAt(&display, _sent.at + STEP_MS);   // the one shot that was due is spent
    return;
  }
  uint8_t r = work();
  if (r == 1) _sent.mark(corium::fastMillis());   // after the transfer, the chip's wait starts then
  if (r) corium::Registry::dueIn(&display, WAIT_MS[r]);
}

void Lcd2004::second() {
  _redraw = true;
  if (_shot && ++_shot_age >= SHOT_S) {
    free(_shot);
    _shot = nullptr;
  }
  if (display.lit() && ++_age >= RESYNC_S) {
    _age = 0;
    resync(Hd44780I2c::NO_CLEAR | Hd44780I2c::NO_RESET);   // never 1 line while it is lit
  }
}

// 0 = nothing to do, 1 = sent, 2 = didn't go
uint8_t Lcd2004::work() {
  if (_step < Hd44780I2c::INIT_STEPS) {
    if (!_lcd.init(_step, _skip)) return 2;
    _step++;
    return 1;
  }
  bool on = display.lit() && _bright;
  if (_pw != on) {
    if (!_lcd.power(on)) return 2;
    _pw = on;
    return 1;
  }
  if (_cg < CGRAM) return glyphs();
  return on ? flush() : 0;
}

// up to RUN glyph rows
uint8_t Lcd2004::glyphs() {
  uint8_t n = CGRAM - _cg < Hd44780I2c::RUN ? CGRAM - _cg : Hd44780I2c::RUN;
  uint8_t d[Hd44780I2c::RUN];
  for (uint8_t k = 0; k < n; k++) d[k] = glyph_row(_cg + k);
  if (!_lcd.run(0x40 | _cg, d, n)) return 2;
  _cg += n;
  return 1;
}

// first cell from _pos that differs, up to RUN on
uint8_t Lcd2004::flush() {
  uint8_t i = _pos, n = 0;
  while (n < TEXT && _mem[TEXT + i] == _mem[i]) {
    i = i + 1 == TEXT ? 0 : i + 1;
    n++;
  }
  if (n == TEXT) return 0;
  uint8_t row = i / COLS, col = i % COLS;
  uint8_t cmd = 0x80 | (uint8_t)(((row & 1) << 6) + (row >> 1) * COLS + col);   // rows 0 2 1 3 in ddram
  uint8_t len = COLS - col < Hd44780I2c::RUN ? COLS - col : Hd44780I2c::RUN;
  if (!_lcd.run(cmd, _mem + TEXT + i, len)) return 2;
  memcpy(_mem + i, _mem + TEXT + i, len);
  _pos = i + len >= TEXT ? 0 : i + len;
  return 1;
}

// boot screens, nothing runs yet. false = send failed
bool Lcd2004::show_now(PGM_P l0, PGM_P l1, const char* l2) {
  blank();
  at(0, 0, l0);
  if (l1) at(1, 0, l1);
  if (l2) at(2, 0, W_FMT_S, l2);
  return push();
}

// The frame out now. false = a send failed
bool Lcd2004::push() {
  uint8_t r;
  while ((r = work()) == 1) delay(STEP_MS);
  if (r) corium::Log::console(PSTR("LCD: Boot screen not sent"));
  return r == 0;
}

void Lcd2004::blank() {
  memset(_mem + TEXT, ' ', TEXT);
}

// printf into the frame, cut at the end of the row, returns the length
uint8_t Lcd2004::at(uint8_t row, uint8_t col, PGM_P fmt, ...) {
  char b[COLS + 1];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf_P(b, sizeof(b), fmt, ap);
  va_end(ap);
  uint8_t n = 0;
  while (b[n] && col + n < COLS) {
    _mem[TEXT + row * COLS + col + n] = (uint8_t)b[n];
    n++;
  }
  return n;
}

// under 10 gets a decimal
static void cpm_text(char* buf, size_t cap, float cpm) {
  if (cpm < 10.0f) format_f(buf, cap, cpm, 1);
  else             snprintf_P(buf, cap, W_FMT_U, (unsigned)CounterMaths::to_int(cpm));
}

// cpm, the time, usv
void Lcd2004::top(float shown) {
  char buf[16];
  cpm_text(buf, sizeof(buf), shown);
  at(0, 0, PSTR("CPM %8s"), buf);
  if (display.alert()) at(0, MARK_COL, PSTR("#"));
  else if (display.warn()) at(0, MARK_COL, PSTR("!"));
  struct tm tm;
  if (corium::Clock::localTm(&tm)) at(0, 15, PSTR("%02d:%02d"), tm.tm_hour, tm.tm_min);
  if (display.no_counts()) {
#if GEIGER_IS_UDPRX(GEIGER_TYPE)
    snprintf_P(buf, sizeof(buf), PSTR("no signal?"));
#else
    snprintf_P(buf, sizeof(buf), PSTR("check tube?"));
#endif
  } else {
    float ratio = display.ratio();
    format_f(buf, sizeof(buf), ratio > 0.0f ? shown / ratio : 0.0f);
  }
  at(1, 0, PSTR("%cSv/h %14s"), G_MU, buf);
}

// full at twice the 15 min average, 5 steps a cell
void Lcd2004::bar(float shown, float m15) {
  float full = m15 * 2.0f;
  if (full < 20.0f) full = 20.0f;
  int level = display.alert() ? 100 : CounterMaths::to_int(shown / full * 100.0f);
  for (uint8_t i = 0; i < COLS; i++) {
    int f = clamp(level - 5 * i, 0, 5);
    _mem[TEXT + 2 * COLS + i] = f ? (uint8_t)f : ' ';
  }
}

// the env sensor, whatever it has
void Lcd2004::env(float t, float h, float p) {
  char buf[16];
  uint8_t col = 0;
  if (!isnan(t)) {
    uint8_t u = corium::m_temp_unit();
    format_f(buf, sizeof(buf), corium::m_celsius_to(t, u), 1);
    col += at(3, col, PSTR("%s%c%c"), buf, u == corium::MT_K ? ' ' : G_DEG, "CFK"[u]) + 1;
  }
  if (!isnan(h)) col += at(3, col, PSTR("%d%%"), CounterMaths::to_int(h)) + 1;
  if (!isnan(p)) at(3, col, PSTR("%dhPa"), CounterMaths::to_int(p));
}

void Lcd2004::render() {
  blank();
  float shown = display.shown_cpm();
  float m15 = display.cpm15();
  top(shown);
  bar(shown, m15);
#ifdef APP_NOTICE
  const char* notice = Notice::shown();
  if (notice) {
    at(3, 0, notice);   // PROGMEM, no formats in it
    return;
  }
#endif
  float t = corium::m_f(M_T), h = corium::m_f(M_H), p = corium::m_f(M_P);
  if (!isnan(t) || !isnan(h) || !isnan(p)) {
    env(t, h, p);
    return;
  }
  char b5[12], b15[12];
  cpm_text(b5, sizeof(b5), display.cpm5());
  cpm_text(b15, sizeof(b15), m15);
  at(3, 0, PSTR("5m %s  15m %s"), b5, b15);
}

// One bitmap column of a cell
static uint8_t cell_column(uint8_t ch, uint8_t k) {
  if (ch >= FONT_FIRST && ch <= FONT_LAST) return pgm_read_byte(FONT + (ch - FONT_FIRST) * FONT_W + k);
  if (ch >= G_MU && ch <= G_DEG) return pgm_read_byte(GLYPH_COLS + (ch - G_MU) * FONT_W + k);
  return ch && ch < G_MU && k < ch ? 0x7F : 0;   // a bar that many columns wide
}

// 20x4 as 120x32 for /screen, kept a few s
bool Lcd2004::screen(const uint8_t*& buf, uint16_t& w, uint16_t& h) {
  if (!_present) return false;
  if (!_shot) _shot = (uint8_t*)malloc(SHOT_W * ROWS);
  if (!_shot) return false;
  _shot_age = 0;
  for (uint8_t i = 0; i < TEXT; i++) {
    uint8_t* o = _shot + (i / COLS) * SHOT_W + (i % COLS) * CELL_W;
    for (uint8_t k = 0; k < FONT_W; k++) o[k] = cell_column(_mem[TEXT + i], k);
    o[FONT_W] = 0;
  }
  buf = _shot;
  w = SHOT_W;
  h = ROWS * 8;
  return true;
}

void Lcd2004::setup_wifi(const char* host, bool pass) {
  if (!_present) return;
  blank();
  at(0, 0, PSTR("Setup portal"));
  at(1, 0, PSTR("Join WiFi:"));
  at(2, 0, W_FMT_S, host);
  if (pass) at(3, 0, PSTR("Pass: web password"));
  (void)push();
}

void Lcd2004::safe_mode() {
  start();
  if (_present) (void)show_now(PSTR("Safe mode"));
}

#ifdef APP_SETUP_CODE
// SETUP_CODE_LCD is the one switch, the screen is written either way
bool Lcd2004::setup_code(corium::AppHooks::SetupScreen op, const char* host, const char* code) {
  namespace AppHooks = corium::AppHooks;
  const bool counts = SETUP_CODE_LCD && _present && s_bus_fails < BUS_FAILS;
  switch (op) {
    case AppHooks::SCREEN_CAN:
      return counts && _bright && display.lit();   // backlight is the screen
    case AppHooks::SCREEN_LIVE:
      return counts;
    case AppHooks::SCREEN_END:
      _redraw = true;
      corium::Registry::post(&display);
      return true;
    default:
      break;
  }
  if (!counts || !_bright || !display.lit()) return false;
  blank();
  at(0, 0, op == AppHooks::SCREEN_PORTAL ? PSTR("Setup portal") : PSTR("WiFi lost"));
  at(1, 0, W_FMT_S, host);
  at(2, 0, PSTR("Pass: %s"), code);
  at(3, 0, PSTR("192.168.4.1"));
  return push();
}
#endif

#endif
#endif
