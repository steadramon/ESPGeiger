/*
  WifiOff.cpp - the WiFi module on a host that is always online: the OS owns the network, there is nothing to join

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
// whole file: an ESP build never sees it
#ifdef CORIUM_LINUX

#include <Arduino.h>
#include "Corium/Net/Wifi.h"
#include <EGPortal.h>

// the wifi module: the host's network is up, the OS owns it, there is nothing to join
namespace corium {
namespace Wifi {
bool disabled = false;
bool offlineForced = false;
State state() { return ONLINE; }
const char* stateName(State) { return "online"; }
void go(State, PGM_P) {}
void forceOffline() {}
bool connectOrPortal() { return true; }
bool offlineNow() { return false; }
bool hasSavedCreds() { return false; }
bool portalAhead() { return false; }
bool apHeld(uint32_t) { return false; }
uint32_t downMaxS() { return 0; }
bool joinMode() { return true; }
bool offSet(const char*, const char*) { return false; }
bool keepJoined(uint32_t) { return false; }
bool saveBackupCreds() { return false; }
bool clearSavedCreds() { return true; }
bool applyStaticConfig() { return true; }
bool validateStatic(const char*, const char*, const char*, char*, size_t) { return true; }
Hold holdCreds(const char*, const char*) { return HOLD_BAD; }
bool testJoin(uint32_t) { return false; }
bool testStep(uint32_t) { return false; }
bool testing() { return false; }
uint8_t testState() { return 0; }
const char* testSsid() { return ""; }
size_t lastTry(char*, size_t) { return 0; }
const char* heldSsid() { return ""; }
bool beginHeld() { return false; }
void dropHeld() {}
bool saveNetBackup() { return false; }
bool putNet(const char* const*) { return true; }
bool probeReachability() { return true; }
bool restoreNetBackup() { return false; }
void dropNetBackup() {}
void applyRuntimeNetPrefs() {}
int txPowerQdbm() { return 0; }
const char* phyModeStr() { return "host"; }
const char* sleepModeStr() { return "none"; }
size_t formatIP(char* buf, size_t cap, const IPAddress& a) {
  return (size_t)snprintf(buf, cap, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
}
size_t formatIP(char* buf, size_t cap) { return formatIP(buf, cap, local_ip); }
void applySleep() {}
void rxSleep(int8_t) {}   // the udp receiver asks for it
void reconnect() {}
}  // namespace Wifi
}  // namespace corium

size_t EGPortal::processScan(ScanEntry*, size_t, int, int8_t) { return 0; }
// the portal's texts, which the WiFi page answers with; there is no portal, the OS has the network
const char EGPortal::NOT_SAVED[] PROGMEM = "WiFi settings not saved: out of memory";
PGM_P EGPortal::credsText(Creds) { return PSTR("ssid must be 1-32 characters"); }

#endif
