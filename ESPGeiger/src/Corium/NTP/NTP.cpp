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
#include "Corium/System/Spread.h"
#include "Corium/System/Tz.h"
#if defined(NTP_DRIFT_LOG) && defined(ESP32) && !defined(NTP_CHIP_TEMP)
#include "Corium/System/DeviceInfo.h"
#define NTP_CHIP_TEMP corium::DeviceInfo::chipTempC()
#endif

corium::NTP_Client ntpclient = corium::NTP_Client();
CORIUM_REGISTER_MODULE(ntpclient)
#if defined(DISABLE_NTP)
// no sntp, nothing to gate
#undef CORIUM_NTP_GATE
#define CORIUM_NTP_GATE 0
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

// 8266 delay before the first poll, 0 to this, new each boot. 0 = at once
#ifndef NTP_STARTUP_SPREAD_MS
#define NTP_STARTUP_SPREAD_MS 5000
#endif

// Hours between polls, no less
#ifndef NTP_MIN_GAP_H
#define NTP_MIN_GAP_H 1
#endif

// each chip adds 0 to 1/2^this of the gap, so a site's boards don't poll together
#ifndef NTP_SPREAD_SHIFT
#define NTP_SPREAD_SHIFT 6
#endif

static uint32_t gap_h(const corium::Drift& d) { return std::max<uint32_t>(1u << d.level, NTP_MIN_GAP_H); }

#ifndef DISABLE_NTP
// Never less than the hours
static uint32_t gap_ms(const corium::Drift& d) {
  const uint32_t gap = gap_h(d) * corium::Drift::HOUR_MS;
  return gap + corium::spread(PSTR("ntp"), gap >> NTP_SPREAD_SHIFT);
}
#endif

#if !defined(ESP8266) && !defined(DISABLE_NTP)
// The sdk polls every 3 h until told, set before the first poll and on each level
static void set_gap(const corium::Drift& d) { esp_sntp_set_sync_interval(gap_ms(d)); }
#endif

#ifndef DISABLE_NTP
// The sync's epoch and millis(), taken together
static void note(uint32_t sec, uint32_t us) {
  if (!s_synced.load(std::memory_order_acquire)) s_stamp = {sec, (uint32_t)millis(), (uint16_t)(us / 1000)};
  s_synced.store(true, std::memory_order_release);
  corium::Registry::post(&ntpclient);
}
#endif

#if CORIUM_NTP_GATE
static std::atomic<bool> s_bad{false};

// lwIP's side, the loop says so and asks again
static void refuse() {
  s_bad.store(true, std::memory_order_release);
  corium::Registry::post(&ntpclient);
}
#endif

#if !defined(ESP8266) && CORIUM_NTP_GATE   // the host tests take this one
// sdk's weak one sets the clock, then calls back. No smooth or status here
extern "C" void sntp_sync_time(struct timeval* tv) {
  if (!corium::Clock::plausible(tv->tv_sec)) {
    refuse();
    return;
  }
  settimeofday(tv, nullptr);
  note((uint32_t)tv->tv_sec, (uint32_t)tv->tv_usec);
}
#endif

#ifdef ESP8266
#if CORIUM_NTP_GATE && !defined(CORIUM_NTP_WRAP)
#error "8266 env needs ${ntp_gate.build_flags}, without --wrap the gate is silently off"
#endif
// -Wl,--wrap, lwIP has no hook. Only its own call (tz 0xFeedC0de) is gated
extern "C" int __real_settimeofday(const struct timeval* tv, const struct timezone* tz);   // NOLINT(reserved-name)
extern "C" int __wrap_settimeofday(const struct timeval* tv, const struct timezone* tz) {   // NOLINT(reserved-name)
#if CORIUM_NTP_GATE
  if (tz == (const struct timezone*)0xFeedC0de && !corium::Clock::plausible(tv->tv_sec)) {
    if (tv->tv_sec) refuse();   // lwIP's own call at init has no time
    return 0;
  }
#endif
  return __real_settimeofday(tv, tz);
}
#endif

#if defined(ESP8266) && !defined(DISABLE_NTP)
// lwIP asks when it sets the next poll, the weak one says 1 h
extern "C" uint32_t sntp_update_delay_MS_rfc_not_less_than_15000() {
  return gap_ms(ntpclient.drift);
}

// and before the first, weak one says 0. esp32 lwIP waits 0 to 5 s the same
extern "C" uint32_t sntp_startup_delay_MS_rfc_not_less_than_60000() {
  return corium::scatter(NTP_STARTUP_SPREAD_MS);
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
  if (corium::Tz::set(posix)) return;
  corium::Log::console(PSTR("NTP: Timezone rule refused, using UTC"));
  (void)corium::Tz::set("");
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
#ifdef ESP8266
  // An RTC's settimeofday fires this too, hence the from_sntp check
  settimeofday_cb([](bool from_sntp){
    struct timeval tv;
    gettimeofday(&tv, nullptr);   // runs after the set
    const uint32_t sec = (uint32_t)tv.tv_sec;
    if (!from_sntp || (!CORIUM_NTP_GATE && sec < corium::Clock::MIN_EPOCH)) return;  // SDK fires once before sync
    note(sec, (uint32_t)tv.tv_usec);
  });

  configTime(0, 0, server);   // sntp only, no zone
#else
#if !CORIUM_NTP_GATE
  // Runs on the tcpip task, never wait here
  sntp_set_time_sync_notification_cb([](struct timeval *t){
    if (!t || t->tv_sec < corium::Clock::MIN_EPOCH) return;
    note((uint32_t)t->tv_sec, (uint32_t)t->tv_usec);
  });
#endif
  set_gap(drift);
  start_sntp(server);
#endif
#endif
  set_tz(posix_tz());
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
#if !defined(ESP8266) && !defined(DISABLE_NTP)
  set_gap(d);
#endif
}

#ifdef NTP_DRIFT_LOG
// Rig only: the miss, the learned ppb and the die temp where there is one
static void drift_line(const corium::Drift& d) {
#ifdef NTP_CHIP_TEMP
  const float t = NTP_CHIP_TEMP;
  if (!isnan(t)) {
    const int c = (int)lroundf(t * 10);
    corium::Log::console(PSTR("NTP: Off %d ms, %d ppb, %s%d.%d C"), (int)d.miss, (int)d.ppb, c < 0 ? "-" : "",
                         abs(c) / 10, abs(c) % 10);
    return;
  }
#endif
  corium::Log::console(PSTR("NTP: Off %d ms, %d ppb"), (int)d.miss, (int)d.ppb);
}
#endif

// posted on each sync, else every LOOP_MS: resyncs, drift
void corium::NTP_Client::loop(unsigned long now) {
  if (s_synced.load(std::memory_order_acquire)) {
    const SyncStamp st = s_stamp;
    s_synced.store(false, std::memory_order_release);
    if (corium::Clock::onSync()) corium::Log::console(PSTR("NTP: Synched"));
    const uint8_t was = drift.level;
    drift.sync(st.sec, st.ms, st.at);
#ifdef NTP_DRIFT_LOG
    drift_line(drift);
#endif
    if (drift.stepped) corium::Clock::requestResync();   // lwIP has the old gap armed already
    if (drift.level != was) report(drift);
  }
#if CORIUM_NTP_GATE
  if (s_bad.load(std::memory_order_acquire)) {
    s_bad.store(false, std::memory_order_release);   // no exchange on the lx106
    if (!corium::Clock::resync) corium::Log::console(PSTR("NTP: Bad time refused"));   // once a resync
    corium::Clock::requestResync();
  }
#endif
  if (corium::Clock::resyncDue(now)) setup();
  if (corium::Clock::synced) {
    const int32_t ms = drift.tick(millis());
    if (ms) corium::Clock::nudge(ms);
    corium::Clock::refreshTzOffsetMin();
  }
}
