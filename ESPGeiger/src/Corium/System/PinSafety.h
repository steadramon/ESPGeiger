/*
  PinSafety.h - GPIO safety check + in-use registry.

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

#ifndef CORIUM_PINSAFETY_H
#define CORIUM_PINSAFETY_H

#include <Arduino.h>
#include "App/AppConfig.h"

// Max input pin
#ifndef MAX_GPIO_PIN
  #if defined(CONFIG_IDF_TARGET_ESP32S3)
    #define MAX_GPIO_PIN 48
  #elif defined(CONFIG_IDF_TARGET_ESP32S2)
    #define MAX_GPIO_PIN 46
  #elif defined(CONFIG_IDF_TARGET_ESP32C6)
    #define MAX_GPIO_PIN 30
  #elif defined(CONFIG_IDF_TARGET_ESP32C3)
    #define MAX_GPIO_PIN 21
  #elif defined(ESP32)
    #define MAX_GPIO_PIN 39
  #elif defined(ESP8266)
    #define MAX_GPIO_PIN 16
  #elif defined(CORIUM_LINUX)
    #define MAX_GPIO_PIN 1023   // a line of any gpiochip: a Pi's has 54, an expander more
  #else
    #define MAX_GPIO_PIN 39
  #endif
#endif

#ifndef CORIUM_PINSAFETY_MAX_CLAIMS
#define CORIUM_PINSAFETY_MAX_CLAIMS 16
#endif

namespace corium {
namespace PinSafety {

extern const char I2C[];   // Owner name for the shared bus
extern const char OUT_OF_RANGE[];

// nullptr = ok, else why or the other owner (PROGMEM)
const char* claim(int pin, const char* owner);
const char* claimOutput(int pin, const char* owner);
const char* claimInput(int pin, const char* owner);
const char* claimButton(int pin, const char* owner);   // input without the strap note

enum Use : uint8_t { USE_OUT, USE_IN, USE_BUTTON };

// The pin, or -1 and one log line. A pin of -1 is -1
int16_t take(int pin, Use use, const char* owner);

// A pin the board wires up, a null owner ends the table (PROGMEM)
struct Fixed { const char* owner; int8_t pin; Use use; };

// Call before prefs load. Each one is claimed and no pref can take it
void reserve(const Fixed* rows);
// Shared pins, none claimed. A pref can still take one, it saves with a note
void share(const Fixed* rows);

enum PinKind : uint8_t {
  PK_FLASH,       // refused
  PK_PSRAM,       // refused
  PK_MISSING,     // No such GPIO, refused
  PK_USB,         // Refused when USB is the console
  PK_INPUT_ONLY,  // outputs refused
  PK_STRAP,       // Inputs warned, a pull the wrong way at power-on stops boot
  PK_NO_PULL,     // inputs warned, no internal pull-up
  PK_NO_IRQ,      // warned when NEED_IRQ
  PK_NO_PWM,      // warned when NEED_PWM
  PK_NO_OD,       // warned when NEED_OD
  PK_GLITCH,      // warned when NEED_IRQ, false edges
};

// What a pin is needed for, a kind it lacks gives a warning
enum Need : uint8_t { NEED_IRQ = 1, NEED_PWM = 2, NEED_OD = 4 };

// lo..hi inclusive, a lo of PIN_END ends the table
struct PinRule { uint8_t lo, hi; PinKind kind; };
constexpr uint8_t PIN_END = 255;

extern const PinRule ESP8266_PINS[];
extern const PinRule ESP32_PINS[];
extern const PinRule ESP32S2_PINS[];
extern const PinRule ESP32S3_PINS[];
extern const PinRule ESP32C3_PINS[];
extern const PinRule ESP32C6_PINS[];

// nullptr = ok, else why. *warn = a note worth logging
const char* check(const PinRule* rows, int pin, bool out, bool usb, const char** warn,
                  uint8_t needs = 0);

// Checks without claiming, -1 = no pin
const char* refuse(int pin, Use use, uint8_t needs, const char** warn);
constexpr size_t WHY_MAX = 24;   // Longest refuse() text, with the nul

}  // namespace PinSafety
}  // namespace corium

#endif
