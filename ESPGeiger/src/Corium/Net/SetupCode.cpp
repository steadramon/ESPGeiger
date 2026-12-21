/*
  SetupCode.cpp - made once from the hardware RNG, kept in wifi.ap_code, shown before it is used.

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
#include "SetupCode.h"
#ifdef APP_SETUP_CODE
#include <Arduino.h>
#include "Wifi.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/AppHooks.h"
#include "Corium/System/BootGuard.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Util/Wipe.h"

using corium::SetupCode::LEN;
using corium::SetupCode::ALPHA_N;

// the look-alikes of 0 1 5 8 6 2, and Q, left out
const char corium::SetupCode::ALPHABET[] PROGMEM = "ACDEFHJKLMNPRTUVWXY2346789";
const char corium::SetupCode::K_CODE[] PROGMEM = "ap_code";
const char corium::SetupCode::K_LOCK[] PROGMEM = "ap_lock";
static_assert(sizeof(corium::SetupCode::ALPHABET) == ALPHA_N + 1, "ALPHA_N counts the set");

static const uint8_t TOP = 256 - 256 % ALPHA_N;   // bytes under it map even, the rest are drawn again
static const uint8_t WORDS_MAX = 64;              // a dead source stops here
static const uint8_t TRIES = 4;                   // a flat or repeating draw is thrown away
static char s_code[LEN + 1] = "";                 // what the AP in use is locked with
static bool s_hidden = false;                     // a tap took it off the screen

static bool in_set(char c) {
  for (uint8_t i = 0; i < ALPHA_N; i++) {
    if ((char)pgm_read_byte(corium::SetupCode::ALPHABET + i) == c) return true;
  }
  return false;
}

bool corium::SetupCode::valid(const char* s) {
  if (strlen(s) != LEN) return false;
  for (uint8_t i = 0; i < LEN; i++) {
    if (!in_set(s[i])) return false;
  }
  return true;
}

static bool draw(char* out, uint32_t (*rnd)()) {
  uint8_t n = 0;
  for (uint8_t w = 0; w < WORDS_MAX && n < LEN; w++) {
    uint32_t r = rnd();
    for (uint8_t b = 0; b < 4 && n < LEN; b++, r >>= 8) {
      uint8_t v = (uint8_t)r;
      if (v < TOP) out[n++] = pgm_read_byte(corium::SetupCode::ALPHABET + v % ALPHA_N);
    }
  }
  out[n] = 0;
  return n == LEN;
}

// all one character, or the same few over and over: what a stuck source makes
static bool dull(const char* s) {
  for (uint8_t p = 1; p <= 4; p++) {
    uint8_t i = 0;
    while (i + p < LEN && s[i] == s[i + p]) i++;
    if (i + p >= LEN) return true;
  }
  return false;
}

bool corium::SetupCode::make(char* out, uint32_t (*rnd)()) {
  for (uint8_t t = 0; t < TRIES; t++) {
    if (draw(out, rnd) && !dull(out)) return true;
  }
  wipe(out, LEN + 1);
  return false;
}

// The pref's code, or a new one saved. The screen has to show what the AP will use
static bool take(char* code) {
  const char* have = corium::Prefs::getString("wifi", corium::SetupCode::K_CODE);
  if (corium::SetupCode::valid(have)) {
    strlcpy(code, have, LEN + 1);
    return true;
  }
  if (!corium::SetupCode::make(code, corium::DeviceInfo::hwRandom)) return false;
  if (!corium::Prefs::put("wifi", corium::SetupCode::K_CODE, code) || !corium::Prefs::commit(false)) {
    corium::Log::console(PSTR("WiFi: Setup code not saved"));
  }
  return true;
}

const char* corium::SetupCode::arm(const char* host, bool portal) {
  using namespace corium;
  release();
  if (!Prefs::getBool("sys", K_LOCK) || BootGuard::safeMode()) return nullptr;
  const AppHooks::SetupScreen show = portal ? AppHooks::SCREEN_PORTAL : AppHooks::SCREEN_HOTSPOT;
  char code[LEN + 1];
  // no screen, no code made
  if (!AppHooks::setupCode(AppHooks::SCREEN_CAN, host, nullptr)) {
    Log::console(PSTR("WiFi: Setup code: no screen"));
    return nullptr;
  }
  if (!take(code)) {
    Log::console(PSTR("WiFi: Setup code: none made"));
    wipe(code, sizeof(code));
    return nullptr;
  }
  if (!AppHooks::setupCode(show, host, code)) {
    Log::console(PSTR("WiFi: Setup code: screen not proven"));
    wipe(code, sizeof(code));
    return nullptr;
  }
  strlcpy(s_code, code, sizeof(s_code));
  wipe(code, sizeof(code));
  Serial.print(F("Setup code "));   // serial only, the web log keeps no code
  Serial.println(s_code);
  return s_code;
}

const char* corium::SetupCode::shown() {
  return s_code[0] && corium::Wifi::ap && !s_hidden ? s_code : nullptr;
}

void corium::SetupCode::hide() { s_hidden = true; }

bool corium::SetupCode::lost() {
  return s_code[0] && !corium::AppHooks::setupCode(corium::AppHooks::SCREEN_LIVE, nullptr, nullptr);
}

void corium::SetupCode::release() {
  wipe(s_code, sizeof(s_code));
  s_hidden = false;
}
#endif
