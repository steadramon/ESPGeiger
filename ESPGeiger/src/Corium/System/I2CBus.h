/*
  I2CBus.h - one Wire.begin, shared by the modules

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
#ifndef CORIUM_I2CBUS_H
#define CORIUM_I2CBUS_H

#include <stdint.h>
#include "App/AppConfig.h"
#include "Corium/System/Retry.h"
#include "Corium/Util/Attr.h"

// i2c.sda/scl defaults, the app's if it sets them, else per chip
#ifndef I2C_DEFAULT_SDA
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2)
  #define I2C_DEFAULT_SDA 8
  #define I2C_DEFAULT_SCL 9
#elif defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6)
  #define I2C_DEFAULT_SDA 6
  #define I2C_DEFAULT_SCL 7
#elif defined(ESP32)
  #define I2C_DEFAULT_SDA 21
  #define I2C_DEFAULT_SCL 22
#else
  #define I2C_DEFAULT_SDA 4
  #define I2C_DEFAULT_SCL 5
#endif
#endif

// 8266 wait per bit on a held SCL. The core's 150 ms stalls a dead bus for seconds
#ifndef CORIUM_I2C_STRETCH_US
#define CORIUM_I2C_STRETCH_US 2000
#endif

namespace corium {
namespace I2CBus {
  void pins(uint8_t sda, uint8_t scl);   // Called by whoever owns the pin prefs, no effect once the bus is up
  CORIUM_NODISCARD bool begin();   // The first user starts it, a remap later would freeze the others
  // After begin(). One transfer at that clock, false = it didn't ack
  CORIUM_NODISCARD bool write(uint8_t addr, const uint8_t* bytes, uint8_t n, uint32_t clock_hz);
  CORIUM_NODISCARD bool probe(uint8_t addr);   // an address and no data

  // After 3 bad transfers in a row nothing goes out, apart from one try a minute
  struct Gate {
    enum Edge : uint8_t { SAME, LOST, BACK };
    static constexpr uint8_t FAILS = 3;
    static constexpr uint32_t RETRY_MS = 60000;
    Retry retry;
    bool lost() const { return retry.fails >= FAILS; }
    bool skip(uint32_t now) const { return lost() && !retry.due(now); }   // true = don't send, now is fastMillis()
    Edge result(bool ok, uint32_t now);   // LOST on the 3rd bad one, BACK on a good one after
  };
}
}  // namespace corium

#endif
