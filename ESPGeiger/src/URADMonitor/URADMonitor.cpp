/*
  URADMonitor.cpp - uRADMonitor upload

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
#include "GeigerInput/GeigerInput.h"
// not on a test build
#if defined(URADMONITOROUT) && !GEIGER_IS_TEST(GEIGER_TYPE)
#include "URADMonitor.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Registry.h"
#include "Corium/Util/Scratch.h"
#include "Corium/Util/Words.h"
#include "Corium/System/Clock.h"
#include "Counter/CounterUpload.h"
#include "Counter/Counter.h"
#include "Counter/CounterMaths.h"
#include "Counter/Tube.h"
#include "App/AppKeys.h"
#include "App/FeatureBits.h"
#include "App/MeasureIds.h"
#include "Corium/Measure/Measure.h"
#include <EGFormat.h>
#include <math.h>

URADMonitor uradmon;
CORIUM_REGISTER_FEATURE(uradmon, FEAT_URADMON)

// same keys as the first one, boards keep what they saved then
CORIUM_PSTR(K_USER_ID,   "user_id");
CORIUM_PSTR(K_USER_HASH, "user_hash");
CORIUM_PSTR(K_DEVICE_ID, "device_id");

CORIUM_PSTR(UR_H_EN,  "Upload to uRADMonitor");
CORIUM_PSTR(UR_L_UID, "User ID");
CORIUM_PSTR(UR_H_UID, "From the uRADMonitor dashboard");
CORIUM_PSTR(UR_L_KEY, "User key");
CORIUM_PSTR(UR_H_KEY, "From the uRADMonitor dashboard");
CORIUM_PSTR(UR_L_DID, "Device ID");
CORIUM_PSTR(UR_H_DID, "Leave empty to get one from uRADMonitor, or enter your existing ID (8 hex characters).");
CORIUM_PSTR(UR_P_DID, "[0-9A-Fa-f]{8}");

CORIUM_PSTR(UR_X_UID, "X-User-id");
CORIUM_PSTR(UR_X_KEY, "X-User-hash");
CORIUM_PSTR(UR_X_DID, "X-Device-id");

#define UR_UID_MAX  16
#define UR_KEY_MAX  64

static const corium::Pref UR_PREF_ITEMS[] PROGMEM = {
  {EG_K_SEND,     EG_L_EN,  UR_H_EN,  "0", nullptr,  0, 0, 0, corium::P_BOOL, 0},
  {K_USER_ID,     UR_L_UID, UR_H_UID, "",  nullptr,  0, 0, UR_UID_MAX, corium::P_STRING, 0},
  {K_USER_HASH,   UR_L_KEY, UR_H_KEY, "",  nullptr,  0, 0, UR_KEY_MAX, corium::P_STRING, corium::P_SENSITIVE},
  {K_DEVICE_ID,   UR_L_DID, UR_H_DID, "",  UR_P_DID, 0, 0, URADMON_ID_LEN, corium::P_STRING, corium::P_LOCAL | corium::P_ADVANCED},
  {EG_K_INTERVAL, EG_L_INT, EG_H_INT, STR(URADMON_INTERVAL), nullptr, URADMON_INTERVAL_MIN, URADMON_INTERVAL_MAX, 0, corium::P_UINT, corium::P_ADVANCED},
};

static const corium::PrefGroup UR_PREF_GROUP PROGMEM = {
  "uradmon", "uRADMonitor", 1,
  UR_PREF_ITEMS,
  sizeof(UR_PREF_ITEMS) / sizeof(UR_PREF_ITEMS[0]),
  corium::P_CAT_UPLOAD, EG_K_SEND, 0,
};

const corium::PrefGroup* URADMonitor::prefsGroup() { return &UR_PREF_GROUP; }

// by counter.tube, ids from their detectors.h
static const uint8_t UR_TUBES[] PROGMEM = {
  0,    // Other
  1,    // SBM-20
  3,    // SBM-19
  9,    // SBM-21
  7,    // STS-5
  6,    // SI-22G
  14,   // J305
  0,    // J321
  15,   // M4011
  4,    // LND 712
  0,    // VacuTec 70 013
  0,    // RD003
};
static_assert(sizeof(UR_TUBES) == Tube::COUNT, "a uRADMonitor id for each tube");

uint8_t uradmon_tube(uint8_t tube) {
  return tube < Tube::COUNT ? pgm_read_byte(&UR_TUBES[tube]) : 0;
}

// {"setid":"13000ABC"}
bool uradmon_setid(const char* r, char* out) {
  const char* p = strstr_P(r, PSTR("\"setid\":\""));
  if (!p) return false;
  p += 9;
  for (uint8_t i = 0; i < URADMON_ID_LEN; i++) {
    if (!isxdigit((unsigned char)p[i])) return false;
    out[i] = (char)toupper((unsigned char)p[i]);
  }
  if (p[URADMON_ID_LEN] != '"') return false;
  out[URADMON_ID_LEN] = '\0';
  return true;
}

URADMonitor::URADMonitor() {
  _every_ms = (uint32_t)URADMON_INTERVAL * 1000UL;
}

void URADMonitor::onPrefsLoaded() {
  _interval_s = setIntervalS((int)corium::Prefs::getUInt("uradmon", EG_K_INTERVAL));
  HttpPoster::onPrefsLoaded();
}

CORIUM_PSTR(UR_CT, "application/x-www-form-urlencoded");   // as their kit, the body is empty
PGM_P URADMonitor::contentType() const { return UR_CT; }

uint8_t URADMonitor::headers(const corium::HttpHeader** h) {
  *h = _hdr;
  return 3;
}

// none yet = ESPGeiger's class, the reply has the rest
static void device_id(char* out) {
  const char* id = corium::Prefs::getString("uradmon", K_DEVICE_ID);
  if (strlen(id) != URADMON_ID_LEN) id = "13000000";
  for (uint8_t i = 0; i <= URADMON_ID_LEN; i++) out[i] = (char)toupper((unsigned char)id[i]);
}

// {"success":"ok"} or {"setid":".."}, both keep the reading. Else logged as sent
bool URADMonitor::interpret(const char* r) {
  char id[URADMON_ID_LEN + 1];
  if (uradmon_setid(r, id)) {
    if (strcmp(id, _id) == 0) return true;
    char now[URADMON_ID_LEN + 1];
    device_id(now);
    if (strcmp(now, _id) != 0) return true;   // saved since the request went out, the user's id stays
    if (corium::Prefs::put("uradmon", K_DEVICE_ID, id) && corium::Prefs::commit(false)) {
      corium::Log::console(PSTR("uRADMonitor: Device ID %s"), id);
    } else {
      corium::Prefs::revert("uradmon");   // stays dirty, a later commit would write it
      corium::Log::console(PSTR("uRADMonitor: Device ID %s not saved"), id);
    }
    return true;
  }
  if (strstr_P(r, PSTR("\"success\""))) {
    corium::Log::debug(PSTR("uRADMonitor: Upload OK"));
    return true;
  }
  // The reply can quote the key header back, so its text only goes to debug
  corium::Log::console(PSTR("uRADMonitor: Refused"));
#if LOG_LEVEL >= 3
  char t[URADMON_REPLY_MAX];
  size_t n = 0;
  for (; r[n] && n < sizeof(t) - 1; n++) t[n] = (r[n] < ' ' || r[n] > '~') ? '?' : r[n];
  t[n] = '\0';
  corium::Log::debug(PSTR("uRADMonitor: Refused: %s"), t);
#endif
  return false;
}

#define UR_ENV_MAX 40   // 3 x "/02/-40.00"

// 02 temperature C, 03 pressure Pa, 04 humidity %, the ones there are
static void env_pairs(char* out, size_t cap) {
  size_t n = 0;
  char num[12];
  float t = corium::m_f(M_T);
  if (!isnan(t)) {
    format_f(num, sizeof(num), t);
    n += snprintf_P(out + n, cap - n, PSTR("/02/%s"), num);
  }
  float p = corium::m_f(M_P);   // hPa
  if (p > 0) n += snprintf_P(out + n, cap - n, PSTR("/03/%lu"), (unsigned long)(p * 100.0f + 0.5f));
  float h = corium::m_f(M_H);
  if (!isnan(h)) {
    format_f(num, sizeof(num), h);
    snprintf_P(out + n, cap - n, PSTR("/04/%s"), num);
  }
}

#define UR_HV_MAX 16   // "/0C/-2147483648"

#if URADMON_SEND_HV && M_HAS_HV
// 0C inverter volts
static void hv_pairs(char* out, size_t cap) {
  int32_t v;
  if (!m_hv_volts(&v)) return;
  snprintf_P(out, cap, PSTR("/0C/%ld"), (long)v);
}
#else
static void hv_pairs(char*, size_t) {}
#endif

bool URADMonitor::prepare(char* url, size_t cap, const char** body) {
  const char* user = corium::Prefs::getString("uradmon", K_USER_ID);
  const char* key = corium::Prefs::getString("uradmon", K_USER_HASH);
  if (unset(user, UR_L_UID) || unset(key, UR_L_KEY)) return false;
  if (!corium::Clock::synced) return false;   // 01 is the time
  if (!upload_ready(logTag())) return false;

  device_id(_id);

  float c = _interval_s <= 90 ? gcounter.get_cpmf_stable()
          : _interval_s <= 450 ? gcounter.get_cpm5f() : gcounter.get_cpm15f();
  char hvs[UR_HV_MAX] = {};
  hv_pairs(hvs, sizeof(hvs));
  char envs[UR_ENV_MAX] = {};
  env_pairs(envs, sizeof(envs));
  // id/value pairs in the path, a body isn't read: 01 time, 0B cpm, 0C HV, 02 03 04 env.
  // 1B is a second detector's cpm, not a copy of this one. No 0E/0F or 10 for now
  int cpm = CounterMaths::to_int(c);
  int n = snprintf_P(url, cap, PSTR(URADMON_URL "01/%lu/0B/%d%s%s"), (unsigned long)corium::Clock::epoch(),
                     cpm, hvs, envs);
  if (!urlFits(n, cap)) return false;

  // empty, so it still says Content-Length: 0
  corium::Scratch b(1);
  if (!b.p) {
    corium::Log::console(W_NO_MEM, logTag());
    notePublish(false);
    return false;
  }
  b.p[0] = '\0';

  _hdr[0] = {UR_X_UID, user};
  _hdr[1] = {UR_X_KEY, key};
  _hdr[2] = {UR_X_DID, _id};
  corium::Log::debug(PSTR("uRADMonitor: POST %s %s"), _id, url);
  *body = b.text();
  (void)b.give();   // post() frees it
  return true;
}
#endif
