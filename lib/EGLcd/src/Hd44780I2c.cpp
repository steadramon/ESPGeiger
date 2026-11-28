/*
  Hd44780I2c.cpp - HD44780 behind a PCF8574 backpack, 4 bit, write only.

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
#include "Hd44780I2c.h"
#include <Arduino.h>

static const uint8_t RS = 1;
static const uint8_t EN = 4;
static const uint8_t BL = 8;

// 3 nibbles then 4 bit, function set, display off, clear, entry mode, display on
static const uint8_t INIT[] PROGMEM = { 0x30, 0x30, 0x30, 0x20, 0x28, 0x08, 0x01, 0x06, 0x0C };
static const uint8_t NIBBLES = 4;

// EN high then low latches a nibble
uint8_t Hd44780I2c::put(uint8_t* out, uint8_t v, uint8_t rs) {
  uint8_t b = rs | _bl;
  uint8_t hi = v & 0xF0;
  uint8_t lo = (uint8_t)(v << 4);
  out[0] = hi | b | EN;
  out[1] = hi | b;
  out[2] = lo | b | EN;
  out[3] = lo | b;
  return 4;
}

bool Hd44780I2c::init(uint8_t step, uint16_t skip) {
  if (!_bus || step >= INIT_STEPS) return false;
  if ((skip >> step) & 1) return true;
  uint8_t v = pgm_read_byte(INIT + step);
  uint8_t o[4];
  uint8_t n = 4;
  if (step < NIBBLES) {   // the high nibble alone
    o[0] = v | _bl | EN;
    o[1] = v | _bl;
    n = 2;
  } else {
    put(o, v, 0);
  }
  return _bus(o, n);
}

// The backlight bit rides on every byte, so the command carries it
bool Hd44780I2c::power(bool on) {
  _bl = on ? BL : 0;
  uint8_t o[4];
  put(o, on ? 0x0C : 0x08, 0);
  return _bus && _bus(o, 4);
}

bool Hd44780I2c::run(uint8_t cmd, const uint8_t* data, uint8_t n) {
  if (!_bus || n > RUN) return false;
  uint8_t o[4 * (RUN + 1)];
  uint8_t len = put(o, cmd, 0);
  for (uint8_t i = 0; i < n; i++) len += put(o + len, data[i], RS);
  return _bus(o, len);
}
