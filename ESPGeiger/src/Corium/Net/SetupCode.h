/*
  SetupCode.h - the setup hotspot's WiFi key, a code the owner reads off the screen.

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
#ifndef CORIUM_SETUPCODE_H
#define CORIUM_SETUPCODE_H

#include "App/AppConfig.h"
#ifdef APP_SETUP_CODE
#include <stddef.h>
#include <stdint.h>
#include "Corium/Prefs/Prefs.h"

// each a switch, -D to set
#ifndef SETUP_CODE_LEN
#define SETUP_CODE_LEN 8   // 8..10
#endif
#ifndef SETUP_CODE_DEFAULT_ON
#define SETUP_CODE_DEFAULT_ON 1   // sys.ap_lock out of the box
#endif
#ifndef SETUP_CODE_WEBPASS_WINS
#define SETUP_CODE_WEBPASS_WINS 1   // a web password of 8+ is the key, no code
#endif
#ifndef SETUP_CODE_LCD
#define SETUP_CODE_LCD 0   // the LCD 2004 counts as a screen
#endif
#ifndef SETUP_CODE_STAY_LOCKED
#define SETUP_CODE_STAY_LOCKED 1   // screen lost mid session, 0 = open the AP again
#endif
#ifndef SETUP_CODE_TAP_HIDES
#define SETUP_CODE_TAP_HIDES 1   // the first tap hides the code on screen for the rest of the hotspot
#endif
#ifndef SETUP_CODE_MODE2
#define SETUP_CODE_MODE2 0   // wifi.mode 2 gets the code too
#endif

namespace corium {
namespace SetupCode {
  constexpr uint8_t LEN = SETUP_CODE_LEN;
  constexpr uint8_t LEN_MAX = 10;    // what the screens lay out
  static_assert(LEN >= 8 && LEN <= LEN_MAX, "wpa2 needs 8, the screens take 10");
  constexpr uint8_t PREF_MAX = 32;   // the pref takes any build's length
  constexpr uint8_t ALPHA_N = 26;
  extern const char ALPHABET[];      // PROGMEM, no look-alikes
  extern const char K_CODE[];        // wifi.ap_code
  extern const char K_LOCK[];        // sys.ap_lock

  bool valid(const char* s);         // LEN chars of the alphabet, nothing else
  bool make(char* out, uint32_t (*rnd)());   // out[LEN + 1]. false = no usable source
  const char* arm(const char* host, bool portal);   // key to lock the AP with, nullptr = as today
  const char* shown();               // the code while its AP is up, else nullptr
  bool lost();                       // armed and the screen stopped answering
  void hide();                       // off the screen till next arm(), AP stays locked
  void release();                    // the AP session is over
}
}  // namespace corium

// the two rows, here so a test runs the real Prefs. No regex or min length:
// a stored value failing one would freeze the wifi group
#define SETUP_CODE_ROW \
  {corium::SetupCode::K_CODE, nullptr, nullptr, "", nullptr, 0, 0, corium::SetupCode::PREF_MAX, \
   corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_SENSITIVE}
#define SETUP_LOCK_ROW(label, help) \
  {corium::SetupCode::K_LOCK, label, help, STR(SETUP_CODE_DEFAULT_ON), nullptr, 0, 1, 0, corium::P_BOOL, 0}

#endif
#endif
