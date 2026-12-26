/*
  GeigerInput/Type/Serial.cpp - Class for Serial type counter

  Copyright (C) 2024 @steadramon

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
#include "Serial.h"
#include "Corium/System/FastMillis.h"

#if GEIGER_IS_SERIAL(GEIGER_TYPE) && !GEIGER_IS_TEST(GEIGER_TYPE)

#include "Corium/Logger/Logger.h"
#include "Corium/Platform/Chip.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Util/MathUtil.h"
#include "GeigerPrefs/GeigerKeys.h"
#include "Counter/Counter.h"
#include "Counter/Tube.h"
#include "GeigerInput/SerialFormat.h"

#if CORIUM_HAS_TIMER1 || defined(CORIUM_LINUX)
// 64 bytes gives the isr some margin at 115200
static GeigerPort<64> s_port;
#else
// a page can hold the loop 5 s: 6 lines of 62, ~6 edges a char
static GeigerPort<384, 384 * 6> s_port;
#endif

GeigerSerial::GeigerSerial() {
};

void GeigerSerial::begin() {
  uint8_t st = (uint8_t)corium::Prefs::getUInt("counter", EG_K_SERIAL_TYPE);
  if (SerialFormat::is_known(st)) _serial_type = st;
  uint32_t    baud = SerialFormat::baud_for(_serial_type);
  const char* name = SerialFormat::name_for(_serial_type);
  if (baud == 0) baud = 9600;    // unknown pref
  _use_cps = false;
#ifdef CORIUM_LINUX
  _gmc_on = _serial_type == GEIGER_STYPE_GMC;
#endif
  if (name && corium::Prefs::getString("counter", EG_K_GEIGER_MODEL)[0] == '\0') {
    Tube::set_model(name);
  }
#ifdef CORIUM_LINUX
  // the tty and its real baud are said when it opens
  corium::Log::console(PSTR("GeigerSerial: %s (type %d) hasCPS=%d"),
                       name ? name : PSTR("?"), _serial_type, SerialFormat::has_cps(_serial_type) ? 1 : 0);
#else
  corium::Log::console(PSTR("GeigerSerial: %s (type %d) BAUD: %lu RXPIN: %d hasCPS=%d"),
                       name ? name : PSTR("?"), _serial_type, baud, _rx_pin,
                       SerialFormat::has_cps(_serial_type) ? 1 : 0);
#endif
#ifdef CORIUM_LINUX
  if (_gmc_on) {   // it opens the port itself, again after a bad read
    _gmc.begin(baud, _rx_pin, _tx_pin, corium::fastMillis());
    _polls = true;
    return;
  }
#endif
  // No line yet doesn't mean no input, the wait starts here. A port that won't open does
  if (!s_port.begin(baud, _rx_pin, _tx_pin)) {
    corium::Log::console(PSTR("GeigerSerial: ERROR port would not open"));
    _line.clear();
  } else {
    _line.mark(corium::fastMillis());
  }
  s_port.flush();
  _idle_ms = (uint8_t)clamp<uint32_t>(50000UL / baud, 1, 4);   // ~5 chars
#ifdef CORIUM_LINUX
  _idle_ms = 50;   // fd wakes the loop, this bounds the wait
#endif
  _polls = true;
}

// well over a 64 B line at the slowest baud
#define GEIGERSERIAL_LINE_TIMEOUT_MS 1000

// bad lines in a row before a drain
#define GEIGERSERIAL_BAD_LIMIT 20

// Connected means a good line within this long, and no drain
#define GEIGERSERIAL_OK_MS 60000

// cps lines further apart than this (show 5) use cpm, held for the gap plus some
#define GEIGERSERIAL_CPS_GAP_MS 1500
#define GEIGERSERIAL_SLACK_MS 5000

inline __attribute__((always_inline)) void GeigerSerial::bad_line() {
  _bad_streak++;
  if (_bad_streak >= GEIGERSERIAL_BAD_LIMIT) drainPort();
}

// Skip the rest of the line, its tail would parse as a line of its own
void GeigerSerial::drop_line() {
  clear_line();
  _discard = true;
  bad_line();
}

void GeigerSerial::check_overflow() {
  if (s_port.overflow()) {
    _cut = true;
    if (_cut_log.take(corium::fastMillis(), 60000UL, 1)) {
      corium::Log::console(PSTR("GeigerSerial: receive overflow, lines lost"));
    }
  }
  // the last line is short, don't join the next to it
  if (_cut && !s_port.available()) {
    clear_line();
    _cut = false;
  }
}

void GeigerSerial::pullSerial() {
  static_assert(sizeof(_serial_buffer) < 256,
                "maxRead is uint8_t: a 256-byte buffer truncates it to 0 and stops all input");
  uint8_t maxRead = sizeof(_serial_buffer);
  bool got_any = false;
  while (s_port.available() && maxRead--) {
    char input = s_port.read();
    got_any = true;
    if (_discard) {
      if (input == '\n') _discard = false;
      continue;
    }
    if (input != '\n' && input != '\r' && !isPrintable((uint8_t)input)) {
      drop_line();
      continue;
    }
    _serial_buffer[_serial_idx++] = input;
    if (input == '\n') {
      _serial_buffer[_serial_idx++] = '\0';
      handleSerial(_serial_buffer);
      clear_line();
    } else if (_serial_idx >= sizeof(_serial_buffer) - 2) {
      drop_line();   // too long
    }
  }
  if (got_any) _rx_ms = corium::fastMillis();
  check_overflow();
}

#ifdef CORIUM_LINUX
static_assert(GMC_HOLD_CPS_MS == GEIGERSERIAL_QUIET_MS, "held 10 s as the text-line senders do");
// cps = that second's clicks via _carry, as a cps line; cpm as any cpm sender
void GeigerSerial::gmcLoop() {
  uint32_t now = corium::fastMillis();
  _gmc.loop(s_port, now);
  bool fresh = _gmc.fresh_read();
  if (fresh) setLastBlip();
  if (fresh && _gmc.per_second()) {
    _carry += (float)_gmc.value(now);
    _use_cps = true;
    _cps_seen.mark(now);
  }
  _cpm = _gmc.per_second() ? 0 : (int)_gmc.value(now);
  _ok = _gmc.ok(now);
  _poll_at = _gmc.wake(now);
}
#endif

void GeigerSerial::loop() {
#ifdef CORIUM_LINUX
  if (_gmc_on) {
    gmcLoop();
    return;
  }
#endif
  // Time out a half line, else a stray byte polls every pass
  if ((_serial_idx != 0 || _discard) && (corium::fastMillis() - _rx_ms) > GEIGERSERIAL_LINE_TIMEOUT_MS) {
    clear_line();
    _discard = false;
  }
  pullSerial();
  uint32_t now = corium::fastMillis();
  _poll_at = (_serial_idx || _discard) ? now : now + _idle_ms;   // every pass while mid line
  bool line = _line.fresh(now, GEIGERSERIAL_OK_MS);
  _ok = !_drain.fresh(now, GEIGERSERIAL_OK_MS) && line;
  if (_cpm <= 0) return;
  if (corium::fastMillis() - _good_ms > _hold_ms) _cpm = 0;
}

// saturate, don't wrap
static inline uint16_t clamp_batch(int n) {
  if (n < 0)      return 0;
  if (n > 0xFFFF) return 0xFFFF;
  return (uint16_t)n;
}

void GeigerSerial::stopForOTA() {
  s_port.pause();
}

void GeigerSerial::restartAfterOTA() {
  clear_line();
  _discard = false;
  s_port.resume();
}

void GeigerSerial::secondTicker() {
  // The sender can switch cps on and off
  if (_use_cps) {
    int c = max((int)_carry, 0);
    if (_carry > 0) _carry = 0;   // below 0 the cpm counted too many
    setCounter(c, false);
    if (c > 0) Counter::on_pulse_batch(clamp_batch(c), (uint32_t)micros(), 1000000UL);
    _use_cps = false;
    return;
  }
  // A cps sender's line comes next tick
  if (!_cps_slow && _cps_seen.fresh(corium::fastMillis(), GEIGERSERIAL_QUIET_MS)) return;
  // cpm/60 each second with the fraction carried over, multiply to avoid a soft-float divide
  static constexpr float INV_60 = 1.0f / 60.0f;
  _carry += (float)_cpm * INV_60;
  if (_carry >= 1.0f) {
    int full_clicks = (int)_carry;
    _carry -= full_clicks;
    if (_late) _held -= full_clicks;   // the next line settles up if it's close
    setCounter(full_clicks, false);
    Counter::on_pulse_batch(clamp_batch(full_clicks), (uint32_t)micros(), 1000000UL);
  }
}

void GeigerSerial::drainPort() {
  static const char DRAIN[] PROGMEM = "GeigerSerial: %u bad lines, draining port";
  unsigned long now = corium::fastMillis();
  if (_drain_log.take(now, 60000UL, 1)) {
    corium::Log::console(DRAIN, _bad_streak);
  } else {
    corium::Log::debug(DRAIN, _bad_streak);
  }
  s_port.flush();
  clear_line();
  _bad_streak = 0;
  _drain.mark(now);
}

void GeigerSerial::handleSerial(char* input) {
  int cpm = 0;
  int cps = -1;
  if (!SerialFormat::parse_cpm(_serial_type, input, &cpm, &cps)) {
    bad_line();
    return;
  }

  corium::Log::debug(PSTR("GeigerSerial: Loop - %d"), cpm);
  setLastBlip();
  _cpm = cpm;
  uint32_t now = corium::fastMillis();
  uint32_t gap = _good_ms ? now - _good_ms : 0;
  _good_ms = now;
  if (cps >= 0) {
    _cps_slow = gap > GEIGERSERIAL_CPS_GAP_MS;
    if (_cps_slow) {
      int owed = _carry < 0 ? (int)floorf(_carry) : 0;   // the cpm counted too many
      _carry -= owed;
      _held = cps + owed;   // counts if the next is close: a stall, not a slow sender
      _hold_ms = clamp<uint32_t>(gap + GEIGERSERIAL_SLACK_MS, GEIGERSERIAL_QUIET_MS,
                                 GEIGERSERIAL_OK_MS + GEIGERSERIAL_SLACK_MS);
    } else {
      _carry += (float)cps;
      if (_late) _carry += (float)_held;
      _hold_ms = GEIGERSERIAL_QUIET_MS;
      _use_cps = true;
    }
    _cps_seen.mark(now);
  }
  _late = cps >= 0 && _cps_slow;
  _line.mark(_good_ms);
  // Each good line takes 3 off the bad streak
  _bad_streak = max((int)_bad_streak - 3, 0);
}

#endif // GEIGER_TYPE_SERIAL
