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
// slots 0-7 again from 8 up, so /screen can tell them from the bars
enum : char { P_RIGHT = 8, P_LEFT, P_SHUT, P_GHOST, P_SCARED, P_DOT, P_BIG, P_POP };
static const uint16_t FRAME_MS = 80;   // a cell is 2
static const uint8_t GHOSTS = 4;
static const uint8_t LEAD = 8;
static const uint8_t LEAD_MAX = 12;
static const uint8_t SCARE = 4;    // cells
static const uint8_t OVER = 25;    // frames
static const uint8_t MARK_COL = 13;   // # alert, ! warn

static uint8_t s_addr = 0;
static corium::I2CBus::Gate s_bus;
static bool s_lost = false;   // a transfer failed, EN edges may be half latched

static bool lcd_write(const uint8_t* b, uint8_t n) {
  if (s_bus.skip(corium::fastMillis())) return false;
  bool ok = corium::I2CBus::write(s_addr, b, n, CLOCK);
  if (!ok) s_lost = true;
  switch (s_bus.result(ok, corium::fastMillis())) {
    case corium::I2CBus::Gate::BACK: corium::Log::console(PSTR("LCD: Back")); break;
    case corium::I2CBus::Gate::LOST: corium::Log::console(PSTR("LCD: Not answering")); break;
    default: break;
  }
  return ok;
}

// mu and degree, 8 rows each
static const uint8_t GLYPHS[] PROGMEM = {
  0x00, 0x12, 0x12, 0x12, 0x12, 0x1D, 0x10, 0x10,
  0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t GAME_GLYPHS[Lcd2004::CGRAM] PROGMEM = {
  0x0E, 0x1B, 0x1E, 0x1C, 0x1E, 0x1F, 0x0E, 0x00,
  0x0E, 0x1B, 0x0F, 0x07, 0x0F, 0x1F, 0x0E, 0x00,
  0x0E, 0x1B, 0x1F, 0x1F, 0x1F, 0x1F, 0x0E, 0x00,
  0x0E, 0x1F, 0x15, 0x1F, 0x1F, 0x1F, 0x15, 0x00,
  0x0E, 0x11, 0x1B, 0x11, 0x15, 0x11, 0x15, 0x00,
  0x00, 0x00, 0x00, 0x04, 0x04, 0x00, 0x00, 0x00,
  0x00, 0x0E, 0x1F, 0x1F, 0x1F, 0x0E, 0x00, 0x00,
  0x04, 0x15, 0x0E, 0x1B, 0x0E, 0x15, 0x04, 0x00,
};

// A glyph row, slots 1-5 are bars that many columns wide
static uint8_t glyph_row(uint8_t i, bool fx) {
  if (fx) return pgm_read_byte(GAME_GLYPHS + i);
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
  if (_fx) game_loop();
  if (!_present) {
    if (ev & (1u << Counter::TOPIC_COUNTS)) shot_second();
    if (_fx) corium::Registry::dueAt(&display, _g.frame.at + FRAME_MS);
    return;
  }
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
  else if (_fx) corium::Registry::dueAt(&display, _g.frame.at + FRAME_MS);
}

// no lcd: the text goes when /screen stops asking
void Lcd2004::shot_second() {
  if (!_mem || ++_shot_age < SHOT_S) return;
  free(_mem);
  _mem = nullptr;
  _fx = false;
}

void Lcd2004::second() {
  _redraw = true;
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
  if (_cg_fx != _fx) {
    _cg_fx = _fx;
    _cg = 0;
  }
  if (_cg < CGRAM) return glyphs();
  return on ? flush() : 0;
}

// up to RUN glyph rows
uint8_t Lcd2004::glyphs() {
  uint8_t n = CGRAM - _cg < Hd44780I2c::RUN ? CGRAM - _cg : Hd44780I2c::RUN;
  uint8_t d[Hd44780I2c::RUN];
  for (uint8_t k = 0; k < n; k++) d[k] = glyph_row(_cg + k, _cg_fx);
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
  at(1, 0, PSTR("%cSv/h %6s"), G_MU, buf);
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

// five taps, one more ends it
void Lcd2004::fx(unsigned long) {
  if (!_mem) return;
  game_new();
  _fx = true;
  corium::Registry::post(&display);
}

void Lcd2004::button(unsigned long, int8_t) {
  if (!_fx) return;
  _fx = false;
  _redraw = true;
  corium::Registry::post(&display);
}

void Lcd2004::game_new() {
  _g = {};
  _g.blip = display.blip();
  _g.lead = LEAD;
}

static bool notice_up() {
#ifdef APP_NOTICE
  return Notice::shown() != nullptr;
#else
  return false;
#endif
}

void Lcd2004::game_loop() {
  uint32_t ms = corium::fastMillis();
  if (display.alert() || notice_up() || (_present && !display.lit())) _fx = false;
  else if (_g.frame.fresh(ms, FRAME_MS)) return;
  _redraw = true;
  if (!_fx) return;
  game_step();
  _g.frame.mark(ms);   // a new game clears it
}

// a click is a power pellet
void Lcd2004::game_step() {
  uint32_t blip = display.blip();
  if (blip != _g.blip) game_pellet();
  _g.blip = blip;
  if (_g.over) {
    if (!--_g.over) game_new();
    return;
  }
  _g.shut = !_g.shut;
  if (_g.shut) game_move();
}

// the first free cell a few ahead
void Lcd2004::game_pellet() {
  for (uint8_t n = 3; n < COLS; n++) {
    uint8_t i = (_g.pos + n) % PATH;
    if (bitRead(_g.big[i >> 3], i & 7)) continue;
    bitSet(_g.big[i >> 3], i & 7);
    return;
  }
}

void Lcd2004::game_move() {
  uint8_t i = _g.pos = (_g.pos + 1) % PATH;
  _g.score++;
  if (bitRead(_g.big[i >> 3], i & 7)) {
    bitClear(_g.big[i >> 3], i & 7);
    _g.score += 9;
    _g.scare = SCARE;
  }
  if (_g.scare) {
    // half speed
    if ((_g.scare-- & 1) && _g.lead < LEAD_MAX) _g.lead++;
    return;
  }
  // a pellet is 2 cells, they win back 1.6 in the average gap
  float x = display.cpm15() * (1.6f * 2 * FRAME_MS / 60000.0f);
  _g.gain += x < 0.5f ? x : 0.5f;
  if (_g.gain < 1.0f) return;
  _g.gain -= 1.0f;
  if (!--_g.lead) _g.over = OVER;
}

static char dot_or(const uint8_t* big, uint8_t i, uint8_t pos) {
  if (bitRead(big[i >> 3], i & 7)) return P_BIG;
  return i > pos ? P_DOT : ' ';
}

void Lcd2004::game_draw() {
  if (_g.over) at(0, 0, PSTR("GAME OVER"));
  else {
    char buf[12];
    cpm_text(buf, sizeof(buf), display.shown_cpm());
    at(0, 0, PSTR("CPM %s"), buf);
  }
  at(0, 13, PSTR("%7lu"), (unsigned long)_g.score);
  char cells[PATH];
  for (uint8_t i = 0; i < PATH; i++) cells[i] = dot_or(_g.big, i, _g.pos);
  for (uint8_t k = 0; k < GHOSTS && !_g.over; k++) {
    cells[(_g.pos + 2 * PATH - _g.lead - 2 * k) % PATH] = _g.scare ? P_SCARED : P_GHOST;
  }
  char me = _g.pos / COLS & 1 ? P_LEFT : P_RIGHT;
  if (_g.over) me = _g.over & 2 ? P_POP : P_SHUT;
  else if (_g.shut) me = P_SHUT;
  cells[_g.pos] = me;
  uint8_t* to = _mem + TEXT + COLS;
  for (uint8_t i = 0; i < PATH; i++) {
    bool back = i / COLS & 1;
    to[back ? 3 * COLS - 1 - i : i] = (uint8_t)cells[i];   // the middle row runs right to left
  }
}

void Lcd2004::render() {
  blank();
  if (_fx) {
    game_draw();
    return;
  }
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

// The text for /screen, the page draws it. No lcd needed
bool Lcd2004::screen(const uint8_t*& buf, uint16_t& w, uint16_t& h) {
  if (!_present) {
    if (!_mem) _mem = (uint8_t*)malloc(2 * TEXT);
    if (!_mem) return false;
    _shot_age = 0;
    render();
  }
  buf = _mem + TEXT;
  w = TEXT;
  h = 0;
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
  if (!_present) start();
  if (_present) (void)show_now(PSTR("Safe mode"));
}

#ifdef APP_SETUP_CODE
// SETUP_CODE_LCD is the one switch, the screen is written either way
bool Lcd2004::setup_code(corium::AppHooks::SetupScreen op, const char* host, const char* code) {
  namespace AppHooks = corium::AppHooks;
  const bool counts = SETUP_CODE_LCD && _present && !s_bus.lost();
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
