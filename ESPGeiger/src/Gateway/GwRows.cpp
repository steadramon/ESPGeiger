/*
  GwRows.cpp - A node as measure rows: /json and /metrics.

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

#include "GwApp.h"
#ifdef ESPG_GATEWAY
#include <EGHttpServer.h>
#include <EGJson.h>
#include "App/Units.h"
#include "Corium/Measure/Measure.h"

namespace gw {

// same ids and keys as a station's rows. cpm5, cpm15 not sent
static bool n_cpm(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.cpm_x10 == radio::ABSENT_U16) return false;
  v->f = r.click.cpm_x10 / 10.0f;
  return true;
}

static bool n_usv(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.usv_x100 == radio::ABSENT_U16) return false;
  v->f = r.click.usv_x100 / 100.0f;
  return true;
}

static bool n_hv(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.hv_x10 == radio::ABSENT_U16) return false;
  v->i = (r.click.hv_x10 + 5) / 10;
  return true;
}

static bool n_temp(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.temp_x10 == radio::ABSENT_I16) return false;
  v->f = r.click.temp_x10 / 10.0f;
  return true;
}

static bool n_hum(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.hum == radio::ABSENT_U8) return false;
  v->f = r.click.hum;
  return true;
}

static bool n_pres(const Row& r, corium::MValue* v) {
  if (!(r.flags & RF_CLICK) || r.click.pres == radio::ABSENT_U16) return false;
  v->f = r.click.pres;
  return true;
}

static bool n_alert(const Row& r, corium::MValue* v) {
  if (!(r.flags & (RF_CLICK | RF_STATS))) return false;
  v->b = (r.flags & RF_ALERT) != 0;
  return true;
}

static bool n_problem(const Row& r, corium::MValue* v) {
  if (!(r.flags & (RF_CLICK | RF_STATS))) return false;
  v->b = (r.flags & RF_FAULT) != 0;
  return true;
}

static bool n_total(const Row& r, corium::MValue* v) {
  if (!(r.flags & (RF_CLICK | RF_STATS))) return false;
  v->u = r.total;
  return true;
}

typedef bool (*NodeRead)(const Row&, corium::MValue*);

static const char MP_CPM[]  PROGMEM = "geiger_cpm";
static const char MH_CPM[]  PROGMEM = "Counts per minute (window label selects averaging period)";
static const char ML_1M[]   PROGMEM = ",window=\"1m\"";
static const char MP_USV[]  PROGMEM = "geiger_usv_per_hour";
static const char MH_USV[]  PROGMEM = "Dose rate in microsieverts per hour";
static const char MP_HV[]   PROGMEM = "device_hv_volts";
static const char MH_HV[]   PROGMEM = "Tube high voltage";
static const char MP_T[]    PROGMEM = "env_temperature_celsius";
static const char MH_T[]    PROGMEM = "Temperature";
static const char MP_H[]    PROGMEM = "env_humidity_percent";
static const char MH_H[]    PROGMEM = "Relative humidity";
static const char MP_P[]    PROGMEM = "env_pressure_hpa";
static const char MH_P[]    PROGMEM = "Pressure";

static const corium::MProm NODE_PROM[] PROGMEM = {
  {MP_CPM, ML_1M, MH_CPM},
  {MP_USV, nullptr, MH_USV},
  {MP_HV, nullptr, MH_HV},
  {MP_T, nullptr, MH_T},
  {MP_H, nullptr, MH_H},
  {MP_P, nullptr, MH_P},
};

static constexpr uint8_t OUT = corium::M_OUT_JSON;

// read is in NODE_READ, same order
static const corium::MRow NODE_ROWS[] PROGMEM = {
  CORIUM_M_PROW("cpm",     "c",  nullptr, corium::M_F32,  1, EGMU_CPM,        OUT, 0, 1),
  CORIUM_M_PROW("usv",     "s",  nullptr, corium::M_F32,  2, EGMU_USVH,       OUT, 0, 2),
  CORIUM_M_PROW("hv",      "",   nullptr, corium::M_I32,  0, corium::MU_VOLT,    OUT, 0, 3),
  CORIUM_M_PROW("t",       "",   nullptr, corium::M_F32,  1, corium::MU_CELSIUS, OUT, 0, 4),
  CORIUM_M_PROW("h",       "",   nullptr, corium::M_F32,  1, corium::MU_PCT,     OUT, 0, 5),
  CORIUM_M_PROW("p",       "",   nullptr, corium::M_F32,  1, corium::MU_HPA,     OUT, 0, 6),
  CORIUM_M_ROW("alert",    "",   nullptr, corium::M_BOOL, 0, corium::MU_NONE,    OUT, 0),
  CORIUM_M_ROW("problem",  "",   nullptr, corium::M_BOOL, 0, corium::MU_NONE,    OUT, 0),
  CORIUM_M_ROW("tc",       "",   nullptr, corium::M_U32,  0, EGMU_COUNT,      OUT, 0),
};

static const NodeRead NODE_READ[] = {n_cpm, n_usv, n_hv, n_temp, n_hum, n_pres, n_alert, n_problem, n_total};
static_assert(sizeof(NODE_READ) / sizeof(NODE_READ[0]) == sizeof(NODE_ROWS) / sizeof(NODE_ROWS[0]), "a reader for each row");

static const char COUNT_NAMES[] PROGMEM =
  "len\0type\0id\0plen\0flag\0crc\0range\0label\0dir\0blocked\0mac\0nokey\0busy\0old\0unknown\0full\0badlist\0dgram\0dup\0accept\0";
static const char* const MEDIUM_NAMES[MED_COUNT] = {"udp", "lora", "433"};

const char* count_name(uint8_t c) {
  const char* n = COUNT_NAMES;
  while (c--) n += strlen_P(n) + 1;
  return n;
}

static void json_value(EGJson& j, const char* key, const corium::Measure& m, const corium::MValue& v) {
  switch (m.kind) {
    case corium::M_F32: j.fixed(key, v.f, m.decimals); break;
    case corium::M_U32: j.uint(key, v.u); break;
    case corium::M_I32: j.sint(key, v.i); break;
    case corium::M_BOOL: j.uint(key, v.b ? 1 : 0); break;
    default: break;
  }
}

static void hex_id(uint32_t id, char (&out)[7]) {
  snprintf(out, sizeof(out), "%06X", (unsigned)(id & radio::ID_MASK));
}

// the tallies and counts a diag read adds
static void json_node_raw(const Table& t, EGJson& j, const Row& r, const Now& now) {
  j.uint("boots", r.boots);
  j.uint("clash", t.clashing(r, now.s) ? 1 : 0);
  j.uint("old_key", (r.flags & RF_OLDKEY) ? 1 : 0);
  for (uint8_t i = 0; i < MED_COUNT; i++) {
    if (!r.tally[i].any) continue;
    j.map_begin(MEDIUM_NAMES[i]);
    j.uint("rx", r.tally[i].rx);
    j.uint("dups", r.tally[i].dups);
    j.uint("lost", r.tally[i].lost);
    j.map_end();
  }
}

static void json_node(const Table& t, EGJson& j, const Row& r, bool raw, const Now& now) {
  char id[7];
  hex_id(r.id, id);
  j.map_begin(id);
  j.uint("known", (r.flags & RF_KNOWN) ? 1 : 0);
  j.uint("auth", (r.flags & RF_L1) ? 1 : 0);
  bool live = t.live(r, now.s);
  j.uint("live", live ? 1 : 0);
  if (r.flags & RF_HEARD) {
    j.uint("age", now.s - r.last_s);
    j.str("via", MEDIUM_NAMES[r.medium]);
  }
  if (r.alias[0]) j.str("alias", r.alias);
  if (live) {
    corium::MeasureRows rows(NODE_ROWS, NODE_PROM);
    for (size_t i = 0; i < rows.size(); i++) {
      corium::Measure m = rows.row(i);
      corium::MValue v;
      if (NODE_READ[i](r, &v)) json_value(j, corium::m_json_name(m), m, v);
    }
  }
  if (raw) json_node_raw(t, j, r, now);
  j.map_end();
}

void json_nodes(const Table& t, EGJson& j, bool raw, const Now& now) {
  j.map_begin("nodes");
  for (size_t i = 0; i < Table::rows(); i++) {
    if (t.row(i).id) json_node(t, j, t.row(i), raw, now);
  }
  j.map_end();
  if (!raw) return;
  j.map_begin("rx");
  for (uint8_t c = 0; c < C_COUNT; c++) j.uint(count_name(c), t.cnt[c]);
  j.uint("derived", t.derived);
  j.map_end();
}

static void send_series(EGHttpResponse& res, const Table& t, const Now& now) {
  corium::MeasureRows rows(NODE_ROWS, NODE_PROM);
  char buf[320];
  for (size_t i = 0; i < rows.size(); i++) {
    corium::Measure m = rows.row(i);
    bool head = true;
    for (size_t k = 0; k < Table::rows(); k++) {
      const Row& r = t.row(k);
      corium::MValue v;
      if (!r.id || !(r.flags & RF_KNOWN) || !t.live(r, now.s) || !NODE_READ[i](r, &v)) continue;
      char id[7];
      hex_id(r.id, id);
      size_t n = corium::m_prom_format(m, v, id, head, buf, sizeof(buf));
      if (!n) continue;
      res.sendChunk(buf, n);
      head = false;
    }
  }
}

static void send_counts(EGHttpResponse& res, const Table& t, const char* cid) {
  char buf[200];
  res.sendChunk(F("# HELP gateway_frames_total Frames by what became of them\n# TYPE gateway_frames_total counter\n"));
  for (uint8_t c = 0; c < C_COUNT; c++) {
    int n = snprintf_P(buf, sizeof(buf), PSTR("gateway_frames_total{chipid=\"%s\",result=\"%s\"} %lu\n"),
                       cid, count_name(c), (unsigned long)t.cnt[c]);
    if (n > 0 && (size_t)n < sizeof(buf)) res.sendChunk(buf, (size_t)n);
  }
}

void metrics(const Table& t, EGHttpResponse& res, const char* cid, const Now& now) {
  char buf[200];
  send_counts(res, t, cid);
  send_series(res, t, now);
  bool head = true;
  for (size_t k = 0; k < Table::rows(); k++) {
    const Row& r = t.row(k);
    if (!r.id || !(r.flags & RF_KNOWN) || !(r.flags & RF_HEARD)) continue;
    if (head) res.sendChunk(F("# HELP gateway_node_age_seconds Seconds since the node was heard\n# TYPE gateway_node_age_seconds gauge\n"));
    head = false;
    char id[7];
    hex_id(r.id, id);
    int n = snprintf_P(buf, sizeof(buf), PSTR("gateway_node_age_seconds{chipid=\"%s\"} %lu\n"), id, (unsigned long)(now.s - r.last_s));
    if (n > 0 && (size_t)n < sizeof(buf)) res.sendChunk(buf, (size_t)n);
  }
}

uint32_t nodes_live(const Table& t, const Now& now) {
  uint32_t n = 0;
  for (size_t i = 0; i < Table::rows(); i++) {
    const Row& r = t.row(i);
    n += (r.id && (r.flags & RF_KNOWN) && t.live(r, now.s)) ? 1 : 0;
  }
  return n;
}

uint32_t frames_taken(const Table& t) {
  return t.cnt[C_ACCEPT];
}

// everything the gateway said no to, not the duplicates
uint32_t frames_refused(const Table& t) {
  uint32_t n = 0;
  for (uint8_t c = 0; c <= C_DGRAM; c++) n += t.cnt[c];
  return n;
}

}
#endif
