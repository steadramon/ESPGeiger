/*
  LinuxGpio.h - one GPIO line as an edge source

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
#ifndef CORIUM_LINUX_GPIO_H
#define CORIUM_LINUX_GPIO_H
#include <stddef.h>
#include <stdint.h>
#include <string>

// gpiochip uAPI v2 (Linux 5.10 on), kernel stamps each edge (CLOCK_MONOTONIC, ns)
// pollable fd; kernel drops show as seqno gaps; open() fails off Linux
class LinuxGpio {
  public:
    enum Edge { FALL, RISE, BOTH };
    enum Bias { AS_IS, UP, DOWN };
    struct Event {
      uint64_t ns;    // CLOCK_MONOTONIC
      bool rising;
    };

    LinuxGpio() {}
    LinuxGpio(const LinuxGpio&) = delete;
    LinuxGpio& operator=(const LinuxGpio&) = delete;
    ~LinuxGpio() { close(); }

    // chip: "" = Pi's own (rp1, bcm, first), "4" or "gpiochip4", /dev path, label or part of one
    // buffer: kernel's event room per line
    [[nodiscard]] bool open(const char* chip, unsigned line, Edge edge, Bias bias, std::string* why, unsigned buffer = 1024);
    // an output, low at first
    [[nodiscard]] bool openOut(const char* chip, unsigned line, std::string* why);
    bool set(bool high);   // false: the kernel refused
    void close();
    bool isOpen() const { return _fd >= 0; }
    int fd() const { return _fd; }

    // events waiting, oldest first, at most max; never blocks, 0 = none
    size_t read(Event* out, size_t max);
    // dropped by the kernel since open
    uint32_t lost() const { return _lost; }
    const char* chipName() const { return _chip.c_str(); }   // "gpiochip4 (pinctrl-rp1)"

    static uint64_t nowNs();   // same clock as the events

  private:
    bool request(const char* chip, unsigned line, uint64_t flags, unsigned buffer, std::string* why);
    int _fd = -1;
    uint32_t _lost = 0;
    uint32_t _seq = 0;
    std::string _chip;
};

// options from LinuxMain.cpp: --geiger-gpio LINE, --gpio-chip SPEC, --gpio-edge fall|rise|both, --gpio-pull up|down|none
// fill the Settings rows while no line is set, then the rows rule (GeigerPrefs.cpp)
struct LinuxGpioCfg {
  char chip[48] = "";
  int line = -1;                            // -1: not asked for
  LinuxGpio::Edge edge = LinuxGpio::FALL;   // like the chips: a tube's pulse falls
  LinuxGpio::Bias bias = LinuxGpio::AS_IS;
};
LinuxGpioCfg& lx_gpio_cfg();

#endif
