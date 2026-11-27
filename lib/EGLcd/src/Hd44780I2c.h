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
    static constexpr uint8_t INIT_STEPS = 9;   // 5 ms apart

    void begin(Bus bus) { _bus = bus; }
    // A resync keeps the text, so no display off and no clear
    bool init(uint8_t step, bool resync);
    bool backlight(bool on);
    // A command, then up to RUN data bytes
    bool run(uint8_t cmd, const uint8_t* data, uint8_t n);

  private:
    uint8_t put(uint8_t* out, uint8_t v, uint8_t rs);
    Bus _bus = nullptr;
    uint8_t _bl = 0;
};

#endif
