/*
  GeigerInput/Gmc.cpp - a GQ GMC counter asked for its CPM, read only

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
#ifdef EG_SERIAL_GMC

#include "Gmc.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Util/StringUtil.h"

// the only two commands there are: no code formats another
static const char CMD_VER[] PROGMEM = "<GETVER>>";
static const char CMD_CPM[] PROGMEM = "<GETCPM>>";

void GmcLink::begin(uint32_t baud, int rx, int tx, uint32_t now) {
  _baud = baud;
  _rx = rx;
  _tx = tx;
  _state = S_CLOSED;
  _at = now;
}

void GmcLink::ask(GeigerPort<64>& port, const char* cmd, uint32_t now) {
  char out[12];
  flashToRam(cmd, out, sizeof(out));
  while (port.available()) port.read();   // stray bytes are not the answer
  if (port.write((const uint8_t*)out, strlen(out)) == 0) {
    fault(port, PSTR("write"), now);
    return;
  }
  _state = cmd == CMD_VER ? S_VER : S_CPM;
  _n = 0;
  _got = false;
  _t0 = now;
}

void GmcLink::fault(GeigerPort<64>& port, const char* why, uint32_t now) {
  corium::Log::console(PSTR("GeigerGmc: bad read (%s), again in %d s"), why, GMC_RETRY_MS / 1000);
  port.end();
  _width = 0;
  _state = S_CLOSED;
  _at = now + GMC_RETRY_MS;
}

void GmcLink::loop(GeigerPort<64>& port, uint32_t now) {
  if (_state == S_CLOSED) {
    if (!corium::reached(now, _at)) return;
    if (!port.begin(_baud, _rx, _tx)) {
      fault(port, PSTR("port"), now);
      return;
    }
    ask(port, CMD_VER, now);
    return;
  }
  if (_state == S_IDLE) {
    if (corium::reached(now, _at)) ask(port, CMD_CPM, now);
    return;
  }
  while (port.available()) {
    int c = port.read();
    if (c < 0) break;
    if (_n < sizeof(_buf)) _buf[_n] = (uint8_t)c;
    if (_n < 255) _n++;
    _got = true;
    _last = now;
  }
  bool quiet = _got && now - _last >= GMC_QUIET_MS;
  if (!quiet && now - _t0 < GMC_REPLY_MS) return;
  if (!_got) {
    fault(port, PSTR("timeout"), now);
    return;
  }
  if (_state == S_VER) {
    _width = Gmc::ver_width(_buf, _n);
    if (!_width) {
      fault(port, PSTR("version"), now);
      return;
    }
    corium::Log::console(PSTR("GeigerGmc: %.*s, cpm %d bytes"), _n, (const char*)_buf, _width);
    ask(port, CMD_CPM, now);
    return;
  }
  uint32_t v = 0;
  Gmc::Read r = Gmc::cpm_of(_buf, _n, _width, &v);
  if (r != Gmc::R_OK) {
    fault(port, r == Gmc::R_SHORT ? PSTR("short") : r == Gmc::R_LONG ? PSTR("long") : PSTR("range"), now);
    return;
  }
  _cpm = v;
  _new = true;
  _good.mark(now);
  _state = S_IDLE;
  _at = now + GMC_POLL_MS;
}

#endif
