/*
  GeigerInput/Type/Gpio.h - Class for a gpiochip line counter, Linux only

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
#ifndef GEIGERINPUTGPIO_H
#define GEIGERINPUTGPIO_H

#include <stdint.h>
#include "Corium/Platform/Flash.h"

// before GeigerInput.h
#ifndef GEIGER_MODEL
#define GEIGER_MODEL "genpulse"
#endif
#ifndef GEIGER_TXPIN
#define GEIGER_TXPIN -1
#endif
// the station's model while the row is blank
#ifndef GEIGER_GPIO_MODEL
#define GEIGER_GPIO_MODEL "genpulse"
#endif

#include "GeigerInput/GeigerInput.h"
#include "Corium/Platform/linux/LinuxGpio.h"

// gpiochip line (Pi header etc). Kernel stamps each edge, loop counts at that time
class GeigerGpio final : public GeigerInput
{
  public:
    GeigerGpio();
    void begin() override;
    void loop() override;
    void secondTicker() override;
    bool isHealthy() const override { return _gpio.isOpen(); }
  private:
    bool open();
    LinuxGpio _gpio;
    uint32_t _retry_ms = 0;      // fastMillis(), next try at the line while it is not open
    uint32_t _lost_seen = 0;
    uint32_t _second = 0;        // edges this second
    bool _told = false;          // the failure to open is said once
};
#endif
