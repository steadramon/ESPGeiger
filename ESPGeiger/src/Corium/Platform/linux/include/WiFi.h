/*
  WiFi.h - the WiFi object on a host that is always online: the network is the OS's, there is no radio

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
#ifndef CORIUM_LINUX_WIFI_H
#define CORIUM_LINUX_WIFI_H
#include <stdint.h>
#include <string.h>
#include <IPAddress.h>
#include <WString.h>
#include "../LinuxNet.h"

// LinuxMain.cpp: the host's link
LinuxNet& lx_net();

typedef enum {
  WL_IDLE_STATUS     = 0,
  WL_NO_SSID_AVAIL   = 1,
  WL_CONNECTED       = 3,
  WL_CONNECT_FAILED  = 4,
  WL_CONNECTION_LOST = 5,
  WL_DISCONNECTED    = 6,
} wl_status_t;

enum { WIFI_AUTH_OPEN = 0 };
#define ENC_TYPE_NONE 7
enum { WIFI_SCAN_RUNNING = -1, WIFI_SCAN_FAILED = -2 };
typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 } WiFiMode_t;

// the host's interface, Ethernet or WiFi (LinuxNet.h)
class HostWiFi {
 public:
  wl_status_t status() { return lx_net().link().up ? WL_CONNECTED : WL_DISCONNECTED; }
  bool isConnected() { return lx_net().link().up; }
  int8_t RSSI() { return 0; }
  IPAddress localIP() { const uint8_t* a = lx_net().link().ip; return IPAddress(a[0], a[1], a[2], a[3]); }
  String SSID() { return String(lx_net().link().name); }   // the interface's name: eth0, wlan0
  bool reconnect() { return true; }
  bool mode(WiFiMode_t) { return true; }
  WiFiMode_t getMode() { return WIFI_STA; }
  void persistent(bool) {}
  bool setHostname(const char*) { return true; }
  bool hostname(const char*) { return true; }
  bool softAPdisconnect(bool = false) { return true; }
  bool setSleepMode(int) { return true; }
  int getSleepMode() { return 0; }
  bool setPhyMode(int) { return true; }
  int getPhyMode() { return 0; }
  void setOutputPower(float) {}
  void setAutoReconnect(bool) {}
  bool eraseAP() { return true; }
  wl_status_t begin(const char*, const char*) { return WL_CONNECTED; }
  wl_status_t begin() { return WL_CONNECTED; }
  bool disconnect(bool = false, bool = false) { return true; }
  bool softAP(const char*, const char* = nullptr, int = 1, int = 0, int = 4) { return false; }
  uint8_t softAPgetStationNum() { return 0; }
  int16_t scanNetworks(bool = false, bool = false) { return 0; }
  String SSID(int) { return String(); }
  int32_t RSSI(int) { return 0; }
  int encryptionType(int) { return WIFI_AUTH_OPEN; }
  int8_t scanComplete() { return -2; }
  void scanDelete() {}
  bool config(IPAddress, IPAddress, IPAddress, IPAddress) { return true; }
  IPAddress gatewayIP() { const uint8_t* a = lx_net().link().gw; return IPAddress(a[0], a[1], a[2], a[3]); }   // 0.0.0.0 = none known
  IPAddress subnetMask() { const uint8_t* a = lx_net().link().mask; return IPAddress(a[0], a[1], a[2], a[3]); }
  IPAddress dnsIP() { const uint8_t* a = lx_net().link().dns; return IPAddress(a[0], a[1], a[2], a[3]); }
  IPAddress softAPIP() { return IPAddress(); }
  // none (lo) = mac_
  void macAddress(uint8_t* mac) {
    const uint8_t* m = lx_net().link().mac;
    memcpy(mac, (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) ? m : mac_, 6);
  }
  String macAddress() {
    uint8_t m[6];
    macAddress(m);
    char b[18];
    snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    return String(b);
  }
  void softAPmacAddress(uint8_t* mac) { macAddress(mac); }
  const uint8_t* BSSID() { return nullptr; }
  String softAPSSID() { return String(); }
  int32_t channel() { return 0; }
  bool getAutoReconnect() { return true; }

  uint8_t mac_[6] = {0x02, 0, 0, 0, 0, 0};   // locally administered, rest from the machine id
};

inline HostWiFi WiFi;

#endif
