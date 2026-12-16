/*
  DisplayBackend.h - What the Display layer asks of the panel it chose.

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
#ifndef EG_DISPLAYBACKEND_H
#define EG_DISPLAYBACKEND_H
#include <stdint.h>
#include "Corium/System/AppHooks.h"

// One backend per panel family
class DisplayBackend {
  public:
    virtual void start() = 0;
    // Display's loop, runs when the backend asked for it with every() or dueAt() on display
    virtual void loop(unsigned long now) { (void)now; }
    virtual void button(unsigned long now, int8_t dir) = 0;
    virtual void fx(unsigned long now) { button(now, 1); }
    // Page-major buffer, h 0 means a round display, false if there's none
    virtual bool screen(const uint8_t*& buf, uint16_t& w, uint16_t& h) = 0;
    virtual void reload() {}
    virtual bool present() { return true; }
    virtual void splash() {}                     // draws the startup page
    virtual uint32_t splash_left() { return 0; }   // ms it still has
    virtual bool takes(uint8_t type) = 0;   // display.type it draws
    virtual void unchosen() {}              // another backend was picked

    virtual void setup_wifi(const char* host, bool pass = false) { (void)host; (void)pass; }   // pass: it needs the web password
    virtual void safe_mode() {}   // starts the panel too
#ifdef APP_SETUP_CODE
    // the setup code screen, ops as AppHooks::setupCode. false = no
    virtual bool setup_code(corium::AppHooks::SetupScreen op, const char* host, const char* code) {
      (void)op; (void)host; (void)code;
      return false;
    }
#endif
#ifdef GEIGER_PUSHBUTTON
    virtual void offline() {}
    virtual void wipe(int seconds) { (void)seconds; }   // to armed, minus = to cancel, 0 = resetting
    virtual void screen_mode(unsigned long now, bool auto_off) { (void)now; (void)auto_off; }
#endif
};

#endif
