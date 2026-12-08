/*
  MQTT_Client.h - MQTT connection class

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

#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H
#ifdef MQTTOUT

#include "App/AppConfig.h"
#include "App/MeasureIds.h"
#include "Corium/System/DeviceInfo.h"
#include "GeigerInput/GeigerInput.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/Net/SendSlot.h"
#include "App/Topics.h"
#include "Corium/Prefs/Prefs.h"


#ifndef MQTT_DISCOVERY_TOPIC
#define MQTT_DISCOVERY_TOPIC "homeassistant"
#endif
#define MQTT_HASS_TOPIC_MAX 32
#define MQTT_TOPIC_PREF_MAX 28
#define MQTT_USER_MAX 64
#define MQTT_PASS_MAX 64
#define MQTT_ROOT_MAX  (MQTT_TOPIC_PREF_MAX * CHIPID_LEN / (sizeof("{id}") - 1))   // if it's all {id}
#define MQTT_TOPIC_LEN (MQTT_ROOT_MAX + sizeof("/tele/status"))

#ifndef MQTT_HASS_DEFAULT
#if GEIGER_IS_TEST(GEIGER_TYPE)
#define MQTT_HASS_DEFAULT "0"
#else
#define MQTT_HASS_DEFAULT "1"
#endif
#endif

#ifndef MQTT_JSON_BUFFER_SIZE
#define MQTT_JSON_BUFFER_SIZE 1024
#endif
// s, range of the interval pref
#define MQTT_MIN_TIME 5
#define MQTT_MAX_TIME 3600
#ifndef MQTT_INTERVAL
#define MQTT_INTERVAL 60
#endif
#define MQTT_STATUS_INTERVAL 60
#define MQTT_KEEPALIVE_S 15
#define MQTT_TIMEOUT_S 15   // connect, ping reply
// reconnect: doubles from 10 s to 5 min, plus 0-12 s per chip
#define MQTT_RETRY_MS     10000UL
#define MQTT_RETRY_MAX_MS 300000UL
#define MQTT_JITTER_S     12
#define MQTT_AUTH_TRIES   3

#ifndef MQTT_HASS_REFRESH_S
#define MQTT_HASS_REFRESH_S 3600UL
#endif

#ifndef MQTT_HASS_MIN_INTERVAL_S
#define MQTT_HASS_MIN_INTERVAL_S 30UL
#endif

#ifndef MQTT_HASS_BIRTH_SPREAD_S
#define MQTT_HASS_BIRTH_SPREAD_S 30UL   // stagger a fleet on HA birth
#endif

// s wait at boot before the first connect, and before discovery after each. 0 = at once
#ifndef MQTT_CONNECT_SPREAD_S
#define MQTT_CONNECT_SPREAD_S 30UL
#endif
#ifndef MQTT_HASS_BOOT_SPREAD_S
#define MQTT_HASS_BOOT_SPREAD_S 30UL
#endif

class MQTT_Client : public corium::Sender {
public:
  static MQTT_Client& getInstance()
  {
    static MQTT_Client instance;
    return instance;
  }
  const char* name() override { return PSTR("mqtt"); }
  bool requiresWifi() override { return true; }
  static constexpr uint16_t LOOP_MS = 500;
  static constexpr uint8_t TOPIC_PING = Topic::PING;   // marks a send, without the LED
  void begin() override;
  void loop(unsigned long now) override;
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsSaved() override;
  uint8_t displayOrder() override { return 13; }
  size_t statusJson(char* buf, size_t cap) override;
  corium::LegacyRows legacyAliases() override;
  void disconnect();
  void onMqttConnect(bool sessionPresent);
  void onMqttDisconnect(int8_t err);
  void onMqttMessage(const char* topic, const char* payload, size_t len);
  void onMqttAck(uint16_t id);
protected:
  void reconnect();

private:
  MQTT_Client();
  void timers(unsigned long now);
  void second(unsigned long now_s, uint32_t now_ms);
  uint32_t nextDue(uint32_t now_ms, unsigned long now_s);
  void wakeSoon();
  uint32_t _due_ms = 0;   // when the timers next run
  static constexpr uint32_t DUE_MAX_MS = (MQTT_MAX_TIME * 2 + 1) * 1000UL;   // the longest nextDue gives
  bool clientBusy();
  bool moved();
  void rejoin();
  bool leaving();
  void applyIntervalPref();
  void queueTimedPublishes(uint32_t now_ms);
#ifdef MQTTAUTODISCOVER
  void scheduleHassDiscovery(bool reconnected);
#endif
  void buildTopic(char* out, size_t outsz, const char* middle, const char* cmd);
  const char* getRootTopic();
  char _root[MQTT_ROOT_MAX + 1] = {};
  bool _root_ok = false;
#ifdef MQTTAUTODISCOVER
  void startHassWalk(int8_t dir);
  void triggerHassDiscovery();
  void stepHassDiscovery();
  void setupHassCB();
#endif
  bool publishStatus();
  void publishPing();
  uint16_t publishSensor();
  void track(uint16_t pid);
  uint16_t _ack_pid = 0;   // the publish whose ack decides lastOk
  bool publishStat(const char* cmd, const char* text);
  bool sendHello();
  bool publishFlag(const char* cmd, bool on);   // cmd PROGMEM
  static constexpr uint8_t PEND_STATUS = 1 << 0;
  static constexpr uint8_t PEND_PING   = 1 << 1;
  // 0 with no Counter, nothing to send
  static constexpr uint8_t PEND_WARN   = M_HAS_COUNTER ? 1 << 2 : 0;
  static constexpr uint8_t PEND_ALERT  = M_HAS_COUNTER ? 1 << 3 : 0;
  static constexpr uint8_t PEND_CONNECT = 1 << 4;
  static constexpr uint8_t PEND_LWT    = 1 << 5;
  static constexpr uint8_t PEND_SUB    = 1 << 6;
  static constexpr uint8_t PEND_ALARMS = M_HAS_COUNTER ? 1 << 7 : 0;   // Counter's alarm changed, compare once warm
  uint8_t _pending = 0;
  void checkAlarms();
  bool _status_late = false;   // refused, waiting for room
  bool _reanchor = false;
  bool _boot_wait = true;   // the first connect of a boot waits its spread
  uint32_t _start_at = 0;
  // the status and the ping: fastMillis each is next due, and the offset it sends at
  uint32_t _at[2] = {};
  uint32_t _off[2] = {corium::SendSlot::UNSET, corium::SendSlot::UNSET};
  unsigned long _tried_ms = 0;
  bool _enabled = true;
  uint8_t _tries = 0;
  uint8_t _auth_fails = 0;

  uint16_t _status_every = MQTT_STATUS_INTERVAL;
  uint16_t _ping_every = MQTT_INTERVAL;
#ifdef MQTTAUTODISCOVER
  bool _hass_retrigger = false;   // HA came back, the timers spread the resend
  bool _hass_gone = false;   // _hass_disc's entities to remove on connect
  uint32_t _hass_gone_srv = 0;   // the broker they were on (hash of host and port)
  char _hass_disc[MQTT_HASS_TOPIC_MAX + 1] = {};   // prefix this connection is on, "" = off
  corium::Deadline _hass_next;   // uptime s
  unsigned long _hass_last_s = 0;
  enum : int8_t { HASS_REMOVE = -1, HASS_IDLE, HASS_PUBLISH };
  int8_t  _hass_walk_state = HASS_IDLE;
  uint8_t _hass_idx = 0;
#endif

  // what the broker was last told
  bool _warn_sent = false;
  bool _alert_sent = false;
};

extern MQTT_Client& mqtt;

#endif
#endif
