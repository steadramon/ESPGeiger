/*
  ESP8266mDNS.h - the library's calls, every call says done (LinuxMdns.cpp answers our name)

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
#ifndef CORIUM_LINUX_MDNS_H
#define CORIUM_LINUX_MDNS_H

// no library mdns on the host build, LinuxMdns.cpp does the name
class MDNSResponder {
public:
  bool begin(const char*) { return true; }
  void end() {}
  void update() {}
  bool addService(const char*, const char*, uint16_t) { return true; }
  bool addServiceTxt(const char*, const char*, const char*, const char*) { return true; }
  bool removeService(const char*, const char*, const char*) { return true; }
  void setHostname(const char*) {}
};
inline MDNSResponder MDNS;

#endif
