/*
  UdpBlip.cpp - OSC over UDP multicast click + stats broadcaster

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
#include "App/MeasureIds.h"
#if M_HAS_COUNTER
#include "UdpBlip.h"
#include "BlipPacket.h"
#include "App/AppKeys.h"
#include "Counter/Counter.h"
#include "GeigerInput/GeigerInput.h"
#include "Corium/Measure/Measure.h"
#include "Corium/Module/Registry.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Net/Wifi.h"
#include "Corium/Net/IgmpRefresh.h"
#include "Corium/System/FastMillis.h"
#include "Corium/Util/TokenBucket.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/Uptime.h"
#include "GRNG/GRNG.h"
#include "Corium/System/TickProfile.h"
#include "EnvSensor/EnvSensor.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Bytes.h"
#include <EGEscape.h>
#include <WiFiUdp.h>
#include <new>
#include "Corium/Net/Mdns.h"

CORIUM_PSTR(K_GROUP, "group");

#ifdef CORIUM_LINUX_STATION
// a receiver has no clicks to pace
static constexpr uint16_t LOOP_MS_RX = 1000;
static constexpr uint16_t LOOP_MS_TX = UDPBLIP_CLICK_MIN_INTERVAL_MS ? UDPBLIP_CLICK_MIN_INTERVAL_MS : 50;
static uint16_t loop_ms() { return gcounter.chosen() == GEIGER_IN_UDPRX ? LOOP_MS_RX : LOOP_MS_TX; }
#define LOOP_MS loop_ms()
#elif GEIGER_IS_UDPRX(GEIGER_TYPE)
static constexpr uint16_t LOOP_MS = 1000;
#else
// 0 means no click cap, the bind retry still keeps a 50 ms pace
static constexpr uint16_t LOOP_MS = UDPBLIP_CLICK_MIN_INTERVAL_MS ? UDPBLIP_CLICK_MIN_INTERVAL_MS : 50;
#endif
static constexpr uint8_t DRAIN_MAX = 8;   // per stats pass, the 8266 keeps ~5 queued

UdpBlipModule& udpblip = UdpBlipModule::getInstance();
CORIUM_REGISTER_MODULE(udpblip)

CORIUM_PSTR(UB_O_MODE,  "Off|Telemetry only|Telemetry + per-click");
CORIUM_PSTR(UB_L_GROUP, "Group / peer IP");
CORIUM_PSTR(UB_H_GROUP, "239.x = multicast, else unicast peer");


static const corium::Pref UDPBLIP_PREF_ITEMS[] PROGMEM = {
  {EG_K_MODE, EG_L_MOD,   nullptr,    "0",                    UB_O_MODE,  0, 2, 0,  corium::P_ENUM,   0},
  {K_GROUP,   UB_L_GROUP, UB_H_GROUP, UDPBLIP_DEFAULT_GROUP,  EG_P_IP,    0, 0, CORIUM_IPV4_MAX, corium::P_STRING, corium::P_ADVANCED},
  {EG_K_PORT, EG_L_PRT,   nullptr,    STR(UDPBLIP_DEFAULT_PORT), nullptr, 1, 65535, 0, corium::P_UINT, corium::P_ADVANCED},
};

static const corium::PrefGroup UDPBLIP_PREF_GROUP PROGMEM = {
  "udpblip", "Local Broadcast", 1,
  UDPBLIP_PREF_ITEMS,
  sizeof(UDPBLIP_PREF_ITEMS) / sizeof(UDPBLIP_PREF_ITEMS[0]),
  corium::P_CAT_OUTPUT, EG_K_MODE, 0,
};

const corium::PrefGroup* UdpBlipModule::prefsGroup() { return &UDPBLIP_PREF_GROUP; }


static void udpblip_click(uint32_t) { udpblip.notifyClick(corium::fastMillis()); }

void UdpBlipModule::begin() {
  gcounter.on_click(udpblip_click);
  readPrefs();
  _last_clicks = gcounter.total_clicks;
  // jitter so a fleet doesn't send at once
  uint16_t jitter_s = UDPBLIP_STATS_JITTER_MS
                    ? (uint16_t)((GRNG::fast_uint32() % UDPBLIP_STATS_JITTER_MS) / 1000UL) : 0;
  _jitter_ms = jitter_s * 1000;
  _fail_count = 0;
  corium::Registry::on(corium::Wifi::TOPIC_CHANGED, this);
  snprintf_P(_path, sizeof(_path), PSTR("/espg/%s/"), corium::DeviceInfo::chipId());
  blip_click(_click_packet, sizeof(_click_packet), path(PSTR("click")));
  if (_mode > UB_OFF) {
    corium::Log::console(PSTR("UdpBlip: mode=%u group=%s port=%u"),
                         _mode,
                         corium::Prefs::getString("udpblip", K_GROUP),
                         _port);
  }
}

void UdpBlipModule::readPrefs() {
  _mode = (uint8_t)corium::Prefs::getUInt("udpblip", EG_K_MODE);
  const char* group = corium::Prefs::getString("udpblip", K_GROUP);
  if (!group || !group[0] || !_group.fromString(group)) {
    _group.fromString(UDPBLIP_DEFAULT_GROUP);
  }
  _port = (uint16_t)corium::Prefs::getUInt("udpblip", EG_K_PORT);
  // Pace for the retry gate, the loop sets its own due. When off it keeps running until mDNS is down
  corium::Registry::every(this, (_mode > UB_OFF || _mdns_port) ? LOOP_MS : 0);
  _wake_at = corium::fastMillis();
#if !GEIGER_IS_UDPRX(GEIGER_TYPE) || defined(CORIUM_LINUX_STATION)
  // Serial counts land without a click, so listen for counts too
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() != GEIGER_IN_UDPRX)
#endif
  if (_mode == UB_CLICKS) corium::Registry::on(Counter::TOPIC_COUNTS, this);
#endif
}

void UdpBlipModule::teardown() {
  if (_udp) {
    _udp->stop();
    delete _udp;
    _udp = nullptr;
  }
  _mdns_done = false;
}

bool UdpBlipModule::ensureUdp() {
  if (_udp) return true;
  _udp = new (std::nothrow) WiFiUDP();
  if (!_udp) return false;
  // Random source port, not lwIP's shared 60288
  if (_src_port == 0) {
    _src_port = (uint16_t)(49152u + (GRNG::fast_uint32() & 0x3FFFu));
  }
  if (_udp->begin(_src_port)) return true;
  teardown();
  _src_port = 0;   // may be taken, pick another next time
  return false;
}

// Send only, drop anything that arrives so the stack doesn't hold it
void UdpBlipModule::drain() {
  if (!_udp) return;
  for (uint8_t i = 0; i < DRAIN_MAX && _udp->parsePacket() > 0; i++) {
    corium::IgmpRefresh::drop(*_udp);
  }
}

void UdpBlipModule::announce_mdns() {
  // after ArduinoOTA starts mDNS
  if (corium::Uptime::seconds() < 8) return;
  bool move = _mdns_port && _mdns_port != _port;
  bool ok = move ? CORIUM_MDNS_MOVE("osc", "udp", _port) : corium::Mdns::add("osc", "udp", _port);
  if (ok) _mdns_port = _port;
  else if (move) return;   // the 8266 holds the old one while probing, try again next pass
  const char* fname = corium::DeviceInfo::friendlyName();
  if (fname && fname[0]) corium::Mdns::txt("osc", "udp", "fname", fname);
  corium::Mdns::txt("osc", "udp", "id", corium::DeviceInfo::chipId());
  corium::Mdns::txt("osc", "udp", "group", corium::Prefs::getString("udpblip", K_GROUP));  // no _P api
  _mdns_done = true;
}

void UdpBlipModule::onPrefsSaved() {
  uint8_t old_mode = _mode;
  uint16_t old_port = _port;
  IPAddress old_group = _group;
  readPrefs();
  bool changed = (old_mode != _mode) || (old_port != _port) || !(old_group == _group);
  if (!changed) return;
  teardown();
  _fail_count = 0;
  _stats_at = 0;   // time spent off isn't counted as skipped
  // Don't send a burst of stale clicks
  _last_clicks = (uint32_t)gcounter.total_clicks;
  if (old_mode == UB_OFF) {   // the loop doesn't refill while off
    _tokens = UDPBLIP_CLICK_BURST_TOKENS;
    _last_token_ms = corium::fastMillis();
  }
  corium::Log::console(PSTR("UdpBlip: Prefs saved, mode=%u port=%u"), _mode, _port);
}

void UdpBlipModule::sendPacket(const uint8_t* buf, size_t len) {
  if (!_udp || !corium::Wifi::connected) {
    _skipped++;
    return;
  }
  bool ok = corium::IgmpRefresh::beginPacket(*_udp, _group, _port);
  if (ok) {
    _udp->write(buf, len);
    ok = _udp->endPacket() != 0;
  }
  if (ok) {
    _fail_count = 0;
    return;
  }
  _skipped++;
  // The failure that hits the limit starts the cooldown
  if (++_fail_count != UDPBLIP_FAIL_BACKOFF) return;
  _backoff.set(corium::fastMillis() + UDPBLIP_FAIL_COOLDOWN_MS);
  wake(_backoff.at);
}

void UdpBlipModule::emitClick(uint32_t count, uint32_t ts_ms) {
  wrBe32(&_click_packet[BLIP_CLICK_COUNT_AT], count);
  wrBe32(&_click_packet[BLIP_CLICK_MS_AT], ts_ms);
  sendPacket(_click_packet, sizeof(_click_packet));
}

static PGM_P rad_state() {
  if (gcounter.is_alert()) return PSTR("alert");
  if (gcounter.is_warning()) return PSTR("warning");
  if (gcounter.counts_missing()) return PSTR("nocounts");
  return gcounter.is_warm() ? PSTR("healthy") : PSTR("warming");
}

void UdpBlipModule::emitRad() {
  uint8_t buf[96];
  BlipRad r = { gcounter.get_cpmf(), gcounter.get_usv(), rad_state(), (uint32_t)gcounter.total_clicks };
  size_t n = blip_rad(buf, sizeof(buf), path(PSTR("rad")), r);
  if (n) sendPacket(buf, n);
}

void UdpBlipModule::emitHv() {
  uint8_t buf[64];
  // NaN volts with no adc
  int32_t v;
  BlipHv h = { m_hv_volts(&v) ? (float)v : NAN, (float)corium::m_u(M_HV_TGT),
               corium::m_u(M_HV_DTY), corium::m_i(M_HV_TRM) };
  size_t n = blip_hv(buf, sizeof(buf), path(M_HV), h);
  if (n) sendPacket(buf, n);
}

void UdpBlipModule::emitEnv() {
  // never re-broadcast UDP values
  if (!envsensor.localPresent()) return;
  uint8_t buf[64];
  size_t n = blip_env(buf, sizeof(buf), path(PSTR("env")),
                      envsensor.tempC(), envsensor.humidity(), envsensor.pressure());
  if (n) sendPacket(buf, n);
}

void UdpBlipModule::emitSys() {
  uint8_t buf[64];
  BlipSys s = { (uint32_t)corium::DeviceInfo::uptime(), (int32_t)corium::Wifi::rssi,
                corium::TickProfile::lps, corium::TickProfile::tickMaxUs };
  size_t n = blip_sys(buf, sizeof(buf), path(PSTR("sys")), s);
  if (n) sendPacket(buf, n);
}

static_assert(BLIP_ID_LEN == CHIPID_LEN, "blip id is the chip id");

const char* UdpBlipModule::path(const char* suffix) {
  flashToRam(suffix, _path + BLIP_SUFFIX_AT, sizeof(_path) - BLIP_SUFFIX_AT);
  return _path;
}

// Returns true when a click is waiting for a token, the module is woken then
bool UdpBlipModule::tryEmitClick(unsigned long now_ms) {
#if GEIGER_IS_UDPRX(GEIGER_TYPE) && !defined(CORIUM_LINUX_STATION)
  // Never re-broadcast, it would make a feedback loop
  (void)now_ms;
  return false;
#else
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() == GEIGER_IN_UDPRX) return false;   // never re-broadcast
#endif
  if (_mode != UB_CLICKS) return false;
  if (_fail_count >= UDPBLIP_FAIL_BACKOFF) return false;
  if (!_udp) return false;
  if (!corium::Wifi::connected) return false;
  uint32_t live = s_event_counter;
  if (live > UDPBLIP_LIVE_MAX) live = UDPBLIP_LIVE_MAX;   // a storm second is dropped at its end
  uint32_t true_count = (uint32_t)gcounter.total_clicks + live;
  if (true_count == _last_clicks) return false;
  if (!corium::otaInProgress && takeToken(now_ms, _last_token_ms, _tokens,
                                     UDPBLIP_CLICK_MIN_INTERVAL_MS, UDPBLIP_CLICK_BURST_TOKENS)) {
    _last_clicks = true_count;
    emitClick(true_count, (uint32_t)now_ms);
    return false;
  }
  wake(_last_token_ms + UDPBLIP_CLICK_MIN_INTERVAL_MS);
  return true;
#endif
}

void UdpBlipModule::due(uint32_t at) {
  _wake_at = at;
  corium::Registry::dueAt(this, at);
}

// Only moves the wake sooner, one call per token at most
void UdpBlipModule::wake(uint32_t at) {
  if (corium::reached(at, _wake_at)) return;
  due(at);
}

static inline void sooner(uint32_t& at, uint32_t t) {
  if (!corium::reached(t, at)) at = t;
}

// Next due is whichever comes first of stats, the cooldown, a held click or the bind retry
void UdpBlipModule::schedule(uint32_t now, bool held) {
  uint32_t at = _stats_at;
  if (_fail_count >= UDPBLIP_FAIL_BACKOFF) {
    at = _backoff.at;
  } else {
    if (!_udp || !_mdns_done) sooner(at, now + LOOP_MS);
    if (held) sooner(at, _last_token_ms + UDPBLIP_CLICK_MIN_INTERVAL_MS);
  }
  due(at);
}

// rad, then hv a second later, sys + env every other cycle
void UdpBlipModule::stats(uint32_t now) {
  drain();
  if (_emit_phase == 0) {
    emitRad();
  } else if (_emit_phase == 1) {
    if (M_HAS_HV) emitHv();
  } else {
    _sys_phase = !_sys_phase;
    if (_sys_phase) {
      emitSys();
      emitEnv();
    }
  }
  _stats_at = now + (_emit_phase == 2 ? UDPBLIP_STATS_INTERVAL_MS : 1000);
  _emit_phase = (_emit_phase + 1) % 3;
}

// A new socket starts the cycle again, as at boot
void UdpBlipModule::bind(uint32_t now) {
  if (!_udp) {
    if (!ensureUdp()) return;
    // whole cycles missed while not looping: wifi down, a cooldown
    if (_stats_at && corium::reached(now, _stats_at)) _skipped += (now - _stats_at) / UDPBLIP_STATS_INTERVAL_MS;
    _stats_at = now + UDPBLIP_STATS_INTERVAL_MS - 1000 - _jitter_ms;   // bind second counts
    _emit_phase = 0;
    _sys_phase = false;
  }
  _bound_at_ms = corium::Wifi::connectedAtMs;
  announce_mdns();
}

void UdpBlipModule::loop(unsigned long now) {
  if (_mode == UB_OFF) {
    // The 8266 refuses the remove while probing after an add, so it retries
    if (_mdns_port && CORIUM_MDNS_OFF("osc", "udp")) _mdns_port = 0;
    if (!_mdns_port) corium::Registry::every(this, 0);
    return;
  }
  refillToken(now, _last_token_ms, _tokens, UDPBLIP_CLICK_MIN_INTERVAL_MS, UDPBLIP_CLICK_BURST_TOKENS);   // idle across the ms wrap
  uint16_t ev = corium::Registry::events(this);
  if ((ev & (1u << corium::Wifi::TOPIC_CHANGED)) && _udp && corium::Wifi::connectedAtMs != _bound_at_ms) {
    corium::Log::console(PSTR("UdpBlip: WiFi reconnect, rebinding"));
    teardown();
  }
  if (_fail_count >= UDPBLIP_FAIL_BACKOFF) {
    if (!_backoff.due(now)) {
      due(_backoff.at);
      return;
    }
    _backoff.clear();
    _fail_count = 0;
    teardown();
  }
  if (!_udp || !_mdns_done) bind(now);
  if (corium::reached(now, _stats_at)) stats(now);
  schedule(now, tryEmitClick(now));
}

size_t UdpBlipModule::statusJson(char* buf, size_t cap) {
  if (_mode == UB_OFF) return 0;
  // full length, like snprintf
  size_t pos = 0, need = 0;
  size_t n = snprintf_P(buf, cap, PSTR("\"udpblip\":{\"mode\":%u,\"group\":\""), _mode);
  need += n;
  advancePos(pos, n, cap);
  n = egesc_json(buf + pos, cap - pos, corium::Prefs::getString("udpblip", K_GROUP));
  need += n;
  advancePos(pos, n, cap);
  need += snprintf_P(buf + pos, cap - pos, PSTR("\",\"port\":%u,\"fails\":%u,\"skipped\":%lu}"),
                     _port, _fail_count, (unsigned long)_skipped);
  return need;
}
#endif
