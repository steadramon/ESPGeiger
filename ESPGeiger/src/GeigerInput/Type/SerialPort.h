/*
  GeigerInput/Type/SerialPort.h - the serial port the geiger inputs talk to.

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

// Cap must be a power of two

#ifndef GEIGERSERIALPORT_H
#define GEIGERSERIALPORT_H

#include "Corium/Platform/Flash.h"
#include "Corium/Util/Attr.h"
#include "Corium/Platform/Chip.h"
#include <stdint.h>
#include <stddef.h>

#if defined(EG_SERIAL_NMI)

#if !CORIUM_HAS_TIMER1 || !defined(EG_TIMER1)
#error "EG_SERIAL_NMI: ESP8266 with EG_TIMER1 only"
#endif
#include <EGTimer1.h>

// rx only, handler owns the ring
template <uint16_t Cap, uint16_t Isr = 0>
class GeigerPort {
  public:
    CORIUM_NODISCARD bool begin(uint32_t baud, int rx, int tx) { (void)tx; return EGTimer1::rx_begin((int8_t)rx, baud); }
    int    available()                          { return EGTimer1::rx_available(); }
    int    read()                               { return EGTimer1::rx_read(); }
    size_t write(const uint8_t* b, size_t n)    { (void)b; (void)n; return 0; }
    void   flush()                              { while (available()) read(); }
    bool   overflow()                           { return false; }
    void   pause()                              { EGTimer1::rx_pause(); }
    void   resume()                             { EGTimer1::rx_resume(); }
};

#else

#include <SoftwareSerial.h>

// Isr = edges held till read, 0 = Cap x 10
template <uint16_t Cap, uint16_t Isr = 0>
class GeigerPort {
  public:
    CORIUM_NODISCARD bool begin(uint32_t baud, int rx, int tx) {
      _port.begin(baud, SWSERIAL_8N1, (int8_t)rx, (int8_t)tx, false, Cap, Isr);
      return (bool)_port;
    }
    int    available()                       { return _port.available(); }
    int    read()                            { return _port.read(); }
    size_t write(const uint8_t* b, size_t n) { return _port.write(b, n); }
    void   flush()                           { while (available()) read(); }
    bool overflow()                          { return _port.overflow(); }
    void pause()  { _port.enableRx(false); }
    void resume() { _port.enableRx(true); }
#ifdef CORIUM_LINUX
    void end()    { _port.end(); }
#endif

  private:
    EspSoftwareSerial::UART _port;
};

#endif // EG_SERIAL_NMI

#endif
