/*
  GeigerInput/GmcTrial.h - the Linux station asks the one counter port udev tagged, once, if a GMC answers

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

// Once only: no input, never tried, one port in LX_PORT_DIR. Mark first, then <GETVER>> at each LX_TRIAL_BAUDS
// Only a GMC's version string picks Serial. Nothing else is sent

#ifndef GEIGER_GMCTRIAL_H
#define GEIGER_GMCTRIAL_H

#ifdef CORIUM_LINUX_STATION
#include <stdint.h>
#include <stddef.h>

// udev's symlinks, one per counter adapter, and the stable names of all serial ports
#ifndef LX_PORT_DIR
#define LX_PORT_DIR "/dev/espgeiger"
#endif
#ifndef LX_BYID_DIR
#define LX_BYID_DIR "/dev/serial/by-id"
#endif

// the bauds tried, in order; the first is the GMC type's own
static const uint32_t LX_TRIAL_BAUDS[] = {115200, 57600};

// the names in dir (not . .. or dotted); the first as dir/name in path ("" when it does not fit)
size_t lx_ports(const char* dir, char* path, size_t cap);
// the name in dir that is the same device as port, as dir/name; false: none
bool lx_byid(const char* dir, const char* port, char* out, size_t cap);

// so a test can stand in for the line and prefs
struct TrialOps {
  bool (*mark)();                                   // probed = 1 is kept
  void (*open)(const char* path, uint32_t baud, uint32_t now);
  int  (*poll)(uint32_t now);                       // 1 a whole GETVER reply, 0 waiting, -1 this try failed, -2 held by another program
  void (*close)();                                  // the port closed, the line as it was
  bool (*found)(const char* path, uint32_t baud);   // rows kept: false = not kept, no restart
};

class GmcTrial {
  public:
    enum State : uint8_t { IDLE, RUN, DONE };
    void start(const TrialOps& ops, const char* path, uint32_t now);
    void loop(uint32_t now);
    State state() const { return _st; }
    bool restart() const { return _restart; }   // GMC found, rows kept
  private:
    void next(uint32_t now);
    const TrialOps* _ops = nullptr;
    const char* _path = nullptr;
    State _st = IDLE;
    uint8_t _at = 0;
    bool _restart = false;
};

// GeigerPrefs.cpp: the one port, nullptr = no trial this boot; the rows a found unit writes
const char* lx_trial_port();
const char* lx_port_note();   // why Serial has no port, "" = it has one
void lx_input_text(char* buf, size_t cap);   // the Input row of /info
bool lx_trial_mark();
bool lx_trial_found(const char* path, uint32_t baud);

#endif
#endif
