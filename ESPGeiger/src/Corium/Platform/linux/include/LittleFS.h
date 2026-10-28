/*
  LittleFS.h - LittleFS and File over LinuxFs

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

// as on the chip; copies of a File share the open file

#ifndef CORIUM_LINUX_LITTLEFS_H
#define CORIUM_LINUX_LITTLEFS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <pgmspace.h>
#include "../LinuxFs.h"

class File {
 public:
  File() {}
  explicit File(const LinuxFile& f) : f_(f) {}

  operator bool() const { return (bool)f_; }
  bool isDirectory() const { return f_.isDirectory(); }
  void close() { (void)f_.close(); }
  const char* name() const { return f_.name(); }

  size_t size() const { return f_.size(); }
  size_t position() const { return f_.position(); }
  int available() { return f_.available(); }
  int read() { return f_.read(); }
  int read(uint8_t* buf, size_t n) { return f_.read(buf, n); }
  int peek() { return f_.peek(); }
  size_t readBytes(char* buf, size_t n) { return f_.readBytes(buf, n); }
  size_t readBytesUntil(char end, char* buf, size_t n) { return f_.readBytesUntil(end, buf, n); }
  bool seek(uint32_t pos) { return f_.seek(pos); }
  bool truncate(uint32_t size) { return f_.truncate(size); }
  void flush() { f_.flush(); }

  size_t write(uint8_t c) { return f_.write(c); }
  size_t write(const uint8_t* buf, size_t n) { return f_.write(buf, n); }
  size_t println(const char* s) {
    size_t n = write((const uint8_t*)s, strlen(s));
    return n + write((const uint8_t*)"\r\n", 2);
  }

 private:
  LinuxFile f_;
};

struct LittleFSConfig {
  LittleFSConfig(bool autoFormat = true) : autoFormat_(autoFormat) {}
  bool autoFormat_;
};

// the data dir comes from the main (--data-dir); a failed begin() stays failed, one try is all there is
class LittleFSClass {
 public:
  bool setConfig(const LittleFSConfig&) { return true; }
  bool begin() { return fs.mounted() || (root && fs.begin(root)); }
  void end() { fs.end(); }
  bool format() { return fs.format(); }
  bool exists(const char* p) { return fs.exists(p); }
  bool mkdir(const char* p) { return fs.mkdir(p); }
  bool remove(const char* p) { return fs.remove(p); }
  bool rename(const char* a, const char* b) { return fs.rename(a, b); }
  File open(const char* p, const char* mode) { return File(fs.open(p, mode)); }

  LinuxFs fs;                  // hooks and root set before setup()
  const char* root = nullptr;
};

inline LittleFSClass LittleFS;

#endif
