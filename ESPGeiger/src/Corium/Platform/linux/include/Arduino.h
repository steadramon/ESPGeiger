/*
  Arduino.h - the product test shim's Arduino.h plus what the app takes from the 8266 core, answered by a Linux process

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
#ifndef CORIUM_LINUX_ARDUINO_H
#define CORIUM_LINUX_ARDUINO_H

// shim's ESP is the base
#define EspClass EspClassBase
#define ESP EspBaseObj
#define micros shim_micros
#define delay shim_delay
#include_next <Arduino.h>
#undef delay
#undef micros
#undef ESP
#undef EspClass
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>
#include "Print.h"
#include "WString.h"
#include "coredecls.h"

// shim's clock only moves in service(): micros() catches it up first
uint64_t lx_clock_sync();
inline uint32_t micros() { return (uint32_t)lx_clock_sync(); }
// really waits, service() runs meanwhile
void lx_delay(uint32_t ms);
inline void delay(uint32_t ms) { lx_delay(ms); }

// 8266 random register
uint32_t lx_random32();
#define RANDOM_REG32 lx_random32()

// 8266 gpio set/clear, nothing wired
inline volatile uint32_t GPOS = 0, GPOC = 0;

inline void optimistic_yield(uint32_t) {}
inline bool isDigit(int c) { return c >= '0' && c <= '9'; }   // WCharacter.h
inline bool isPrintable(int c) { return c >= ' ' && c <= '~'; }

enum { REASON_DEFAULT_RST, REASON_WDT_RST, REASON_EXCEPTION_RST, REASON_SOFT_WDT_RST, REASON_SOFT_RESTART,
       REASON_DEEP_SLEEP_AWAKE, REASON_EXT_SYS_RST };

struct rst_info { uint32_t reason = 0; uint32_t exccause = 0; uint32_t epc1 = 0, epc2 = 0, epc3 = 0, excvaddr = 0, depc = 0; };

// ends the process, exit 3
void lx_restart();
uint32_t lx_free_heap();          // budget less resident size
uint32_t lx_cpu_mhz();            // 0 = unknown
uint32_t lx_heap_budget();        // OS free at start, 8 to 256 MB
uint32_t lx_chip_id();          // 24 bits, kept in the data dir
inline uint8_t lx_boot_ram[0x800];   // DeviceInfo8266.h's CORIUM_BOOT_RAM

class EspClass : public EspClassBase {
public:
  uint32_t getChipId() const { return lx_chip_id(); }
  uint32_t getCpuFreqMHz() const { return lx_cpu_mhz(); }
  void restart() { lx_restart(); }
  String getCoreVersion() { return String("linux"); }
  const char* getSdkVersion() { return "linux"; }
  uint32_t getFlashChipId() { return 0; }
  uint32_t getFlashChipMode() { return 0; }
  uint32_t getFlashChipSpeed() { return 0; }
  uint32_t getFreeHeap() { return lx_free_heap(); }
  uint32_t getMaxFreeBlockSize() { return lx_free_heap(); }
  uint8_t getHeapFragmentation() { return 0; }
  void getHeapStats(uint32_t* f, uint16_t* m, uint8_t* fr) {
    const uint32_t h = lx_free_heap();
    *f = h;
    *m = h > 65535u ? 65535u : (uint16_t)h;
    *fr = 0;
  }
  rst_info* getResetInfoPtr() { static rst_info r; return &r; }
};
inline EspClass ESP;

// log to stdout, no input
int lx_console_available();
int lx_console_read();
struct LinuxConsole : Print {
  void begin(unsigned long) {}
  void updateBaudRate(unsigned long) {}
  int available() { return lx_console_available(); }
  int read() { return lx_console_read(); }
  size_t write(uint8_t c) override { return fputc(c, stdout) == EOF ? 0 : 1; }
  using Print::write;
  size_t print(const char* s) { return write(s); }
  size_t print(const __FlashStringHelper* s) { return print((const char*)s); }
  size_t println(const __FlashStringHelper* s) { return println((const char*)s); }
  size_t println() { return write((const uint8_t*)"\n", 1); }
  size_t println(const char* s) { size_t n = write(s); return n + println(); }
  size_t println(int v) { return printf("%d\n", v); }
  size_t print(int v) { return printf("%d", v); }
  size_t print(unsigned v) { return printf("%u", v); }
  size_t println(unsigned v) { return printf("%u\n", v); }
  size_t print(long v) { return printf("%ld", v); }
  size_t println(long v) { return printf("%ld\n", v); }
  size_t print(unsigned long v) { return printf("%lu", v); }
  size_t println(unsigned long v) { return printf("%lu\n", v); }
  // printf_P is a macro for this in pgmspace.h
  size_t printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    char b[512];
    va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    if (n < 0) return 0;
    return write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
  }
  void flush() override { fflush(stdout); }
  int availableForWrite() override { return 256; }
};
inline LinuxConsole Serial;

// 8266 core: pwm range, and the time zone as the C library has it
inline void analogWriteRange(uint32_t) {}
inline void setTZ(const char* posix) { setenv("TZ", posix, 1); tzset(); }
inline void configTime(long, int, const char*, const char* = nullptr, const char* = nullptr) {}
inline void configTime(const char*, const char*, const char* = nullptr, const char* = nullptr) {}

// 8266 core includes Update
#include "Updater.h"

#endif
