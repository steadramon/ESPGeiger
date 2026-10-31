/*
  KeyStoreLinux.cpp - the key store on a host: one small file per slot in the data dir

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
#ifdef CORIUM_LINUX

#include <Arduino.h>
#include "Corium/System/Fs.h"
#include "Corium/System/KeyStore.h"

namespace corium {
// 0600, whole file or none
namespace KeyStore {
static bool path(uint8_t slot, char* out, size_t cap) {
  if (slot >= SLOTS) return false;
  snprintf(out, cap, "/keys/%u.bin", (unsigned)slot);
  return true;
}
bool read(uint8_t* out, size_t len, uint8_t slot) {
  char p[24];
  if (len > MAX || !path(slot, p, sizeof(p))) return false;
  File f = Fs::openR(p);
  if (!f || f.size() != len) return false;
  return f.read(out, len) == (int)len;
}
bool write(const uint8_t* in, size_t len, uint8_t slot) {
  char p[24];
  if (len > MAX || !path(slot, p, sizeof(p)) || !Fs::mkdir("/keys")) return false;
  return Fs::writeWhole(p, in, len);
}
// ok if already gone
bool clear(uint8_t slot) {
  char p[24];
  return path(slot, p, sizeof(p)) && Fs::remove(p);
}
}  // namespace KeyStore
}  // namespace corium

#endif
