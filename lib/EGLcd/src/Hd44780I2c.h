/*
  Hd44780I2c.h - HD44780 behind a PCF8574 backpack, 4 bit, write only.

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
#ifndef EG_HD44780I2C_H
#define EG_HD44780I2C_H
#include <stdint.h>

// P0 RS, P1 RW (low), P2 EN, P3 backlight, P4-P7 D4-D7. No waits in here
class Hd44780I2c {
  public:
    // One i2c transfer, false = it didn't go
    typedef bool (*Bus)(const uint8_t* bytes, uint8_t n);

    static constexpr uint8_t RUN = 5;          // chars in a run
    static constexpr uint8_t INIT_STEPS = 9;   // 6 ms apart
    // Steps to skip: a resync keeps the text, so no display off and no clear
    static constexpr uint16_t NO_CLEAR = (1 << 5) | (1 << 6);
    // The reset nibbles take it through 1 line mode, a refresh in sync leaves them out
    static constexpr uint16_t NO_RESET = 0x0F;

    void begin(Bus bus) { _bus = bus; }
    bool init(uint8_t step, uint16_t skip);
    bool power(bool on);   // display and backlight
    // A command, then up to RUN data bytes
    bool run(uint8_t cmd, const uint8_t* data, uint8_t n);

  private:
    uint8_t put(uint8_t* out, uint8_t v, uint8_t rs);
    Bus _bus = nullptr;
    uint8_t _bl = 0;
};

#endif
