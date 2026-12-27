/*
  Lcd2004.h - 20x4 HD44780 on a PCF8574 backpack, display backend.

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
#ifndef EG_LCD2004_H
#define EG_LCD2004_H
#ifdef SSD1306_DISPLAY
#include "Display/DisplayType.h"
#if DISP_HAS(DISP_LCD)
#include <stdint.h>
#include "Corium/Platform/Flash.h"
#include "Corium/System/FastMillis.h"
#include <Hd44780I2c.h>
#include "Display/DisplayBackend.h"

class Lcd2004 : public DisplayBackend {
  public:
    void start() override;
    void loop(unsigned long now) override;
    void button(unsigned long, int8_t) override;
    void fx(unsigned long now) override;
    bool screen(const uint8_t*& buf, uint16_t& w, uint16_t& h) override;
    void reload() override;
    bool present() override { return _present; }
    bool takes(uint8_t type) override { return type == DISP_LCD; }
    void setup_wifi(const char* host, bool pass = false) override;
    void safe_mode() override;
#ifdef APP_SETUP_CODE
    bool setup_code(corium::AppHooks::SetupScreen op, const char* host, const char* code) override;
#endif
    void resync(uint16_t skip = Hd44780I2c::NO_CLEAR);

    static constexpr uint8_t COLS = 20;
    static constexpr uint8_t ROWS = 4;
    static constexpr uint8_t TEXT = COLS * ROWS;
    static constexpr uint8_t CGRAM = 64;   // 8 glyphs of 8 rows

  private:
    void second();
    void shot_second();
    void events(uint16_t ev);
    void render();
    void game_new();
    void game_loop();
    void game_step();
    void game_move();
    void game_pellet();
    void game_draw();
    void top(float shown);
    void bar(float shown, float m15);
    void env(float t, float h, float p);
    uint8_t at(uint8_t row, uint8_t col, PGM_P fmt, ...);
    uint8_t glyphs();
    uint8_t flush();
    uint8_t work();
    bool show_now(PGM_P l0, PGM_P l1 = nullptr, const char* l2 = nullptr);
    bool push();
    void blank();

    Hd44780I2c _lcd;
    uint8_t* _mem = nullptr;   // the text it holds, then the frame
    corium::Stamp _sent;
    uint8_t _pos = 0;
    uint8_t _cg = 0;
    uint8_t _step = 0;
    uint8_t _age = 0;
    uint8_t _shot_age = 0;
    uint8_t _bright = 0;
    uint16_t _skip = 0;   // init steps a resync leaves out
    static constexpr uint8_t UNKNOWN = 2;
    uint8_t _pw = UNKNOWN;   // display and backlight as told: 0 off, 1 on
    bool _present = false;
    bool _redraw = false;
    bool _fx = false;
    bool _cg_fx = false;   // whose glyphs the lcd has
    static constexpr uint8_t PATH = 3 * COLS;   // rows 1-3, right left right
    struct Game {
      corium::Stamp frame;
      uint32_t blip;
      uint32_t score;
      float gain;    // part of a cell
      uint8_t big[(PATH + 7) / 8];
      uint8_t pos;   // along the path
      uint8_t lead;  // cells to the first ghost
      uint8_t scare;
      uint8_t over;
      bool shut;
    } _g = {};
};

extern Lcd2004 lcd2004;

#endif
#endif
#endif
