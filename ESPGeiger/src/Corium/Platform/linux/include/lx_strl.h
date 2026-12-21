/*
  lx_strl.h - strlcpy and strlcat where glibc has none (before 2.38, Debian 12 and Pi OS bookworm)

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
#ifndef CORIUM_LINUX_STRL_H
#define CORIUM_LINUX_STRL_H

// forced in front of every file (linux.ini)
#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
// returns the length wanted
inline size_t lx_strlcpy(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (cap) {
    size_t c = n < cap ? n : cap - 1;
    memcpy(dst, src, c);
    dst[c] = '\0';
  }
  return n;
}

inline size_t lx_strlcat(char* dst, const char* src, size_t cap) {
  size_t d = strnlen(dst, cap);
  if (d == cap) return cap + strlen(src);   // no terminator in cap, nothing is written
  return d + lx_strlcpy(dst + d, src, cap - d);
}

#ifdef __GLIBC__
#if !__GLIBC_PREREQ(2, 38)
inline size_t strlcpy(char* dst, const char* src, size_t cap) { return lx_strlcpy(dst, src, cap); }
inline size_t strlcat(char* dst, const char* src, size_t cap) { return lx_strlcat(dst, src, cap); }
#endif
#endif
#endif

#endif
