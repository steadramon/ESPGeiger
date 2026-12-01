/*
  NTP.cpp - functions to handle NTP

  Copyright (C) 2023 @steadramon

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
#include <algorithm>
#include <atomic>
#include <time.h>
#include <sys/time.h>
#include <EGTimeZone.h>
#include "NTP.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/Clock.h"

corium::NTP_Client ntpclient = corium::NTP_Client();
CORIUM_REGISTER_MODULE(ntpclient)
#if defined(DISABLE_NTP)
// no sntp
#elif defined(ESP32)
#include <esp_arduino_version.h>
#if ESP_ARDUINO_VERSION_MAJOR >= 3
#include <esp_sntp.h>
#include <esp_netif.h>

// esp_sntp_* hop to lwIP's thread themselves, so not from it
static void start_sntp(const char* server) {
  esp_netif_init();   // brings up lwIP's thread like configTime does, only once
  if (esp_sntp_enabled()) esp_sntp_stop();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, server);
  esp_sntp_init();
}
#else
#include "sntp.h"
#include <esp_netif.h>
#include <lwip/tcpip.h>

// Same as configTime() but without the lock. Runs on lwIP's thread, s_server outlives the call
static void sntp_start(void* server) {
  if (sntp_enabled()) sntp_stop();
  sntp_setoperatingmode(SNTP_OPMODE_POLL);
  sntp_setservername(0, (char*)server);
  sntp_init();
}

static void start_sntp(const char* server) {
  esp_netif_init();   // brings up lwIP's thread like configTime does, only once
  tcpip_callback(sntp_start, (void*)server);
}
#endif

#elif !defined(ESP8266)
static void start_sntp(const char*) {}   // host build has no lwIP thread
#endif

#ifndef DISABLE_NTP
CORIUM_PSTR(NT_L_SRV, "NTP server");
#endif
CORIUM_PSTR(NT_L_TZ,  "Timezone");
CORIUM_PSTR(NT_H_TZ,  "Olson name or POSIX rule");
CORIUM_PSTR(NT_P_TZ,  "[A-Za-z0-9/_+\\-,.:<>]+");

static const corium::Pref NTP_PREF_ITEMS[] PROGMEM = {
#ifndef DISABLE_NTP
  {corium::K_SERVER, NT_L_SRV, nullptr,  NTP_SERVER, corium::P_HOST, 0, 0, CORIUM_HOST_MAX, corium::P_STRING, corium::P_ADVANCED},
#endif
  {corium::K_TZ,     NT_L_TZ,  NT_H_TZ,  NTP_TZ,     NT_P_TZ,   0, 0, NTP_TZ_MAX, corium::P_STRING, 0},
};

#ifndef DISABLE_NTP
// sntp keeps the pointer, and a prefs save frees the pref's own string
static char s_server[CORIUM_HOST_MAX + 1];
#endif
// sntp sets, the loop applies. Stamp written only while s_synced is false
struct SyncStamp { uint32_t sec; uint32_t at; uint16_t ms; };
static SyncStamp s_stamp;
static std::atomic<bool> s_synced{false};

// Hours between polls, no less. The esp32 sdk's own is 3, so it is never asked for faster
#ifndef NTP_MIN_GAP_H
#ifdef ESP32
#define NTP_MIN_GAP_H 3
#else
#define NTP_MIN_GAP_H 1
#endif
#endif

static uint32_t gap_h(const corium::Drift& d) { return std::max<uint32_t>(1u << d.level, NTP_MIN_GAP_H); }

#ifndef DISABLE_NTP
// The sync's epoch and millis(), taken together
static void note(uint32_t sec, uint32_t us) {
  if (!s_synced.load(std::memory_order_acquire)) s_stamp = {sec, (uint32_t)millis(), (uint16_t)(us / 1000)};
  s_synced.store(true, std::memory_order_release);
  corium::Registry::post(&ntpclient);
}
#endif

#if defined(ESP8266) && !defined(DISABLE_NTP)
// lwIP asks when it sets the next poll, the weak one says 1 h
extern "C" uint32_t sntp_update_delay_MS_rfc_not_less_than_15000() {
  return ntpclient.drift.gapMs();
}
#endif

static const corium::PrefGroup NTP_PREF_GROUP PROGMEM = {
  "ntp", "NTP", 1,
  NTP_PREF_ITEMS,
  sizeof(NTP_PREF_ITEMS) / sizeof(NTP_PREF_ITEMS[0]),
};

const corium::PrefGroup* corium::NTP_Client::prefsGroup() { return &NTP_PREF_GROUP; }

// legacy import
static const corium::LegacyAlias NTP_LEGACY[] PROGMEM = {
#ifndef DISABLE_NTP
  {"srv", "server"},
#endif
  {"tz",  "tz"},
  {},
};
corium::LegacyRows corium::NTP_Client::legacyAliases() { return NTP_LEGACY; }

corium::NTP_Client::NTP_Client() {
}

void corium::NTP_Client::begin() {
  setup();
  corium::Registry::every(this, LOOP_MS);
}

static const char* posix_tz() {
  const char* tz = corium::Prefs::getString("ntp", corium::K_TZ);
  if (tz[0] == '\0') tz = NTP_TZ;
  const char* posix = EGTimeZone::rule(tz);
  if (posix) return posix;
  corium::Log::console(PSTR("NTP: Timezone '%s' not known, using UTC"), tz);
  return PSTR("UTC0");
}

static void set_tz(const char* posix) {
#ifdef ESP8266
  setTZ(posix);   // copies from flash
#else
  setenv("TZ", posix, 1);
  tzset();
#endif
}

// Runs before the modules begin, so a kept, RTC or browser clock shows local time with or without wifi
void corium::NTP_Client::onPrefsLoaded() {
  set_tz(posix_tz());
}

void corium::NTP_Client::setup()
{
#ifndef DISABLE_NTP
  const char* server = corium::Prefs::getString("ntp", corium::K_SERVER);
  if (server[0] == '\0') server = NTP_SERVER;
  if (strcmp(s_server, server) != 0) strlcpy(s_server, server, sizeof(s_server));
  server = s_server;

  corium::Log::console(PSTR("NTP: Starting ... %s"), server);
  const char *posix = posix_tz();
#ifdef ESP8266
  // An RTC's settimeofday fires this too, hence the from_sntp check
  settimeofday_cb([](bool from_sntp){
    struct timeval tv;
    gettimeofday(&tv, nullptr);   // runs after the set
    const uint32_t sec = (uint32_t)tv.tv_sec;
    if (!from_sntp || sec < corium::Clock::MIN_EPOCH) return;  // SDK fires once before sync
    note(sec, (uint32_t)tv.tv_usec);
  });

  configTime(posix, server);
#else
  // Runs on the tcpip task, never wait here
  sntp_set_time_sync_notification_cb([](struct timeval *t){
    if (!t || t->tv_sec < corium::Clock::MIN_EPOCH) return;
    note((uint32_t)t->tv_sec, (uint32_t)t->tv_usec);
  });
  start_sntp(server);
  set_tz(posix);
#endif
#endif
}

void corium::NTP_Client::onPrefsSaved() {
  setup();
}

// The level moved, tell the log and the sdk
static void report(const corium::Drift& d) {
  const uint32_t tenths = (d.ppb < 0 ? -d.ppb : d.ppb) / 100;
  const char* word = tenths ? d.ppb > 0 ? " slow" : " fast" : "";
  corium::Log::console(PSTR("NTP: Clock %u.%u ppm%s, next in %u h"), (unsigned)(tenths / 10), (unsigned)(tenths % 10),
                       word, (unsigned)gap_h(d));
#if defined(ESP32) && !defined(DISABLE_NTP)
  esp_sntp_set_sync_interval(gap_h(d) * corium::Drift::HOUR_MS);
#endif
}

// posted on each sync, else every LOOP_MS: resyncs, drift
void corium::NTP_Client::loop(unsigned long now) {
  if (s_synced.load(std::memory_order_acquire)) {
    const SyncStamp st = s_stamp;
    s_synced.store(false, std::memory_order_release);
    if (corium::Clock::onSync()) corium::Log::console(PSTR("NTP: Synched"));
    const uint8_t was = drift.level;
    drift.sync(st.sec, st.ms, st.at);
#ifdef NTP_DRIFT_LOG
    corium::Log::console(PSTR("NTP: Off %d ms, %d ppb"), (int)drift.miss, (int)drift.ppb);
#endif
    if (drift.stepped) corium::Clock::requestResync();   // lwIP has the old gap armed already
    if (drift.level != was) report(drift);
  }
  if (corium::Clock::resyncDue(now)) setup();
  if (corium::Clock::synced) {
    const int32_t ms = drift.tick(millis());
    if (ms) corium::Clock::nudge(ms);
    corium::Clock::refreshTzOffsetMin();
  }
}
