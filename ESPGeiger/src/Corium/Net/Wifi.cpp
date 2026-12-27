/*
  Wifi.cpp - WiFi connection state and reconnect tracking.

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
#include "Wifi.h"
#include "WifiLink.h"
#include "WifiRoam.h"
#include "WifiSetup.h"
#include "SetupCode.h"
#ifdef ESP8266
#include <ESP8266WiFi.h>
#include <user_interface.h>
#else
#include <WiFi.h>
#include <esp_wifi.h>
#endif
#include <EGPortal.h>
#ifdef APP_OFFLINE_OK
#include <EGDnsAnswer.h>
#endif
#include <EGEscape.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Module.h"
#include "Corium/Console/Console.h"
#include "Corium/Module/Registry.h"
#include "Corium/NTP/NTP.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/BootGuard.h"
#include "Corium/System/Clock.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/Fs.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Words.h"
#include "App/AppConfig.h"

CORIUM_PSTR(K_SLEEP,    "sleep");
CORIUM_PSTR(K_TX_POWER, "tx_power");
CORIUM_PSTR(K_COUNTRY,  "country");
CORIUM_PSTR(K_PHY_MODE, "phy_mode");
CORIUM_PSTR(K_MODE,     "mode");
CORIUM_PSTR(K_AP_HIDE,  "ap_hide");
CORIUM_PSTR(K_DOWN_MAX, "down_max");
#if ESP_ARDUINO_VERSION_MAJOR >= 3 && CORIUM_RADIO_AFTER_PREFS
CORIUM_PSTR(K_MCAST_WAIT, "mcast_wait");
#endif

static const uint8_t MODE_OFF = 1;
static const uint8_t MODE_AP  = 2;
static const size_t AP_PASS_MIN = 8;   // wpa2

// the web password as the AP's key, null = open (the pages still ask)
static const char* web_key() {
  const char* pass = corium::Prefs::getString("sys", corium::K_WEB_PASS);
  return strlen(pass) >= AP_PASS_MIN ? pass : nullptr;
}

bool corium::Wifi::webKeyed() { return web_key() != nullptr; }

#ifdef APP_SETUP_CODE
static const bool CODE_MODE2 = SETUP_CODE_MODE2;
#else
static const bool CODE_MODE2 = false;
#endif

// AP key: web password, else setup code if a screen shows it, else null = open
static const char* ap_key(bool use_code, bool portal) {
  const char* web = web_key();
#ifdef APP_SETUP_CODE
  if (use_code && !(SETUP_CODE_WEBPASS_WINS && web)) {
    const char* code = corium::SetupCode::arm(corium::DeviceInfo::hostname(), portal);
    if (code) return code;
  }
#else
  (void)use_code;
  (void)portal;
#endif
  return web;
}

// screen stopped answering. STAY_LOCKED 0: AP goes back to today's key for the session
static void code_lost() {
#ifdef APP_SETUP_CODE
  if (SETUP_CODE_STAY_LOCKED || !corium::SetupCode::lost()) return;
  corium::SetupCode::release();
  bool hide = corium::Wifi::ap && corium::Prefs::getBool("wifi", K_AP_HIDE);
  (void)WiFi.softAP(corium::DeviceInfo::hostname(), web_key(), 1, hide);
  corium::Log::console(PSTR("WiFi: Screen lost, hotspot key is %s"), web_key() ? PSTR("web password") : PSTR("open"));
#endif
}

static_assert(WIFI_SSID_MAX == EGPORTAL_SSID_MAX, "one ssid max");

// Held creds, only kept from the save to WiFi.begin()
struct Creds { char ssid[EGPORTAL_SSID_MAX + 1]; char pass[EGPORTAL_PASS_MAX + 1]; };
static Creds* s_creds = nullptr;

static corium::Wifi::State s_state = corium::Wifi::BOOT;
static bool s_reset = false;
static bool s_saved = false;   // restart once the page has been sent

// Join test state, one test at a time
static uint8_t s_join = EGPortal::JOIN_IDLE;
static uint8_t s_fail = EGPortal::JOIN_IDLE;   // result the BACK step ends with
static corium::Deadline s_join_due;
static uint32_t s_join_ms = 0;
static bool s_left = false;   // left the old network, the status lags begin()
static Creds* s_back = nullptr;   // network the test left, to go back to
static bool s_back_on = false;   // the SDK took s_back
static const uint32_t BACK_RETRY_MS = 1000;
static char s_test_ssid[WIFI_SSID_MAX + 1];
static const uint32_t PAGE_OUT_MS = 1200;
static const uint32_t TEST_STEP_MS = 200;
static corium::Deadline s_rebegin;   // the SDK doesn't retry, so one more begin() half way through
#ifdef ESP32
static volatile uint8_t s_reason = 0;   // event task writes it
static bool s_hooked = false;
#endif

namespace corium {
namespace Wifi {
  bool disabled = false;
  bool offlineForced = false;

  size_t formatIP(char* buf, size_t cap, const IPAddress& a) {
    return snprintf_P(buf, cap, PSTR("%u.%u.%u.%u"), a[0], a[1], a[2], a[3]);
  }

  size_t formatIP(char* buf, size_t cap) {
    return formatIP(buf, cap, local_ip);
  }
}
}  // namespace corium

static const char ST_BOOT[] PROGMEM = "boot";
static const char ST_JOINING[] PROGMEM = "joining";
static const char ST_PORTAL[] PROGMEM = "portal";
static const char ST_ONLINE[] PROGMEM = "online";
static const char ST_LINK_LOST[] PROGMEM = "link_lost";
static const char ST_OFFLINE[] PROGMEM = "offline";
static const char ST_HOTSPOT[] PROGMEM = "hotspot";
static const char ST_AP_MODE[] PROGMEM = "ap_mode";
static const char ST_OFF[] PROGMEM = "off";
static const char JOIN_FAILED[] PROGMEM = "join failed";

static const char* const STATE_NAMES[] PROGMEM = {
  ST_BOOT, ST_JOINING, ST_PORTAL, ST_ONLINE, ST_LINK_LOST, ST_OFFLINE, ST_HOTSPOT, ST_AP_MODE, ST_OFF,
};
static_assert(sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]) == corium::Wifi::OFF + 1, "a name per state");

corium::Wifi::State corium::Wifi::state() { return s_state; }

const char* corium::Wifi::stateName(State s) { return (const char*)pgm_read_ptr(&STATE_NAMES[s]); }

// Safe to call from the nested boot console
void corium::Wifi::go(State to, PGM_P why) {
  corium::Log::debug(PSTR("WiFi: %s -> %s (%s)"), stateName(s_state), stateName(to), why);
  s_state = to;
  disabled = to >= OFFLINE;
  ap = to == HOTSPOT || to == AP_MODE;
}

void corium::Wifi::forceOffline() {
  offlineForced = true;
  go(OFF, PSTR("forced"));
}

static const uint32_t PORTAL_RETRY_MS = 600000UL;   // 10 min
static const uint32_t OUTAGE_SCAN_MS = 60000UL;
using corium::Wifi::JOIN_WAIT_MS;
static const uint32_t JOIN_RETRY_WAIT_MS = 15000;
static const uint32_t LEAVE_WAIT_MS = 2000;
#define JOIN_RETRIES 2

// Boot association

static bool wait_wifi(uint32_t timeout_ms) {
  uint32_t start = corium::fastMillis();
  while ((corium::fastMillis() - start) < timeout_ms && !corium::Wifi::offlineForced) {
    if (WiFi.status() == WL_CONNECTED) {
      IPAddress ipa = WiFi.localIP();
      corium::Log::console(PSTR("WiFi: IP: %u.%u.%u.%u"),
                           ipa[0], ipa[1], ipa[2], ipa[3]);
      return true;
    }
    console.pollBoot();
    delay(100);
  }
  return false;
}


bool corium::Wifi::clearSavedCreds() {
#ifdef ESP8266
  WiFi.persistent(true);
  (void)WiFi.disconnect(true);    // also clears the creds in any mode, checked below
  WiFi.persistent(false);
  struct station_config c;
  bool ok = wifi_station_get_config_default(&c) && !c.ssid[0];
#else
  // core 3 erases only with the STA started, the idf call just needs the driver
  if (WiFi.getMode() == WIFI_MODE_NULL) (void)WiFi.enableSTA(true);
  bool ok = esp_wifi_restore() == ESP_OK;
#endif
  ok &= corium::Fs::remove(WIFI_BACKUP_PATH);
  ok &= corium::Fs::remove(NET_BACKUP_PATH);
  corium::Log::console(PSTR("WiFi: SDK creds %scleared"), ok ? PSTR("") : PSTR("NOT "));
  return ok;
}

// SDK fields aren't NUL-ended at full length
static bool sdk_creds(Creds& c) {
#ifdef ESP32
  wifi_config_t conf = {};
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return false;
  memcpy(c.ssid, conf.sta.ssid, EGPORTAL_SSID_MAX);
  memcpy(c.pass, conf.sta.password, EGPORTAL_PASS_MAX);
#else
  struct station_config conf;
  if (!wifi_station_get_config(&conf)) return false;
  memcpy(c.ssid, conf.ssid, EGPORTAL_SSID_MAX);
  memcpy(c.pass, conf.password, EGPORTAL_PASS_MAX);
#endif
  c.ssid[EGPORTAL_SSID_MAX] = '\0';
  c.pass[EGPORTAL_PASS_MAX] = '\0';
  return c.ssid[0] != '\0';
}

bool corium::Wifi::hasSavedCreds() {
  WiFi.mode(WIFI_STA);
  Creds c;
  return sdk_creds(c);
}

CORIUM_NODISCARD static bool write_backup(const Creds& c) {
  if (!corium::Fs::begin()) return false;
  // 0, len, ssid, len, pass. An ssid can have a \n in it
  uint8_t raw[3 + EGPORTAL_SSID_MAX + EGPORTAL_PASS_MAX];
  uint8_t sl = strlen(c.ssid), pl = strlen(c.pass);
  raw[0] = 0;
  raw[1] = sl;
  memcpy(raw + 2, c.ssid, sl);
  raw[2 + sl] = pl;
  memcpy(raw + 3 + sl, c.pass, pl);
  return corium::Fs::writeWhole(WIFI_BACKUP_PATH, raw, 3 + sl + pl);
}

bool corium::Wifi::saveBackupCreds() {
  Creds c;
  if (!sdk_creds(c)) return false;
  if (!write_backup(c)) {
    corium::Log::console(PSTR("WiFi: Backup not saved"));
    return false;
  }
  corium::Log::console(PSTR("WiFi: Backup saved (ssid=%s)"), c.ssid);
  return true;
}

static uint8_t read_lines(File& f, char* buf, size_t cap,
                         char** fields, uint8_t count) {
  if (cap == 0 || count == 0) return 0;
  int n = f.read((uint8_t*)buf, cap - 1);
  if (n < 0) n = 0;
  buf[n] = '\0';
  return splitLines(buf, fields, count);
}

// 0.13 wrote SSID\nPSK\n, which never starts with a 0
static void split_backup(char* raw, size_t n, char** fields) {
  if (n == 0 || raw[0] != 0) {
    splitLines(raw, fields, 2);
    return;
  }
  fields[0] = fields[1] = raw + n;
  size_t sl = (uint8_t)raw[1], pl_at = 2 + sl, pass_at = pl_at + 1;
  if (n < pass_at) return;
  size_t pl = (uint8_t)raw[pl_at];
  if (n < pass_at + pl) return;
  raw[pl_at] = '\0';
  raw[pass_at + pl] = '\0';
  fields[0] = raw + 2;
  fields[1] = raw + pass_at;
}

CORIUM_NODISCARD static bool begin_ram(const char* ssid, const char* pass);
CORIUM_NODISCARD static bool save_creds(const char* ssid, const char* pass);

static bool restore_backup() {
  File f = corium::Fs::openR(WIFI_BACKUP_PATH);
  if (!f) return false;
  char raw[EGPORTAL_SSID_MAX + EGPORTAL_PASS_MAX + 4];
  int n = f.read((uint8_t*)raw, sizeof(raw) - 1);
  f.close();
  if (n < 0) n = 0;
  raw[n] = '\0';
  char* fields[2];
  split_backup(raw, n, fields);
  const char* ssid = fields[0];
  const char* pass = fields[1];
  // Empty, or too long to ever join (a bad file)
  if (!*ssid || strlen(ssid) > EGPORTAL_SSID_MAX || strlen(pass) > EGPORTAL_PASS_MAX) {
    (void)corium::Fs::remove(WIFI_BACKUP_PATH);   // else it fails the same way next boot
    return false;
  }
  corium::Log::console(PSTR("WiFi: Restoring backup creds (ssid=%s)"), ssid);
  // ESP32 refuses a new config while still chasing the dead one
  (void)WiFi.disconnect(false, false);
  // Join first, flash after, so a dead backup never replaces the saved creds
  if (!begin_ram(ssid, pass) || !wait_wifi(JOIN_WAIT_MS)) return false;
  if (save_creds(ssid, pass)) {
    (void)corium::Fs::remove(WIFI_BACKUP_PATH);   // if this fails the 5 min stable clear tries again
  } else {
    // backup kept, the next boot tries again
    corium::Log::console(PSTR("WiFi: Backup creds NOT saved"));
    corium::Wifi::backupGraceDone = true;
  }
  corium::Log::console(PSTR("WiFi: Reverted to backup creds"));
  return true;
}

// 5 IPs + newlines
#define NET_LINES_MAX 96

// Backup file lines and putNet() fields are in this order
static const char* const NET_KEYS[] PROGMEM = {
  corium::K_STATIC_IP, corium::K_IP, corium::K_GW, corium::K_SN, corium::K_DNS,
};
static const uint8_t NET_N = sizeof(NET_KEYS) / sizeof(NET_KEYS[0]);

static const char* net_key(uint8_t i) { return (const char*)pgm_read_ptr(&NET_KEYS[i]); }

static void net_lines(char* buf, size_t len) {
  buf[0] = '\0';
  for (uint8_t i = 0; i < NET_N; i++) {
    strlcat(buf, corium::Prefs::getString("net", net_key(i)), len);
    strlcat(buf, "\n", len);
  }
}

bool corium::Wifi::putNet(const char* const* fields) {
  bool ok = true;
  for (uint8_t i = 0; i < NET_N; i++) ok &= corium::Prefs::put("net", net_key(i), fields[i]);
  return ok;
}

bool corium::Wifi::saveNetBackup() {
  if (!corium::Fs::begin()) return false;
  // keep the last good one, a power cut can leave it empty
  File f = corium::Fs::openR(NET_BACKUP_PATH);
  if (f && f.size()) return true;
  f.close();
  char raw[NET_LINES_MAX];
  net_lines(raw, sizeof(raw));
  return corium::Fs::writeWhole(NET_BACKUP_PATH, raw, strlen(raw));
}

bool corium::Wifi::probeReachability() {
  IPAddress ip;
  const char* host = corium::Prefs::getString("ntp", corium::K_SERVER);
  // An IP skips DNS so it tests nothing, use the default server
  if (!*host || ip.fromString(host)) host = NTP_SERVER;
  // IDF5 core gives its lwIP error on a miss, not 0
  return WiFi.hostByName(host, ip) == 1;
}

bool corium::Wifi::restoreNetBackup() {
  File f = corium::Fs::openR(NET_BACKUP_PATH);
  if (!f) return false;
  char raw[NET_LINES_MAX];
  char* fields[NET_N];
  uint8_t got = read_lines(f, raw, sizeof(raw), fields, NET_N);
  f.close();
  if (got != NET_N) return false;   // cut short, blanks would lose the static IP
  char cur[NET_LINES_MAX];
  net_lines(cur, sizeof(cur));
  if (!corium::Wifi::putNet(fields) || !corium::Prefs::commit()) {
    // Put back what's running
    splitLines(cur, fields, NET_N);
    (void)corium::Wifi::putNet(fields);   // running values, they always fit
    return false;
  }
  (void)corium::Fs::remove(NET_BACKUP_PATH);   // if this fails the 5 min stable clear tries again
  return true;
}

// If it can't be removed the 5 min stable clear tries again
void corium::Wifi::dropNetBackup() { (void)corium::Fs::remove(NET_BACKUP_PATH); }

// ip, gw, sn into a[3]
static bool parse_static(const char* ip, const char* gw, const char* sn, IPAddress* a,
                         char* err, size_t cap) {
  if (!a[0].fromString(ip)) {
    if (err) snprintf_P(err, cap, PSTR("bad IP address: %s"), ip);
    return false;
  }
  if (!a[1].fromString(gw)) {
    if (err) snprintf_P(err, cap, PSTR("bad gateway: %s"), gw);
    return false;
  }
  if (!a[2].fromString(sn)) {
    if (err) snprintf_P(err, cap, PSTR("bad subnet mask: %s"), sn);
    return false;
  }
  if (((uint32_t)a[0] & (uint32_t)a[2]) != ((uint32_t)a[1] & (uint32_t)a[2])) {
    if (err) snprintf_P(err, cap,
      PSTR("gateway %s outside subnet %s/%s"), gw, ip, sn);
    return false;
  }
  return true;
}

bool corium::Wifi::validateStatic(const char* ip, const char* gw, const char* sn,
                                  char* err, size_t cap) {
  IPAddress a[3];
  return parse_static(ip, gw, sn, a, err, cap);
}

bool corium::Wifi::applyStaticConfig() {
  if (!corium::Prefs::getBool("net", corium::K_STATIC_IP)) return false;
  const char* ip  = corium::Prefs::getString("net", corium::K_IP);
  const char* gw  = corium::Prefs::getString("net", corium::K_GW);
  const char* sn  = corium::Prefs::getString("net", corium::K_SN);
  const char* dns = corium::Prefs::getString("net", corium::K_DNS);
  char err[96];
  const char* why = err;
  IPAddress a[3];
  if (parse_static(ip, gw, sn, a, err, sizeof(err))) {
    const IPAddress& ipa = a[0];
    const IPAddress& gwa = a[1];
    const IPAddress& sna = a[2];
    IPAddress dnsa;
    if (!dnsa.fromString(dns)) dnsa = gwa;
    // Both cores keep this for the boot, begin() then skips DHCP
    if (WiFi.config(ipa, gwa, sna, dnsa)) {
      corium::Log::console(PSTR("WiFi: Static %u.%u.%u.%u gw=%u.%u.%u.%u sn=%u.%u.%u.%u dns=%u.%u.%u.%u"),
                           ipa[0], ipa[1], ipa[2], ipa[3],
                           gwa[0], gwa[1], gwa[2], gwa[3],
                           sna[0], sna[1], sna[2], sna[3],
                           dnsa[0], dnsa[1], dnsa[2], dnsa[3]);
      return true;
    }
    why = PSTR("not applied");
  }
  corium::Log::console(PSTR("WiFi: Static IP rejected (%s); using DHCP"), why);
  return false;
}

// Open network = "", not nullptr
corium::Wifi::Hold corium::Wifi::holdCreds(const char* ssid, const char* pass) {
  if (!ssid || !pass) return HOLD_BAD;
  // already held by a test, or by /wifisave until its restart
  if (s_creds) return HOLD_BUSY;
  size_t sl = strlen(ssid), pl = strlen(pass);
  if (sl > EGPORTAL_SSID_MAX || pl > EGPORTAL_PASS_MAX) return HOLD_BAD;
  s_creds = (Creds*)malloc(sizeof(Creds));
  if (!s_creds) return HOLD_NO_MEMORY;
  memcpy(s_creds->ssid, ssid, sl + 1);
  memcpy(s_creds->pass, pass, pl + 1);
  return HOLD_OK;
}

const char* corium::Wifi::heldSsid() { return s_creds ? s_creds->ssid : ""; }

bool corium::Wifi::beginHeld() {
  if (!s_creds) return false;
  corium::Wifi::beginSaved(s_creds->ssid, s_creds->pass);
  corium::Wifi::dropHeld();
  return true;
}

void corium::Wifi::dropHeld() {
  free(s_creds);
  s_creds = nullptr;
}

// Join test

// RAM only, flash keeps the saved network. False: the SDK kept its old config
CORIUM_NODISCARD static bool begin_ram(const char* ssid, const char* pass) {
#ifdef ESP32
  WiFi.enableSTA(true);   // set_storage needs the radio up, wifi.mode 1 never started it
  esp_wifi_set_storage(WIFI_STORAGE_RAM);   // persistent() is read once, at the first mode()
#else
  WiFi.persistent(false);
#endif
  (void)WiFi.begin(ssid, pass);   // its status can be the old one, the config says
  Creds c;
  return sdk_creds(c) && !strcmp(c.ssid, ssid) && !strcmp(c.pass, pass);
}

// Write the running config to flash
CORIUM_NODISCARD static bool save_creds(const char* ssid, const char* pass) {
#ifdef ESP32
  (void)ssid; (void)pass;
  wifi_config_t c = {};
  if (esp_wifi_set_storage(WIFI_STORAGE_FLASH) != ESP_OK) return false;
  if (esp_wifi_get_config(WIFI_IF_STA, &c) != ESP_OK) return false;
  c.sta.bssid_set = 0;   // never a pin
  // idf 5 keeps a set equal to the held config out of flash
  wifi_config_t none = {};
  if (esp_wifi_set_config(WIFI_IF_STA, &none) != ESP_OK) return false;
  return esp_wifi_set_config(WIFI_IF_STA, &c) == ESP_OK;
#else
  // the core's save, no reconnect. get_config never fills threshold, a copy of it saved junk rssi that hid the AP
  WiFi.persistent(true);
  (void)WiFi.begin(ssid, pass, 0, nullptr, false);
  WiFi.persistent(false);
  struct station_config c;
  return wifi_station_get_config_default(&c) && !strncmp((const char*)c.ssid, ssid, sizeof(c.ssid))
         && !strncmp((const char*)c.password, pass, sizeof(c.password));
#endif
}

#ifdef ESP32
// Runs on the event task. A plain leave never overwrites a real reason
static void on_drop(arduino_event_t* e) {
  const wifi_event_sta_disconnected_t& d = e->event_info.wifi_sta_disconnected;
  // skip a drop from the previous network, queued before the test
  if (d.ssid_len && (d.ssid_len != strlen(s_test_ssid) || memcmp(d.ssid, s_test_ssid, d.ssid_len))) return;
  if (d.reason != WIFI_REASON_ASSOC_LEAVE || !s_reason) s_reason = d.reason;
}

// Status alone can't tell a wrong password, so use the disconnect reason
static uint8_t why(uint8_t reason) {
  switch (reason) {
    case 0:
    case WIFI_REASON_ASSOC_LEAVE:   return EGPortal::JOIN_NO_REPLY;   // begin()'s own leave
    case WIFI_REASON_NO_AP_FOUND:   return EGPortal::JOIN_NO_SSID;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_802_1X_AUTH_FAILED: return EGPortal::JOIN_BAD_PASS;
    default:                        return EGPortal::JOIN_REFUSED;
  }
}

// The status can stay stale for a while, the reason decides
static uint8_t join_result(uint32_t now) {
  uint8_t reason = s_reason;   // read before the status, the core sets the reason first
  wl_status_t st = WiFi.status();
  bool up = st == WL_CONNECTED;
  if (reason || !up) s_left = true;
  if (up && s_left) return EGPortal::JOIN_OK;
  uint8_t r = why(reason);
  if (r == EGPortal::JOIN_NO_SSID) return r;
  if (st == WL_CONNECT_FAILED && r != EGPortal::JOIN_NO_REPLY) return r;   // no retry left
  return s_join_due.due(now) ? r : EGPortal::JOIN_TESTING;
}

static uint8_t boot_fail() { return why(s_reason); }
#else
static uint8_t status_fail(wl_status_t st) {
  switch (st) {
    case WL_NO_SSID_AVAIL:  return EGPortal::JOIN_NO_SSID;
    case WL_WRONG_PASSWORD: return EGPortal::JOIN_BAD_PASS;
    case WL_CONNECT_FAILED: return EGPortal::JOIN_REFUSED;
    default:                return EGPortal::JOIN_NO_REPLY;
  }
}

static uint8_t join_result(uint32_t now) {
  wl_status_t st = WiFi.status();
  if (st != WL_CONNECTED) s_left = true;
  else if (s_left) return EGPortal::JOIN_OK;
  uint8_t r = status_fail(st);
  if (r == EGPortal::JOIN_NO_REPLY && !s_join_due.due(now)) return EGPortal::JOIN_TESTING;
  return r;
}

static uint8_t boot_fail() { return status_fail(WiFi.status()); }
#endif

static void watch_reason(const char* ssid) {
  strlcpy(s_test_ssid, ssid, sizeof(s_test_ssid));
#ifdef ESP32
  if (!s_hooked) WiFi.onEvent(on_drop, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);   // once
  s_hooked = true;
  s_reason = 0;
#endif
}

static void end_test() {
  corium::Wifi::dropHeld();
  free(s_back);
  s_back = nullptr;
  s_join_due.clear();
  WiFi.setAutoReconnect(true);   // esp32 storage stays RAM, only a save writes NVS
}

static PGM_P fail_text(uint8_t r) {
  switch (r) {
    case EGPortal::JOIN_NO_SSID:  return PSTR("network not found");
    case EGPortal::JOIN_BAD_PASS: return PSTR("password refused");
    case EGPortal::JOIN_REFUSED:  return W_REFUSED;
    case EGPortal::JOIN_NO_REPLY: return PSTR("no reply");
    case EGPortal::JOIN_NOT_SAVED: return PSTR("joined but not saved, try again");
    default:                      return nullptr;
  }
}

size_t corium::Wifi::lastTry(char* buf, size_t cap) {
  buf[0] = '\0';
  PGM_P t = fail_text(s_join);
  if (!t) return 0;
  s_join = EGPortal::JOIN_IDLE;
  char s[EGESC_GROW_MAX * WIFI_SSID_MAX + 1];
  egesc_html(s, sizeof(s), s_test_ssid);
  int n = snprintf_P(buf, cap, PSTR("<p>Last try on <b>%s</b>: %s.</p>"), s, t);
  if (n < 0 || (size_t)n >= cap) {
    buf[0] = '\0';
    return 0;
  }
  return (size_t)n;
}

static void test_failed(uint8_t r, uint32_t now) {
  if (r == EGPortal::JOIN_NO_REPLY) corium::Log::console(PSTR("WiFi: Join test: no reply in %u s"), (unsigned)(s_join_ms / 1000));
  else corium::Log::console(PSTR("WiFi: Join test: %s"), fail_text(r));
  // No erase. In AP mode this drops the STA again
  (void)WiFi.disconnect(corium::Wifi::ap, false);
  if (!s_back) {
    s_join = r;
    end_test();
    return;
  }
  s_back_on = begin_ram(s_back->ssid, s_back->pass);
  if (!s_back_on) corium::Log::console(PSTR("WiFi: Join test: going back to '%s' refused, trying again"), s_back->ssid);
  s_rebegin.set(now + BACK_RETRY_MS);
  s_fail = r;
  s_join = EGPortal::JOIN_BACK;
  s_join_due.set(now + JOIN_WAIT_MS);
}

static void test_joined() {
  bool saved = save_creds(s_creds->ssid, s_creds->pass);
  corium::Log::console(PSTR("WiFi: Join test: joined, creds %ssaved"), saved ? PSTR("") : PSTR("NOT "));
  if (saved) (void)corium::Fs::remove(WIFI_BACKUP_PATH);   // creds that just joined beat the old backup
  s_join = saved ? EGPortal::JOIN_OK : EGPortal::JOIN_NOT_SAVED;
  end_test();
}

// Leaves the radio as it is
static void stop_test() {
  if (!corium::Wifi::testing()) return;
  s_join = EGPortal::JOIN_IDLE;
  end_test();
}

bool corium::Wifi::testJoin(uint32_t ms) {
  if (!s_creds) return false;
  // the network to go back to
  if (!corium::Wifi::ap) {
    s_back = (Creds*)malloc(sizeof(Creds));
    if (!s_back) {
      corium::Wifi::dropHeld();   // else the next hold is refused
      return false;
    }
    if (!sdk_creds(*s_back)) {
      free(s_back);
      s_back = nullptr;
    }
  }
  watch_reason(s_creds->ssid);
  corium::Log::console(PSTR("WiFi: Join test '%s'"), s_test_ssid);
  s_left = !corium::Wifi::connectedRaw();
  // Already on it, begin() wouldn't report anything
  if (!s_left && s_back && !strcmp(s_back->ssid, s_creds->ssid) && !strcmp(s_back->pass, s_creds->pass)) {
    test_joined();
    return true;
  }
  WiFi.setAutoReconnect(false);
#ifdef ESP32
  if (!corium::Wifi::connectedRaw()) {
    (void)WiFi.disconnect(false, false);   // no new config while it's connecting
    s_reason = 0;
  }
#endif
  if (!begin_ram(s_creds->ssid, s_creds->pass)) {
    // still on the old one
    corium::Log::console(PSTR("WiFi: Join test: %s"), fail_text(EGPortal::JOIN_REFUSED));
    s_join = EGPortal::JOIN_REFUSED;
    end_test();
    return true;
  }
  uint32_t now = corium::fastMillis();
  s_join_ms = ms;
  s_rebegin.set(now + ms / 2);
  s_join_due.set(now + ms);
  s_join = EGPortal::JOIN_TESTING;
  return true;
}

bool corium::Wifi::testStep(uint32_t now) {
  if (s_join == EGPortal::JOIN_TESTING) {
    uint8_t r = join_result(now);
    if (r == EGPortal::JOIN_TESTING) {
      if (s_rebegin.due(now)) {
        s_rebegin.clear();
        (void)begin_ram(s_creds->ssid, s_creds->pass);   // same creds. on_drop() stops its leave hiding the reason
      }
      return true;
    }
    if (r == EGPortal::JOIN_OK) test_joined();
    else test_failed(r, now);
  } else if (s_join == EGPortal::JOIN_BACK) {
    if (!s_back_on && s_rebegin.due(now)) {
      s_back_on = begin_ram(s_back->ssid, s_back->pass);
      s_rebegin.set(now + BACK_RETRY_MS);
    }
    bool up = s_back_on && corium::Wifi::connectedRaw();
    if (!up && !s_join_due.due(now)) return true;
    if (!s_back_on) {
      // the SDK still holds the failed network, a boot loads the saved one
      corium::Log::console(PSTR("WiFi: Join test: can't go back to '%s', restarting"), s_back->ssid);
      corium::DeviceInfo::safeRestart(500);
    } else {
      corium::Log::console(PSTR("WiFi: Join test: back on '%s'%s"), s_back->ssid, up ? PSTR("") : PSTR(" failed"));
    }
    s_join = s_fail;
    end_test();
  }
  return corium::Wifi::testing();
}

uint8_t corium::Wifi::testState() { return s_join; }
bool corium::Wifi::testing() { return s_join == EGPortal::JOIN_TESTING || s_join == EGPortal::JOIN_BACK; }
const char* corium::Wifi::testSsid() { return s_test_ssid; }

static void reset_wifi_tx_power_default();
static void reset_wifi_country();
static void apply_wifi_phy_mode(uint8_t mode);

// Retries for a slow AP after a power blip
CORIUM_NODISCARD static bool join_saved_network() {
  bool associated = false;
  for (uint8_t attempt = 0; attempt <= JOIN_RETRIES && !associated && !corium::Wifi::offlineForced; attempt++) {
    if (attempt > 0) corium::Log::console(PSTR("WiFi: Retrying saved network (%u/" STR(JOIN_RETRIES) ")"), attempt);
    (void)WiFi.begin();                    // NVS creds; wait_wifi reads the status
    associated = wait_wifi(attempt == 0 ? JOIN_WAIT_MS : JOIN_RETRY_WAIT_MS);
  }
  return associated;
}

// One more try at the chip's own radio defaults, this boot only
CORIUM_NODISCARD static bool join_at_defaults() {
  bool tx  = corium::Prefs::getUInt("wifi", K_TX_POWER) != 0;
  bool cc  = corium::Prefs::getString("wifi", K_COUNTRY)[0] != '\0';
  bool phy = corium::Prefs::getUInt("wifi", K_PHY_MODE) != 0;
  if (!tx && !cc && !phy) return false;
  corium::Log::console(PSTR("WiFi: Retrying without wifi%s%s%s"), tx ? PSTR(" tx_power") : PSTR(""),
                       cc ? PSTR(" country") : PSTR(""), phy ? PSTR(" phy_mode") : PSTR(""));
  reset_wifi_tx_power_default();
  reset_wifi_country();
  apply_wifi_phy_mode(3);   // b/g/n, the chip's own
  (void)WiFi.begin();
  return wait_wifi(JOIN_WAIT_MS);
}

// Associated, but a new static config may not route anywhere
static void probe_new_static_config(bool static_on) {
  if (!static_on || !corium::Fs::exists(NET_BACKUP_PATH)) return;
  corium::Log::console(PSTR("WiFi: Probing reachability of new static config"));
  if (corium::Wifi::probeReachability()) {
    corium::Log::console(PSTR("WiFi: Static config probe OK"));
    return;
  }
  corium::Log::console(PSTR("WiFi: Static config probe failed, reverting"));
  if (corium::Wifi::restoreNetBackup()) {
    corium::DeviceInfo::safeRestart(500);
    return;
  }
  // a restart would boot the same config, the next boot tries again
  corium::Log::console(PSTR("WiFi: Revert not saved"));
  corium::Wifi::backupGraceDone = true;
}

// caller frees
static char* setup_portal(EGPortal* portal) {
  portal->setTitle(THING_NAME);
  const size_t cap = 256 + corium::Wifi::LAST_TRY_MAX;
  char* notice = (char*)malloc(cap);
  if (notice) {
    int n = snprintf_P(notice, cap,
      PSTR("<p style='margin:0 0 1em;background:#eef;padding:.6em .8em;"
           "border-radius:.3em;font-size:.85em;line-height:1.4'>"
           "After saving, find this device at <b>%s.local</b> on your network.</p>"),
      corium::DeviceInfo::hostname());
    if (n > 0 && (size_t)n < cap) corium::Wifi::lastTry(notice + n, cap - n);
    portal->setNotice(notice);
  }
  portal->onSave([](const char* ssid, const char* pw, void*) {
    if (corium::Wifi::holdCreds(ssid, pw) != corium::Wifi::HOLD_OK) return false;
    s_saved = true;
    return true;
  });
  portal->onReset([](void*) { s_reset = true; });
  // every page asks for the password, same as the web UI
  portal->setBasicAuth(FPSTR(W_ADMIN), corium::Prefs::getString("sys", corium::K_WEB_PASS), FPSTR(APP_NAME));
  portal->setAuthHelp(corium::AUTH_HELP);
  bool up = portal->begin(corium::DeviceInfo::hostname(), ap_key(true, true));
  reset_wifi_tx_power_default();   // after begin(), full power
  corium::Log::console(PSTR("WiFi: Setup portal %sup on AP %s"), up ? PSTR("") : PSTR("NOT "),
                       corium::DeviceInfo::hostname());
  return notice;
}

static void portal_restart() {
  if (s_reset) {
    corium::Log::console(PSTR("WiFi: Factory reset from setup portal"));
    corium::DeviceInfo::factoryReset();
  } else {
    corium::Log::console(PSTR("WiFi: Saved '%s', restarting to join"), corium::Wifi::heldSsid());
    corium::BootGuard::requestPortal();   // portal again next boot, offline builds too
    (void)corium::Wifi::saveBackupCreds();   // so a bad new network can go back to the old one
    (void)corium::Wifi::beginHeld();   // held since the save
  }
  corium::DeviceInfo::safeRestart(200);
}

// Let the page finish sending first. true = leaving
static bool leaving(corium::Deadline& leave, uint32_t now) {
  if (!s_reset && !s_saved) return false;
  if (!leave.armed()) leave.set(now + PAGE_OUT_MS);
  else if (leave.due(now)) portal_restart();
  return true;
}

// 10 min idle, or the offline cap
static bool portal_timed_out(uint32_t idle_ms, uint32_t now) {
  uint32_t max_s = corium::Wifi::downMaxS();
  return now - idle_ms >= PORTAL_RETRY_MS || (max_s && now - CORIUM_MS_START >= max_s * 1000UL);
}

// Saved AP is down, scan once a minute to see if it's back
static bool ap_back(EGPortal* portal, const char* ssid, uint32_t& scan_ms, uint32_t now) {
  if (portal->heard(ssid)) return true;
  if (now - scan_ms >= OUTAGE_SCAN_MS) {
    portal->kickScan();
    scan_ms = now;
  }
  return false;
}

static void portal_out(const char* ssid, bool back) {
  if (back) {
    corium::Log::console(PSTR("WiFi: %s back, restarting to join"), ssid);
  } else {
    corium::Log::console(PSTR("WiFi: Portal timeout, restarting to retry saved network"));
    if (corium::BootGuard::portalAsked()) corium::BootGuard::requestPortal();   // not joined since the save
  }
  if (corium::BootGuard::safeMode()) corium::BootGuard::scram();   // an automatic restart isn't a way out of safe mode
  corium::DeviceInfo::safeRestart(500);
}

// An Improv join ends the portal, its URL goes out the same pass. A late save still gets its page sent
static bool portal_stays() {
  if (corium::Wifi::offlineForced) return false;
  return s_join != EGPortal::JOIN_OK || s_saved || s_reset;
}

// Calling hasSavedCreds() in here would drop the AP. ssid null = first setup
static void run_portal(EGPortal* portal, const char* ssid) {
  uint32_t idle_ms = corium::fastMillis();
  uint32_t scan_ms = idle_ms;
  corium::Deadline leave;
  bool watch = ssid && !portal->heard(ssid);
  while (portal_stays()) {
    portal->loop();
    uint32_t now = corium::fastMillis();
    bool testing = corium::Wifi::testStep(now);   // before the poll, so Improv answers its end in AP_STA
    console.pollBoot();
    code_lost();
    corium::Clock::stampNow();   // so the restart keeps the time
    delay(portal->busy() ? 1 : 10);   // work waiting, back in 1 ms
    if (leaving(leave, now) || !ssid) continue;   // first setup, wait forever
    // A scan hops channel and a phone on the AP drops, so no scans with one on
    bool phone = WiFi.softAPgetStationNum() > 0;
    if (phone) idle_ms = scan_ms = now;
    if (testing) {   // never mid test
      scan_ms = now;
      continue;
    }
    bool back = watch && !phone && ap_back(portal, ssid, scan_ms, now);
    if (back || portal_timed_out(idle_ms, now)) portal_out(ssid, back);
  }
}

// true = a static IP set
static bool sta_up() {
  WiFi.mode(WIFI_STA);
  corium::Wifi::applyRuntimeNetPrefs();
  return corium::Wifi::applyStaticConfig();
}

static bool start_ap(bool use_code);
static uint32_t s_ap_seen = 0;   // the fallback AP's last client, or its start

#ifdef APP_OFFLINE_OK
static EGDnsAnswer* s_dns = nullptr;   // answers every name with the AP so the phone shows its popup
static const uint32_t DNS_POLL_MS = 200;

static void dns_up() {
  IPAddress ip = WiFi.softAPIP();
  s_dns = new (std::nothrow) EGDnsAnswer();
  if (s_dns && s_dns->begin(53, EGTcpAddr(ip[0], ip[1], ip[2], ip[3]))) return;
  delete s_dns;
  s_dns = nullptr;
  corium::Log::console(PSTR("WiFi: Hotspot DNS failed"));
}

static void dns_down() {
  if (!s_dns) return;
  s_dns->end();
  delete s_dns;
  s_dns = nullptr;
}
#endif

// Offline builds: own AP with the UI, and it keeps counting
static void fallback_ap() {
  corium::Log::console(PSTR("WiFi: Saved network failed, setup hotspot"));
  if (start_ap(true)) {
    corium::Wifi::go(corium::Wifi::HOTSPOT, JOIN_FAILED);
#ifdef APP_OFFLINE_OK
    dns_up();
#endif
  }
  s_ap_seen = corium::fastMillis();
}

bool corium::Wifi::apHeld(uint32_t now) {
  if (!corium::Wifi::OFFLINE_OK || s_state != HOTSPOT) return false;   // only those fall back
  if (WiFi.softAPgetStationNum() > 0) s_ap_seen = now;
  uint32_t mins = corium::Prefs::getUInt("wifi", corium::K_HS_HOLD);   // 0 = stays up
  if (mins == 0 || now - s_ap_seen < mins * 60000UL) return true;
  (void)WiFi.softAPdisconnect(true);
#ifdef APP_SETUP_CODE
  corium::SetupCode::release();
#endif
#ifdef APP_OFFLINE_OK
  dns_down();
#endif
  corium::Log::console(PSTR("WiFi: Hotspot off, nobody on it for %u min"), (unsigned)mins);
  go(OFFLINE, PSTR("hotspot idle"));
  return false;
}

// Turning the AP off can drop the link. On the 8266 a static IP set on the test's join never answers ARP
static bool rejoin() {
  bool static_on = sta_up();
  if (!corium::Wifi::connectedRaw()) (void)WiFi.begin();
  else if (static_on) {
    (void)WiFi.reconnect();
    // the old link still reads as up until it drops (esp32)
    uint32_t start = corium::fastMillis();
    while (WiFi.status() == WL_CONNECTED && corium::fastMillis() - start < LEAVE_WAIT_MS) {
      console.pollBoot();
      delay(10);
    }
  }
  return wait_wifi(JOIN_WAIT_MS);
}

CORIUM_NODISCARD static bool join_or_portal() {
  WiFi.mode(WIFI_STA);   // same as hasSavedCreds(), but keeps the creds for the portal
  Creds c;
  bool have_creds = sdk_creds(c);
  if (have_creds) {
    watch_reason(c.ssid);
    bool static_on = sta_up();
    if (join_saved_network() || (!corium::Wifi::offlineForced && join_at_defaults())) {
      probe_new_static_config(static_on);
      return true;
    }
    if (corium::Wifi::offlineForced) return false;
    corium::Log::console(PSTR("WiFi: Saved creds failed to associate (ssid=%s)"), s_test_ssid);
    stop_test();   // an Improv test from the boot console, else its creds stay held
    s_join = boot_fail();   // the pages say why
    if (restore_backup()) return true;
  }

  // Offline builds keep booting so it keeps counting. The boot after a portal save goes back to the portal
  if (corium::Wifi::OFFLINE_OK && have_creds && !corium::BootGuard::portalAsked()) {
    fallback_ap();
    return false;
  }

  auto* portal = new EGPortal();
  char* notice = setup_portal(portal);
  corium::Wifi::go(corium::Wifi::PORTAL, PSTR("portal"));
  run_portal(portal, have_creds ? c.ssid : nullptr);
  portal->end();
#ifdef APP_SETUP_CODE
  corium::SetupCode::release();
#endif
  delete portal;
  free(notice);
  if (corium::Wifi::offlineForced) {
    stop_test();
    WiFi.mode(WIFI_OFF);
    corium::Wifi::go(corium::Wifi::OFF, ST_OFFLINE);
    return false;
  }
  corium::Wifi::go(corium::Wifi::JOINING, PSTR("portal done"));
  return rejoin();
}

bool corium::Wifi::offlineNow() {
  if (s_state != JOINING && s_state != PORTAL) return false;
  corium::Wifi::offlineForced = true;
  return true;
}

// Own AP with the whole UI, no network
static bool start_ap(bool use_code) {
  WiFi.mode(WIFI_AP);
  corium::Wifi::applyRuntimeNetPrefs();
  // short or no password, the AP is open but the pages still ask
  const char* pass = ap_key(use_code, false);
  bool hide = corium::Prefs::getBool("wifi", K_AP_HIDE);
  if (!WiFi.softAP(corium::DeviceInfo::hostname(), pass, 1, hide)) {
    corium::Log::console(PSTR("WiFi: AP failed"));
#ifdef APP_SETUP_CODE
    corium::SetupCode::release();
#endif
    return false;
  }
  corium::Wifi::local_ip = WiFi.softAPIP();   // what the pages and screen show
  char ip[16];
  corium::Wifi::formatIP(ip, sizeof(ip));
  corium::Log::console(PSTR("WiFi: AP %s at %s (%s)"), corium::DeviceInfo::hostname(), ip,
                       !pass ? PSTR("open") : pass == web_key() ? PSTR("web password") : PSTR("setup code"));
  return true;
}

// Join a network instead of running the AP. Saved with the next commit
bool corium::Wifi::joinMode() { return corium::Prefs::put("wifi", K_MODE, "0"); }

bool corium::Wifi::offSet(const char* mod, const char* key) {
  if (strcmp_P(mod, PSTR("wifi")) || strcmp_P(key, K_MODE)) return false;
  return corium::Prefs::getUInt("wifi", K_MODE) == MODE_OFF;
}

// From hotspot or off mode, restart onto the network
bool corium::Wifi::keepJoined(uint32_t restart_ms) {
  if (corium::Prefs::getUInt("wifi", K_MODE) == 0) {
    if (!corium::Wifi::offlineForced && !corium::Wifi::ap) return true;   // on it already; the hotspot never started the net
  } else if (!joinMode() || !corium::Prefs::commit()) {
    corium::Prefs::revert("wifi");   // stays dirty, a later commit would write it
    corium::Log::console(PSTR("WiFi: Network settings not saved"));
    return false;
  }
  corium::Log::console(PSTR("WiFi: Moved to '%s', restarting"), s_test_ssid);
  corium::Lifecycle::requestRestart(corium::fastMillis(), restart_ms);
  return true;
}

bool corium::Wifi::portalAhead() {
  if (corium::Wifi::offlineForced || corium::Prefs::getUInt("wifi", K_MODE) != 0) return false;
  return !corium::Wifi::hasSavedCreds();
}

static void apply_strongest_ap();

// Portal and hotspot set their own state. A failed join without OFFLINE_OK restarts
static void join_end(bool up) {
  using namespace corium::Wifi;
  if (up) go(ONLINE, PSTR("joined"));
  else if (s_state != JOINING) return;
  else if (offlineForced) go(OFF, ST_OFFLINE);
  else if (OFFLINE_OK) go(OFFLINE, JOIN_FAILED);
}

bool corium::Wifi::connectOrPortal() {
  apply_strongest_ap();   // before any begin(), a portal save is built with it
  uint32_t mode = corium::Prefs::getUInt("wifi", K_MODE);
  if (mode == MODE_OFF || mode == MODE_AP) {
    corium::Wifi::offlineForced = true;
    if (mode == MODE_AP && start_ap(CODE_MODE2)) {
      go(AP_MODE, PSTR("wifi.mode"));
      return false;
    }
    if (mode == MODE_OFF) corium::Log::console(PSTR("WiFi: Off (wifi.mode)"));
    go(OFF, PSTR("wifi.mode"));
    return false;
  }
  go(JOINING, PSTR("boot"));
  bool up = join_or_portal();
  join_end(up);
  return up;
}

static_assert(corium::Wifi::TOPIC_CHANGED < CORIUM_TOPIC_APP, "Corium topics sit below CORIUM_TOPIC_APP");

// the one writer of Wifi::*
class WifiModule : public corium::Module {
public:
  const char* name() override { return PSTR("wifi"); }
  bool coreModule() override { return true; }
  uint8_t displayOrder() override { return 0; }
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsLoaded() override;
  void begin() override;
  void loop(unsigned long now) override;
};

static WifiModule wifimodule;
CORIUM_REGISTER_MODULE(wifimodule)

// Polled once a second, SDK event handlers cost the 8266 ~1.2 KB
void WifiModule::begin() {
  corium::Registry::every(this, 1000);
}

void WifiModule::loop(unsigned long now) {
#ifdef APP_OFFLINE_OK
  if (s_dns) {
    s_dns->poll();
    corium::Registry::dueIn(this, DNS_POLL_MS);
  }
#endif
  if (corium::Wifi::testing() && corium::Wifi::testStep(now)) corium::Registry::dueIn(this, TEST_STEP_MS);
  code_lost();
  if (corium::Wifi::look(now)) corium::Registry::emit(corium::Wifi::TOPIC_CHANGED);
  corium::Wifi::roam(now);
}

#define WIFI_SLEEP_DEFAULT "1"
// ms the radio stays awake for multicast after a beacon, idf 5 only, 0 = idf default
#ifndef CORIUM_MCAST_WAIT_MS
#define CORIUM_MCAST_WAIT_MS "100"
#endif
// minutes, 0 = never
#ifndef WIFI_DOWN_MAX_DEFAULT
#define WIFI_DOWN_MAX_DEFAULT "60"
#endif

static const corium::Pref WIFI_PREF_ITEMS[] PROGMEM = {
  {K_SLEEP,    nullptr, nullptr, WIFI_SLEEP_DEFAULT, nullptr, 0, 2,  0, corium::P_UINT,   corium::P_HIDDEN | corium::P_LOCAL},
  {K_TX_POWER, nullptr, nullptr, "0",                nullptr, 0, 20, 0, corium::P_UINT,   corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
  {K_COUNTRY,  nullptr, nullptr, "",                 nullptr, 0, 0,  3, corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
  {K_PHY_MODE, nullptr, nullptr, "0",                nullptr, 0, 3,  0, corium::P_UINT,   corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
#if ESP_ARDUINO_VERSION_MAJOR >= 3 && CORIUM_RADIO_AFTER_PREFS
  {K_MCAST_WAIT, nullptr, nullptr, CORIUM_MCAST_WAIT_MS, nullptr, 0, 500, 0, corium::P_UINT, corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
#endif
  {K_MODE,     nullptr, nullptr, "0",                nullptr, 0, 2,  0, corium::P_UINT,   corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
  {K_AP_HIDE,  nullptr, nullptr, "0",                nullptr, 0, 0,  0, corium::P_BOOL,   corium::P_HIDDEN | corium::P_LOCAL | corium::P_REBOOT},
  {K_DOWN_MAX, nullptr, nullptr, WIFI_DOWN_MAX_DEFAULT, nullptr, 0, 1440, 0, corium::P_UINT, corium::P_HIDDEN | corium::P_LOCAL},
  {corium::K_ROAM, nullptr, nullptr, "1",            nullptr, 0, 0,  0, corium::P_BOOL,   corium::P_HIDDEN | corium::P_LOCAL},
#ifdef APP_OFFLINE_OK
  {corium::K_HS_HOLD, nullptr, nullptr, "10",        nullptr, 0, 1440, 0, corium::P_UINT, corium::P_HIDDEN | corium::P_LOCAL},
#endif
#ifdef APP_SETUP_CODE
  SETUP_CODE_ROW,
#endif
};

static const corium::PrefGroup WIFI_PREF_GROUP PROGMEM = {
  "wifi", "Wi-Fi", 1,
  WIFI_PREF_ITEMS,
  sizeof(WIFI_PREF_ITEMS) / sizeof(WIFI_PREF_ITEMS[0]),
};

const corium::PrefGroup* WifiModule::prefsGroup() { return &WIFI_PREF_GROUP; }

uint32_t corium::Wifi::downMaxS() { return corium::Prefs::getUInt("wifi", K_DOWN_MAX) * 60UL; }

static int8_t s_rx_sleep = -1;   // set by the receiver, wins over the pref

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static uint32_t s_mcast_wait_us;   // 0 = the idf's own
// esp_wifi_init() sets the default before esp_wifi_init_internal() copies it: wrapped (-Wl,--wrap)
extern "C" void __real_esp_wifi_set_sleep_wait_broadcast_data_time(uint32_t time);
extern "C" void __wrap_esp_wifi_set_sleep_wait_broadcast_data_time(uint32_t us) {
  __real_esp_wifi_set_sleep_wait_broadcast_data_time(s_mcast_wait_us ? s_mcast_wait_us : us);
}
#endif

void corium::Wifi::applySleep() {
  // Apply it every time, the SDK keeps it in NVS
  bool rx = s_rx_sleep >= 0;
  uint8_t mode = rx ? (uint8_t)s_rx_sleep : (uint8_t)corium::Prefs::getUInt("wifi", K_SLEEP);
#ifdef ESP8266
  switch (mode) {
    case 0:  WiFi.setSleepMode(WIFI_LIGHT_SLEEP); break;
    case 2:  WiFi.setSleepMode(WIFI_NONE_SLEEP);  break;
    case 1:
    default: WiFi.setSleepMode(WIFI_MODEM_SLEEP); break;
  }
#else
  switch (mode) {
    case 0:  WiFi.setSleep(WIFI_PS_MAX_MODEM); break;
    case 2:  WiFi.setSleep(WIFI_PS_NONE);      break;
    case 1:
    default: WiFi.setSleep(WIFI_PS_MIN_MODEM); break;
  }
#endif
}

#define WIFI_TX_POWER_MIN_DBM 2

static void apply_wifi_tx_power(uint8_t dBm) {
  if (dBm == 0) return;   // 0 = leave at default (full)
  if (dBm < WIFI_TX_POWER_MIN_DBM) {
    corium::Log::console(PSTR("WiFi: tx_power %u too low, using %u dBm"), dBm, WIFI_TX_POWER_MIN_DBM);
    dBm = WIFI_TX_POWER_MIN_DBM;
  }
#ifdef ESP8266
  WiFi.setOutputPower((float)dBm);
#else
  esp_wifi_set_max_tx_power((int8_t)(dBm * 4));   // quarter dBm
#endif
}

static void reset_wifi_tx_power_default() {
#ifdef ESP8266
  WiFi.setOutputPower(20.5f);
#else
  esp_wifi_set_max_tx_power(80);   // 20 dBm
#endif
}

#ifdef ESP8266
// esp32 knows its own channels per country
static uint8_t country_chans(const char* code) {
  if (!strncasecmp_P(code, PSTR("US"), 2) || !strncasecmp_P(code, PSTR("CA"), 2)) return 11;
  if (!strncasecmp_P(code, PSTR("JP"), 2)) return 14;
  return 13;
}
#endif

// Back to the SDK default on both chips, CN 1-13 then the AP's once joined
static void reset_wifi_country() {
#ifdef ESP8266
  wifi_country_t c = {0};
  memcpy_P(c.cc, PSTR("CN"), 2);
  c.schan  = 1;
  c.nchan  = 13;
  c.policy = WIFI_COUNTRY_POLICY_AUTO;
  wifi_set_country(&c);
#else
  esp_wifi_set_country_code("CN", true);
#endif
}

static void apply_wifi_country(const char* code) {
  if (!code || !code[0]) return;
#ifdef ESP8266
  wifi_country_t c = {0};
  memcpy(c.cc, code, strnlen(code, sizeof(c.cc)));   // "USA" fills it, no NUL
  c.schan  = 1;
  c.nchan  = country_chans(code);
  c.policy = WIFI_COUNTRY_POLICY_MANUAL;
  wifi_set_country(&c);
#else
  esp_wifi_set_country_code(code, true);
#endif
}

static void apply_wifi_phy_mode(uint8_t mode) {
  if (mode == 0) return;
#ifdef ESP8266
  WiFiPhyMode_t m;
  switch (mode) {
    case 1:  m = WIFI_PHY_MODE_11B; break;
    case 2:  m = WIFI_PHY_MODE_11G; break;
    case 3:  m = WIFI_PHY_MODE_11N; break;
    default: return;
  }
  WiFi.setPhyMode(m);
#else
  uint8_t mask;
  switch (mode) {
    case 1:  mask = WIFI_PROTOCOL_11B; break;
    case 2:  mask = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G; break;
    case 3:  mask = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N; break;
    default: return;
  }
  esp_wifi_set_protocol(WIFI_IF_STA, mask);
#endif
}

// By default esp32 joins the first AP it hears. begin() takes the stored config
static void apply_strongest_ap() {
#ifdef ESP32
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  wifi_config_t c;
  if (esp_wifi_get_config(WIFI_IF_STA, &c) != ESP_OK) return;
  if (c.sta.scan_method == WIFI_ALL_CHANNEL_SCAN && c.sta.sort_method == WIFI_CONNECT_AP_BY_SIGNAL) return;
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  (void)esp_wifi_set_config(WIFI_IF_STA, &c);
#endif
}

void WifiModule::onPrefsLoaded() {
#if CORIUM_RADIO_AFTER_PREFS
  static bool s_radio;
  if (!s_radio) {   // the boot load, a later save never switches the mode
    s_radio = true;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    s_mcast_wait_us = corium::Prefs::getUInt("wifi", K_MCAST_WAIT) * 1000UL;
#endif
    corium::Wifi::staMode(corium::DeviceInfo::hostname());
  }
#endif
  // the rest needs WiFi.mode() first
  corium::Wifi::applySleep();
}

void corium::Wifi::rxSleep(int8_t mode) {
  s_rx_sleep = mode;
  corium::Wifi::applySleep();
}

void corium::Wifi::reconnect() { WiFi.reconnect(); }

// The sdk's own config, RAM only: a restart forgets it
bool corium::Wifi::pinBssid(const uint8_t* b, uint8_t ch) {
#ifdef ESP8266
  struct station_config c;
  if (!wifi_station_get_config(&c)) return false;
  c.bssid_set = b != nullptr;
  if (b) memcpy(c.bssid, b, 6);
  c.threshold.rssi = -127;   // get_config leaves threshold empty
  c.threshold.authmode = c.password[0] ? AUTH_WPA_PSK : AUTH_OPEN;
  ETS_UART_INTR_DISABLE();
  bool ok = wifi_station_set_config_current(&c);
  ETS_UART_INTR_ENABLE();
  if (!ok || !WiFi.reconnect()) return false;
  if (ch) wifi_set_channel(ch);   // sdk has no channel in its config
  return true;
#else
  wifi_config_t c;
  if (esp_wifi_get_config(WIFI_IF_STA, &c) != ESP_OK) return false;
  c.sta.bssid_set = b != nullptr;
  if (b) memcpy(c.sta.bssid, b, 6);
  c.sta.channel = ch;
  if (!corium::Wifi::connectedRaw()) (void)WiFi.disconnect(false, false);   // as testJoin
  (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);   // before the set, else it reaches NVS
  return esp_wifi_set_config(WIFI_IF_STA, &c) == ESP_OK && WiFi.reconnect();
#endif
}

void corium::Wifi::applyRuntimeNetPrefs() {
  apply_wifi_tx_power((uint8_t)corium::Prefs::getUInt  ("wifi", K_TX_POWER));
  apply_wifi_country (         corium::Prefs::getString("wifi", K_COUNTRY));
  apply_wifi_phy_mode((uint8_t)corium::Prefs::getUInt  ("wifi", K_PHY_MODE));
  apply_strongest_ap();
}

int corium::Wifi::txPowerQdbm() {
#ifdef ESP8266
  uint8_t dBm = (uint8_t)corium::Prefs::getUInt("wifi", K_TX_POWER);
  if (dBm == 0) return 82;   // core default 20.5 dBm
  if (dBm < WIFI_TX_POWER_MIN_DBM) dBm = WIFI_TX_POWER_MIN_DBM;
  return (int)dBm * 4;
#else
  int8_t q = 0;
  if (esp_wifi_get_max_tx_power(&q) != ESP_OK) return -1;
  return (int)q;
#endif
}

const char* corium::Wifi::phyModeStr() {
#ifdef ESP8266
  switch (WiFi.getPhyMode()) {
    case WIFI_PHY_MODE_11B: return PSTR("11b");
    case WIFI_PHY_MODE_11G: return PSTR("11g");
    case WIFI_PHY_MODE_11N: return PSTR("11n");
    default:                return PSTR("?");
  }
#else
  uint8_t mask = 0;
  if (esp_wifi_get_protocol(WIFI_IF_STA, &mask) != ESP_OK) return PSTR("?");
  if (mask & WIFI_PROTOCOL_11N) return PSTR("11n");
  if (mask & WIFI_PROTOCOL_11G) return PSTR("11g");
  if (mask & WIFI_PROTOCOL_11B) return PSTR("11b");
  return PSTR("?");
#endif
}

const char* corium::Wifi::sleepModeStr() {
#ifdef ESP8266
  switch (WiFi.getSleepMode()) {
    case WIFI_NONE_SLEEP:  return PSTR("None");
    case WIFI_LIGHT_SLEEP: return PSTR("Light");
    case WIFI_MODEM_SLEEP: return PSTR("Modem");
    default:               return PSTR("?");
  }
#else
  return WiFi.getSleep() ? PSTR("Modem") : PSTR("None");
#endif
}
