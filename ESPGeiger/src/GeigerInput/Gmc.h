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

// The serial type that asks: <GETVER>> once per connect, <GETCPM>> every poll. Nothing else is ever sent.
// A bad read closes the port and starts over after GMC_RETRY_MS. Driven from the input's loop, no waits.
// Compiled with the GMC serial type only (EG_SERIAL_GMC)

#ifndef GEIGER_GMC_H
#define GEIGER_GMC_H

#include <stdint.h>
#include "GeigerInput/Type/SerialPort.h"
#include "Corium/System/FastMillis.h"
#include "GmcParse.h"

#ifdef EG_SERIAL_GMC

#ifdef EG_SERIAL_NMI
#error "EG_SERIAL_GMC asks the unit: it needs a port that sends"
#endif

// GQM polls every 30 s (a 500+ counts a sliding minute)
#ifndef GMC_POLL_MS
#define GMC_POLL_MS 30000
#endif
// a bad read: close, then again after this
#define GMC_RETRY_MS 5000
// first byte within this, a whole reply within it (a late one is fine)
#define GMC_REPLY_MS 1000
// reply over when the line is quiet this long (so a byte too many is seen)
#define GMC_QUIET_MS 100
// no good read this long: the last cpm is not shown any more
#define GMC_STALE_MS 90000

class GmcLink {
  public:
    void begin(uint32_t baud, int rx, int tx, uint32_t now);
    void loop(GeigerPort<64>& port, uint32_t now);
    // a read came since the last call
    bool fresh_read() { bool r = _new; _new = false; return r; }
    // last good cpm, 0 when stale
    uint32_t cpm(uint32_t now) { return _good.fresh(now, GMC_STALE_MS) ? _cpm : 0; }
    bool ok(uint32_t now) { return _good.fresh(now, GMC_STALE_MS); }
    // when loop() next has something to do: the next poll or open, else the next ms
    uint32_t wake(uint32_t now) const { return _state == S_IDLE || _state == S_CLOSED ? _at : now + 1; }
  private:
    enum : uint8_t { S_CLOSED, S_IDLE, S_VER, S_CPM };
    void ask(GeigerPort<64>& port, const char* cmd, uint32_t now);
    void fault(GeigerPort<64>& port, const char* why, uint32_t now);
    uint8_t  _state = S_CLOSED;
    uint8_t  _width = 0;      // 0 until GETVER
    uint8_t  _n = 0;          // bytes of the reply, saturates
    bool     _got = false;
    bool     _new = false;
    int      _rx = -1, _tx = -1;
    uint32_t _baud = 0;
    uint32_t _at = 0;         // next open or next poll
    uint32_t _t0 = 0;         // asked
    uint32_t _last = 0;       // last byte
    uint32_t _cpm = 0;
    corium::Stamp _good;
    uint8_t  _buf[Gmc::VER_MAX];
};

#endif
#endif
