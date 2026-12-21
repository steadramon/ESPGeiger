/*
  GeigerInput/Gmc.h - a GQ GMC counter asked for its CPM, read only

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

// GETVER once per connect, then GETCPS every second (counts in the last second)
// no GETCPS answer yet: GMC_CPS_TRIES bad in a row, then GETCPM till the next connect
// one command at a time. Bad read closes the port, retry after GMC_RETRY_MS

#ifndef GEIGER_GMC_H
#define GEIGER_GMC_H

#include <stdint.h>
#include "GeigerInput/Type/SerialPort.h"
#include "Corium/System/FastMillis.h"
#include "GmcParse.h"

#ifdef CORIUM_LINUX

#ifdef EG_SERIAL_NMI
#error "the GMC input asks the unit: it needs a port that sends"
#endif

// GETCPS every second
#define GMC_CPS_MS 1000
// bad GETCPS tries in a row, then GETCPM
#define GMC_CPS_TRIES 3
// GQM polls every 30 s (a 500+ counts a sliding minute)
#ifndef GMC_POLL_MS
#define GMC_POLL_MS 30000
#endif
// polls in a connect that found bytes nobody asked for: the unit sends by itself
#define GMC_STRAY_POLLS 3
// a bad read: close, then again after this
#define GMC_RETRY_MS 5000
// first byte within this, a whole reply within it (a late one is fine)
#define GMC_REPLY_MS 1000
// reply over when the line is quiet this long (so a byte too many is seen)
#define GMC_QUIET_MS 100
// no good read this long: value 0, not healthy. cps 10 s (as GEIGERSERIAL_QUIET_MS), cpm two polls
#define GMC_HOLD_CPS_MS 10000
#define GMC_HOLD_CPM_MS (2 * GMC_POLL_MS)

class GmcLink {
  public:
    void begin(uint32_t baud, int rx, int tx, uint32_t now);
    void loop(GeigerPort<64>& port, uint32_t now);
    // a GMC answered, until the next fault
    bool found() const { return _width != 0; }
    // bad reads since begin()
    uint8_t fails() const { return _fails; }
    // a read came since the last call
    bool fresh_read() { bool r = _new; _new = false; return r; }
    // the last good value was a cps (counts in a second), else a cpm
    bool per_second() const { return _per_sec; }
    // last good value, 0 when not held any more
    uint32_t value(uint32_t now) { return ok(now) ? _val : 0; }
    bool ok(uint32_t now) { return _good.fresh(now, _per_sec ? GMC_HOLD_CPS_MS : GMC_HOLD_CPM_MS); }
    // next poll or open; in a reply, quiet after the last byte or the timeout
    uint32_t wake(uint32_t) const {
      if (_state == S_IDLE || _state == S_CLOSED) return _at;
      uint32_t at = _t0 + GMC_REPLY_MS;
      if (_got && (int32_t)(_last + GMC_QUIET_MS - at) < 0) at = _last + GMC_QUIET_MS;
      return at;
    }
  private:
    enum : uint8_t { S_CLOSED, S_IDLE, S_VER, S_CPS, S_CPM };
    void ask(GeigerPort<64>& port, const char* cmd, uint32_t now);
    void fault(GeigerPort<64>& port, const char* why, uint32_t now);
    void streaming();
    void open(GeigerPort<64>& port, uint32_t now);
    void take(GeigerPort<64>& port, uint32_t now);
    void ver(GeigerPort<64>& port, uint32_t now);
    void count(GeigerPort<64>& port, uint32_t now);
    uint8_t  _state = S_CLOSED;
    uint8_t  _width = 0;      // 0 until GETVER
    uint8_t  _n = 0;          // bytes of the reply, saturates
    bool     _got = false;
    bool     _new = false;
    bool     _per_sec = true;     // the last good value is a cps
    bool     _cpm_mode = false;   // GETCPM instead of GETCPS, until the next connect
    uint8_t  _fails = 0;          // bad reads since begin(), saturates
    uint8_t  _bad = 0;            // bad GETCPS tries in a row
    uint8_t  _stray = 0;          // polls this connect that found bytes nobody asked for
    bool     _said = false;       // streaming said
    bool     _out = false;        // bad read said, until a good count
    uint8_t  _cand = 0;           // last count reply length, for width_take
    bool     _lock = false;       // two same lengths in a row: width stays
    int      _rx = -1, _tx = -1;
    uint32_t _baud = 0;
    uint32_t _at = 0;         // next open or next poll
    uint32_t _t0 = 0;         // asked
    uint32_t _last = 0;       // last byte
    uint32_t _val = 0;
    corium::Stamp _good;
    uint8_t  _buf[Gmc::VER_MAX];
};

#endif
#endif
