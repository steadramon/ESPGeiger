/*
  GwPrefs.cpp - The gateway's prefs.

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

#include "GwPrefs.h"
#ifdef ESPG_GATEWAY
#include <string.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Util/Wipe.h"
#include "Radio/RadioLimits.h"

namespace gw {

// The masters are never drawn, exported, kept over an import or echoed
const char K_NOKEY[] PROGMEM = "nokey";
const char K_UDP[] PROGMEM = "udp";
const char K_UDP_PORT[] PROGMEM = "udp_port";
CORIUM_PSTR(K_MASTER, "master");
CORIUM_PSTR(K_MASTER_PREV, "master_prev");
CORIUM_PSTR(K_MGEN, "mgen");
CORIUM_PSTR(K_MGEN_PREV, "mgen_prev");
CORIUM_PSTR(GW_L_NOKEY, "Also show nodes without a key");
CORIUM_PSTR(GW_H_NOKEY, "Unchecked: as trustworthy as the radio channel, and anyone who can reach the UDP feed can send one. They show here and in /json only, never on MQTT or the uplink");
CORIUM_PSTR(GW_P_HEX, "[0-9a-f]{32}");
CORIUM_PSTR(GW_L_UDP, "Take frames over UDP");
CORIUM_PSTR(GW_H_UDP, "Nodes and gateways send one frame to a datagram. The multicast group of UdpBlip and this gateway's own address");
CORIUM_PSTR(GW_L_UDP_PORT, "UDP port for frames");

static const uint16_t SECRET = corium::P_SENSITIVE | corium::P_LOCAL | corium::P_HIDDEN;
static const uint16_t QUIET = corium::P_LOCAL | corium::P_HIDDEN;

static const corium::Pref GW_PREF_ITEMS[] PROGMEM = {
  {K_NOKEY,       GW_L_NOKEY, GW_H_NOKEY, "0", nullptr,   0, 1,  0, corium::P_BOOL,   corium::P_LOCAL},
  {K_UDP,         GW_L_UDP,   GW_H_UDP,   GW_UDP_DEFAULT_ON ? "1" : "0", nullptr, 0, 1, 0, corium::P_BOOL, 0},
  {K_UDP_PORT,    GW_L_UDP_PORT, nullptr, STR(GW_UDP_PORT), nullptr, 1, 65535, 0, corium::P_UINT, corium::P_ADVANCED},
  {K_MASTER,      nullptr,    nullptr,    "",  GW_P_HEX,  0, 0, 32, corium::P_STRING, SECRET},
  {K_MASTER_PREV, nullptr,    nullptr,    "",  GW_P_HEX,  0, 0, 32, corium::P_STRING, SECRET},
  {K_MGEN,        nullptr,    nullptr,    "0", nullptr,   0, 15, 0, corium::P_UINT,   QUIET},
  {K_MGEN_PREV,   nullptr,    nullptr,    "0", nullptr,   0, 15, 0, corium::P_UINT,   QUIET},
};

static const corium::PrefGroup GW_PREF_GROUP PROGMEM = {
  "gw", "Gateway", 1,
  GW_PREF_ITEMS,
  sizeof(GW_PREF_ITEMS) / sizeof(GW_PREF_ITEMS[0]),
  corium::P_CAT_INPUT, nullptr, 0,
};

static bool unhex(const char* s, uint8_t* out) {
  if (strlen(s) != 2 * radio::MASTER_LEN) return false;
  for (size_t i = 0; i < 2 * radio::MASTER_LEN; i++) {
    char c = s[i];
    uint8_t v = c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0xFF);
    if (v == 0xFF) return false;
    out[i / 2] = (i & 1) ? (uint8_t)(out[i / 2] | v) : (uint8_t)(v << 4);
  }
  return true;
}

static void hex(const uint8_t* in, char* out) {
  static const char digit[] = "0123456789abcdef";
  for (size_t i = 0; i < radio::MASTER_LEN; i++) {
    out[2 * i] = digit[in[i] >> 4];
    out[2 * i + 1] = digit[in[i] & 15];
  }
  out[2 * radio::MASTER_LEN] = '\0';
}

// A master with no good hex or no generation is none
static void read_one(const char* key, const char* gen_key, uint8_t* out, uint8_t* gen) {
  *gen = 0;
  if (unhex(corium::Prefs::getString("gw", key), out)) *gen = (uint8_t)corium::Prefs::getUInt("gw", gen_key);
  else wipe(out, radio::MASTER_LEN);   // a half read of bad hex is not kept
}

Masters read_masters() {
  Masters m = {};
  read_one(K_MASTER, K_MGEN, m.cur, &m.gen);
  read_one(K_MASTER_PREV, K_MGEN_PREV, m.prev, &m.pgen);
  return m;
}

static bool put_one(const char* key, const char* gen_key, const uint8_t* m, uint8_t gen) {
  char h[2 * radio::MASTER_LEN + 1];
  if (gen) hex(m, h);
  else h[0] = '\0';
  bool ok = corium::Prefs::put("gw", key, h) && corium::Prefs::putUInt("gw", gen_key, gen);
  wipe(h, sizeof(h));
  return ok;
}

// all four in one commit (one file). Another group's failed save fails the commit, not the masters
bool persist_masters(const Masters& m) {
  bool put = put_one(K_MASTER, K_MGEN, m.cur, m.gen) && put_one(K_MASTER_PREV, K_MGEN_PREV, m.prev, m.pgen);
  if (put && corium::Prefs::commit(false)) return true;
  if (put && corium::Prefs::landed("gw")) {
    corium::Log::console(PSTR("Gateway: Another setting did not save, the masters did"));
    return true;
  }
  corium::Prefs::revert("gw");
  return false;
}

const corium::PrefGroup* prefs_group() {
  return &GW_PREF_GROUP;
}

}
#endif
