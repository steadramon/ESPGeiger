/*
  WifiInfo.h - live reads of the core's WiFi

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
#ifndef CORIUM_WIFIINFO_H
#define CORIUM_WIFIINFO_H

#include <string.h>
#include <IPAddress.h>
#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

namespace corium {
// Live reads, Wifi::local_ip and Wifi::ssid are the cached copies
namespace Wifi {
  inline IPAddress localIP()    { return WiFi.localIP(); }
  inline IPAddress gatewayIP()  { return WiFi.gatewayIP(); }
  inline IPAddress subnetMask() { return WiFi.subnetMask(); }
  inline IPAddress dnsIP()      { return WiFi.dnsIP(); }
  inline IPAddress softAPIP()   { return WiFi.softAPIP(); }
  inline void macAddress(uint8_t* mac)       { WiFi.macAddress(mac); }   // 6 bytes
  inline void softAPmacAddress(uint8_t* mac) { WiFi.softAPmacAddress(mac); }
#ifndef CORIUM_LINUX
  // all zero = none. The esp32 pointer form is NULL right after a drop
  inline void BSSID(uint8_t* b) {
    memset(b, 0, 6);
#ifdef ESP8266
    struct station_config c;
    if (wifi_station_get_config(&c)) memcpy(b, c.bssid, 6);
#else
    (void)WiFi.BSSID(b);
#endif
  }
#endif
  inline String SSID()          { return WiFi.SSID(); }
  inline String softAPSSID()    { return WiFi.softAPSSID(); }
  inline bool isConnected()     { return WiFi.isConnected(); }
  inline int32_t channel()      { return WiFi.channel(); }
  inline bool getAutoReconnect() { return WiFi.getAutoReconnect(); }

  inline int scanComplete()    { return WiFi.scanComplete(); }
  inline void scanDelete()     { WiFi.scanDelete(); }
  inline int scanNetworks(bool async, bool hidden) { return WiFi.scanNetworks(async, hidden); }
#ifndef CORIUM_LINUX
  // async, only this ssid. false = not started
  inline bool scanSsid(const char* ssid) {
#ifdef ESP8266
    return WiFi.scanNetworks(true, false, 0, (uint8_t*)ssid) == WIFI_SCAN_RUNNING;
#else
    return WiFi.scanNetworks(true, false, false, 300, 0, ssid) == WIFI_SCAN_RUNNING;
#endif
  }
  // scan row i is this ssid, read off the entry (no String)
  inline bool scanIs(uint8_t i, const char* ssid) {
#ifdef ESP8266
    const bss_info* r = WiFi.getScanInfoByIndex(i);
    return r && r->ssid_len == strlen(ssid) && !memcmp(r->ssid, ssid, r->ssid_len);
#else
    const wifi_ap_record_t* r = (const wifi_ap_record_t*)WiFi.getScanInfoByIndex(i);
    return r && !strncmp((const char*)r->ssid, ssid, sizeof(r->ssid));
#endif
  }
  inline int32_t scanRssi(uint8_t i) { return WiFi.RSSI(i); }
  inline uint8_t scanChannel(uint8_t i) { return (uint8_t)WiFi.channel(i); }
  // 0 open (or not known) up to 6 the strongest, so a move never goes down it
  inline uint8_t scanGrade(uint8_t i) {
    switch ((int)WiFi.encryptionType(i)) {
#ifdef ESP8266
      case ENC_TYPE_WEP:  return 1;
      case ENC_TYPE_TKIP: return 2;   // wpa
      case ENC_TYPE_AUTO: return 3;   // wpa and wpa2
      case ENC_TYPE_CCMP: return 4;   // wpa2
#else
      case WIFI_AUTH_WEP:             return 1;
      case WIFI_AUTH_WPA_PSK:         return 2;
      case WIFI_AUTH_WPA_WPA2_PSK:    return 3;
      case WIFI_AUTH_WPA2_PSK:
      case WIFI_AUTH_WPA2_ENTERPRISE: return 4;
      case WIFI_AUTH_WPA2_WPA3_PSK:   return 5;
      case WIFI_AUTH_WPA3_PSK:        return 6;
#endif
      default:                        return 0;
    }
  }
  inline void scanBssid(uint8_t i, uint8_t* b) {
    memset(b, 0, 6);
#ifdef ESP8266
    const uint8_t* p = WiFi.BSSID(i);
    if (p) memcpy(b, p, 6);
#else
    (void)WiFi.BSSID(i, b);
#endif
  }
#endif
  // true if a scan entry's enc means no password
  inline bool encOpen(uint8_t enc) {
#ifdef ESP8266
    return enc == ENC_TYPE_NONE;
#else
    return enc == WIFI_AUTH_OPEN;
#endif
  }
}
}  // namespace corium

#endif
