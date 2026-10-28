/*
  SoftwareSerial.h - the geiger's UART on a tty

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
#ifndef CORIUM_LINUX_SOFTWARESERIAL_H
#define CORIUM_LINUX_SOFTWARESERIAL_H
#include <stdint.h>
#include <stddef.h>

// LinuxMain.cpp: the one port, from --geiger-tty
int lx_gser_available();
int lx_gser_read();
void lx_gser_out(uint8_t c);
void lx_gser_enable(bool on);
bool lx_gser_begin(uint32_t baud, int config);
void lx_gser_end();

// numbered as the real library
enum Parity : uint8_t { PARITY_NONE = 000, PARITY_EVEN = 020, PARITY_ODD = 030, PARITY_MARK = 040, PARITY_SPACE = 070 };
enum Config {
  SWSERIAL_5N1 = PARITY_NONE, SWSERIAL_6N1, SWSERIAL_7N1, SWSERIAL_8N1,
  SWSERIAL_5E1 = PARITY_EVEN, SWSERIAL_6E1, SWSERIAL_7E1, SWSERIAL_8E1,
  SWSERIAL_5O1 = PARITY_ODD, SWSERIAL_6O1, SWSERIAL_7O1, SWSERIAL_8O1,
  SWSERIAL_5M1 = PARITY_MARK, SWSERIAL_6M1, SWSERIAL_7M1, SWSERIAL_8M1,
  SWSERIAL_5S1 = PARITY_SPACE, SWSERIAL_6S1, SWSERIAL_7S1, SWSERIAL_8S1,
  SWSERIAL_5N2 = 0200 | PARITY_NONE, SWSERIAL_6N2, SWSERIAL_7N2, SWSERIAL_8N2,
  SWSERIAL_5E2 = 0200 | PARITY_EVEN, SWSERIAL_6E2, SWSERIAL_7E2, SWSERIAL_8E2,
  SWSERIAL_5O2 = 0200 | PARITY_ODD, SWSERIAL_6O2, SWSERIAL_7O2, SWSERIAL_8O2,
  SWSERIAL_5M2 = 0200 | PARITY_MARK, SWSERIAL_6M2, SWSERIAL_7M2, SWSERIAL_8M2,
  SWSERIAL_5S2 = 0200 | PARITY_SPACE, SWSERIAL_6S2, SWSERIAL_7S2, SWSERIAL_8S2,
};

namespace EspSoftwareSerial {
class UART {
public:
  // false: no tty, or baud or framing refused; pins ignored
  void begin(uint32_t baud, int config = SWSERIAL_8N1, int8_t = -1, int8_t = -1, bool = false, int = 64, int = 0) {
    _ok = lx_gser_begin(baud, config);
  }
  explicit operator bool() const { return _ok; }   // the core's `if (port)`
  void end() { lx_gser_end(); }
  void enableRx(bool on) { lx_gser_enable(on); }
  int available() { return lx_gser_available(); }
  int read() { return lx_gser_read(); }
  size_t write(const uint8_t* b, size_t n) { for (size_t i = 0; i < n; i++) lx_gser_out(b[i]); return n; }
  size_t write(uint8_t c) { lx_gser_out(c); return 1; }
  bool overflow() { return false; }
private:
  bool _ok = true;
};
}

#endif
