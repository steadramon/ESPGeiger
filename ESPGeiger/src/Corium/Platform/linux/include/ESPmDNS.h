/*
  ESPmDNS.h - the IDF's mdns calls, every call says done (LinuxMdns.cpp answers our name)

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
#ifndef CORIUM_LINUX_ESPMDNS_H
#define CORIUM_LINUX_ESPMDNS_H
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NOT_FOUND 0x105
class MDNSResponder {
public:
  bool begin(const char*) { return true; }
  void end() {}
  bool addService(const char*, const char*, uint16_t) { return true; }
  bool addServiceTxt(const char*, const char*, const char*, const char*) { return true; }
  bool removeService(const char*, const char*) { return true; }
};
inline MDNSResponder MDNS;
inline esp_err_t mdns_service_port_set(const char*, const char*, uint16_t) { return ESP_OK; }
inline esp_err_t mdns_service_remove(const char*, const char*) { return ESP_OK; }
#endif
