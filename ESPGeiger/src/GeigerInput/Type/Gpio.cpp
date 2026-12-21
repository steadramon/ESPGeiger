/*
  GeigerInput/Type/Gpio.cpp - Class for a gpiochip line counter, Linux only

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
#include "Gpio.h"
#include "Corium/System/FastMillis.h"

#if GEIGER_IS_GPIO(GEIGER_TYPE)

#include "Corium/Logger/Logger.h"
#include "Counter/Counter.h"
#ifdef CORIUM_LINUX_STATION
#include "Counter/Tube.h"
#include "Corium/Prefs/Prefs.h"
#include "GeigerPrefs/GeigerKeys.h"
#endif

void lx_watch(int fd);   // wakes the loop, LinuxMain.cpp

// line may be held, or the user not in the gpio group yet
static const uint32_t GPIO_RETRY_MS = 10000;
// edges per pass, the rest next time
static const size_t GPIO_BATCH = 64;

GeigerGpio::GeigerGpio() {
}

bool GeigerGpio::open() {
  const LinuxGpioCfg& c = lx_gpio_cfg();
  std::string why;
  if (!_gpio.open(c.chip, (unsigned)_rx_pin, c.edge, c.bias, &why)) {
    if (!_told) corium::Log::console(PSTR("GeigerGpio: %s"), why.c_str());
    _told = true;
    return false;
  }
  _told = false;
  corium::Log::console(PSTR("GeigerGpio: %s line %d, %s edges"), _gpio.chipName(), _rx_pin,
                       c.edge == LinuxGpio::FALL ? PSTR("falling") : c.edge == LinuxGpio::RISE ? PSTR("rising") : PSTR("both"));
  lx_watch(_gpio.fd());
  return true;
}

void GeigerGpio::begin() {
  GeigerInput::begin();
#ifdef CORIUM_LINUX_STATION
  if (corium::Prefs::getString("counter", EG_K_GEIGER_MODEL)[0] == '\0') Tube::set_model(GEIGER_GPIO_MODEL);
#endif
  if (_rx_pin < 0) {
    corium::Log::console(PSTR("GeigerGpio: no line, set the GPIO line in Settings or start with --geiger-gpio LINE"));
    _told = true;
  } else {
    open();
  }
  _retry_ms = corium::fastMillis() + GPIO_RETRY_MS;
  _polls = true;
  _poll_at = corium::fastMillis() + 50;
}

void GeigerGpio::loop() {
  const uint32_t now = corium::fastMillis();
  _poll_at = now + 50;   // fd wakes the loop, this bounds the wait
  if (!_gpio.isOpen()) {
    if (_rx_pin >= 0 && corium::reached(now, _retry_ms)) {
      _retry_ms = now + GPIO_RETRY_MS;
      open();
    }
    return;
  }
  LinuxGpio::Event ev[GPIO_BATCH];
  size_t n = _gpio.read(ev, GPIO_BATCH);
  if (!n) return;
  // each edge at its own time, micros() less the kernel stamp's age
  const uint64_t now_ns = LinuxGpio::nowNs();
  const uint32_t now_us = (uint32_t)micros();
  noInterrupts();
  for (size_t i = 0; i < n; i++) {
    const uint64_t age = now_ns > ev[i].ns ? now_ns - ev[i].ns : 0;
    countAt(now_us - (uint32_t)(age / 1000));
  }
  interrupts();
  _second += (uint32_t)n;
  if (n == GPIO_BATCH) post();   // there may be more waiting
}

void GeigerGpio::secondTicker() {
  const uint32_t lost = _gpio.lost();
  if (lost != _lost_seen) {
    corium::Log::console(PSTR("GeigerGpio: the kernel dropped %u edges"), (unsigned)(lost - _lost_seen));
    _lost_seen = lost;
  }
  // a floating line: a second over this is junk, ~600x any real tube
  const bool storm = _second > STORM_COUNTS;
  if (storm && !_stormy) corium::Log::console(PSTR("GeigerGpio: %u edges a second, check the wiring"), (unsigned)_second);
  _stormy = storm;
  _second = 0;
}

#endif
