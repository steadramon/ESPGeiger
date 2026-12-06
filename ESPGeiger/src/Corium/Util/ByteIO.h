/*
  ByteIO.h - Bounded little endian reader and writer.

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

#ifndef CORIUM_BYTEIO_H
#define CORIUM_BYTEIO_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "Corium/Util/Bytes.h"

// A read past the end sets ok() false for good and gives 0
class ByteReader {
public:
  ByteReader(const uint8_t* p, size_t len) : _p(p), _len(len) {}

  uint8_t u8() { return take(1) ? _p[_at - 1] : 0; }
  uint16_t le16() { return take(2) ? rdLe16(_p + _at - 2) : 0; }
  uint32_t le24() { return take(3) ? rdLe16(_p + _at - 3) | ((uint32_t)_p[_at - 1] << 16) : 0; }
  uint32_t le32() { return take(4) ? rdLe32(_p + _at - 4) : 0; }
  int8_t i8() { return (int8_t)u8(); }
  int16_t i16() { return (int16_t)le16(); }
  // 7 bits a byte, low first, high bit = more
  uint32_t uvar() {
    uint32_t v = 0;
    for (uint8_t i = 0; i < 5; i++) {
      uint8_t b = u8();
      if (i == 4 && b > 0x0F) _ok = false;   // a sixth byte, or past 32 bits
      if (!_ok) return 0;
      v |= (uint32_t)(b & 0x7F) << (7 * i);
      if (!(b & 0x80)) break;
    }
    return v;
  }

  bool bytes(uint8_t* dst, size_t n) {
    if (!take(n)) return false;
    memcpy(dst, _p + _at - n, n);
    return true;
  }
  bool skip(size_t n) { return take(n); }

  bool ok() const { return _ok; }
  size_t at() const { return _at; }
  size_t left() const { return _len - _at; }

private:
  bool take(size_t n) {
    if (!_ok || n > _len - _at) {
      _ok = false;
      return false;
    }
    _at += n;
    return true;
  }

  const uint8_t* _p;
  size_t _len;
  size_t _at = 0;
  bool _ok = true;
};

// A write past the end sets ok() false for good and writes nothing
class ByteWriter {
public:
  ByteWriter(uint8_t* p, size_t cap) : _p(p), _cap(cap) {}

  void u8(uint8_t v) { if (take(1)) _p[_at - 1] = v; }
  void le16(uint16_t v) { if (take(2)) wrLe16(_p + _at - 2, v); }
  void le24(uint32_t v) {
    if (!take(3)) return;
    wrLe16(_p + _at - 3, (uint16_t)v);
    _p[_at - 1] = (uint8_t)(v >> 16);
  }
  void le32(uint32_t v) { if (take(4)) wrLe32(_p + _at - 4, v); }
  void i8(int8_t v) { u8((uint8_t)v); }
  void i16(int16_t v) { le16((uint16_t)v); }
  // Same bytes as ByteReader::uvar
  void uvar(uint32_t v) {
    size_t n = 1;
    for (uint32_t x = v >> 7; x; x >>= 7) n++;
    if (!take(n)) return;
    uint8_t* d = _p + _at - n;
    for (size_t i = 0; i < n; i++, v >>= 7) d[i] = (uint8_t)(v & 0x7F) | (i + 1 < n ? 0x80 : 0);
  }

  void bytes(const uint8_t* src, size_t n) { if (take(n)) memcpy(_p + _at - n, src, n); }
  void fill(uint8_t v, size_t n) { if (take(n)) memset(_p + _at - n, v, n); }

  bool ok() const { return _ok; }
  size_t at() const { return _at; }

private:
  bool take(size_t n) {
    if (!_ok || n > _cap - _at) {
      _ok = false;
      return false;
    }
    _at += n;
    return true;
  }

  uint8_t* _p;
  size_t _cap;
  size_t _at = 0;
  bool _ok = true;
};

#endif
