/*
  RadioFrame.cpp - see header.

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

#ifdef RADIO_CODEC

#include "Radio/RadioFrame.h"
#include "Corium/Util/ByteIO.h"
#include "Corium/Util/Crc16.h"
#include <string.h>

namespace radio {

static constexpr uint8_t PRINT_LO = 0x20;
static constexpr uint8_t PRINT_HI = 0x7E;
static constexpr size_t ARGS_AT = 19;

static bool type_ok(uint8_t type) {
  return type == T_CLICK || type == T_STATS || type == T_CMD || type == T_ACK;
}

static bool pct_ok(uint8_t v) {
  return v <= PCT_MAX || v == ABSENT_U8;
}

static bool coord_ok(int16_t v, int16_t max) {
  return v == ABSENT_I16 || (v >= -max && v <= max);
}

// The text, then NUL padding and nothing else
static bool tube_in(const uint8_t* t, char* out) {
  size_t n = 0;
  for (; n < TUBE_LEN && t[n]; n++) out[n] = (char)t[n];
  out[n] = 0;
  for (size_t i = n; i < TUBE_LEN; i++) {
    if (t[i]) return false;
  }
  return true;
}

static bool tube_ok(const char* t) {
  for (size_t i = 0; i < TUBE_LEN && t[i]; i++) {
    if ((uint8_t)t[i] < PRINT_LO || (uint8_t)t[i] > PRINT_HI) return false;
  }
  return true;
}

// An id in total: top byte 0, a real id, not the sender
static bool peer_ok(const Frame& f) {
  return (f.total >> 24) == 0 && id_ok(f.total) && f.total != f.id;
}

// Steps 2 and 3, for decode and encode
static Reason ident_ok(const Frame& f) {
  if (!type_ok(f.type)) return R_TYPE;
  if (!id_ok(f.id) || f.seq == 0) return R_ID;
  return R_GOOD;
}

static Reason ranges_ok(const Frame& f) {
  if (f.type == T_CLICK && !pct_ok(f.click.hum)) return R_RANGE;
  if (f.type != T_STATS) return R_GOOD;
  const Stats& s = f.stats;
  if (!pct_ok(s.pwm) || !coord_ok(s.lat_x100, LAT_MAX) || !coord_ok(s.lon_x100, LON_MAX)) return R_RANGE;
  return tube_ok(s.tube) ? R_GOOD : R_RANGE;
}

static Reason rules_ok(const Frame& f) {
  if (f.type == T_CMD && (f.delta != 0 || !peer_ok(f))) return R_RANGE;
  if (f.type == T_ACK && (f.delta != 0 || !peer_ok(f) || f.ack.status > ACK_STATUS_MAX)) return R_RANGE;
  return R_GOOD;
}

// Step 8, for decode and encode: the field ranges, the label, then the rules of a command or an ack
static Reason fields_ok(const Frame& f) {
  Reason x = ranges_ok(f);
  if (x != R_GOOD) return x;
  if (f.mac && !label_ok(f.label)) return R_LABEL;
  return rules_ok(f);
}

// Steps 1 to 3
static Reason head(const uint8_t* p, size_t len, Frame& f, uint8_t& flags) {
  if (len < HDR_LEN) return R_LEN;
  ByteReader r(p, HDR_LEN);
  f.id = r.le24();
  f.seq = r.le16();
  f.total = r.le32();
  f.delta = r.le16();
  flags = r.u8();
  f.type = r.u8();
  f.plen = r.u8();
  return ident_ok(f);
}

// Step 4. A command's args_len is at 19, safe once plen >= 22 and plen <= len
static Reason plen_in(const uint8_t* p, size_t len, const Frame& f) {
  size_t plen = f.plen;
  if (plen > len) return R_PLEN;
  switch (f.type) {
    case T_CLICK: return plen >= CLICK_MIN ? R_GOOD : R_PLEN;
    case T_STATS: return plen >= STATS_MIN ? R_GOOD : R_PLEN;
    case T_CMD:
      if (plen < CMD_BASE) return R_PLEN;
      return plen == CMD_BASE + p[ARGS_AT] ? R_GOOD : R_PLEN;
    default: return plen == ACK_LEN ? R_GOOD : R_PLEN;
  }
}

// Step 5. Commands and acks carry a tag and nothing else
static Reason flags_in(uint8_t flags, uint8_t type) {
  if (flags & F_RESERVED) return R_FLAG;
  if (type == T_CMD || type == T_ACK) return flags == F_MAC ? R_GOOD : R_FLAG;
  return R_GOOD;
}

static void click_in(ByteReader& r, Click& c) {
  c.cpm_x10 = r.le16();
  c.hv_x10 = r.le16();
  c.boot = r.le16();
  c.usv_x100 = r.le16();
  c.temp_x10 = r.i16();
  c.hum = r.u8();
  c.pres = r.le16();
}

static Reason stats_in(ByteReader& r, Stats& s) {
  uint8_t tube[TUBE_LEN] = {};
  s.uptime = r.le32();
  s.heap_kb = r.le16();
  s.lps_x100 = r.le16();
  s.tick_us = r.le16();
  s.fw = r.le16();
  s.board = r.u8();
  s.region = r.u8();
  r.bytes(tube, TUBE_LEN);
  s.rssi = r.i8();
  s.reset = r.u8();
  s.boot = r.le16();
  s.tx_ok = r.le32();
  s.tx_err = r.le16();
  s.pwm = r.u8();
  s.lat_x100 = r.i16();
  s.lon_x100 = r.i16();
  s.hwhash = r.le32();
  return tube_in(tube, s.tube) ? R_GOOD : R_RANGE;
}

// too many args is refused before one is read
static Reason cmd_in(ByteReader& r, Cmd& c) {
  c.gboot = r.le16();
  c.nb = r.le16();
  c.cmd = r.u8();
  c.args_len = r.u8();
  if (c.args_len > CMD_ARGS_MAX) return R_RANGE;
  r.bytes(c.args, c.args_len);
  return R_GOOD;
}

static void ack_in(ByteReader& r, Ack& a) {
  a.boot = r.le16();
  a.cgb = r.le16();
  a.cgs = r.le16();
  a.cmd = r.u8();
  a.status = r.u8();
}

static Reason body_in(const uint8_t* p, Frame& f) {
  ByteReader r(p + HDR_LEN, f.plen - HDR_LEN - CRC_LEN);
  switch (f.type) {
    case T_CLICK: click_in(r, f.click); return R_GOOD;
    case T_STATS: return stats_in(r, f.stats);
    case T_CMD: return cmd_in(r, f.cmd);
    default: ack_in(r, f.ack); return R_GOOD;
  }
}

// Step 8
static Reason fields_in(const uint8_t* p, Frame& f) {
  Reason x = body_in(p, f);
  if (x != R_GOOD) return x;
  if (f.mac) {
    f.label = p[f.plen];
    memcpy(f.tag, p + f.plen + LABEL_LEN, TAG_LEN);
  }
  return fields_ok(f);
}

Reason decode(const uint8_t* p, size_t len, Frame& out) {
  Frame f;
  memset(&f, 0, sizeof(f));
  uint8_t flags = 0;
  Reason x = head(p, len, f, flags);
  if (x != R_GOOD) return x;
  x = plen_in(p, len, f);
  if (x != R_GOOD) return x;
  x = flags_in(flags, f.type);
  if (x != R_GOOD) return x;
  f.mac = (flags & F_MAC) != 0;
  f.alert = (flags & F_ALERT) != 0;
  f.fault = (flags & F_FAULT) != 0;
  if (len != (size_t)f.plen + (f.mac ? TRAILER_LEN : 0)) return R_LEN;
  if (crc16(p, f.plen - CRC_LEN) != rdLe16(p + f.plen - CRC_LEN)) return R_CRC;
  x = fields_in(p, f);
  if (x != R_GOOD) return x;
  out = f;
  return R_GOOD;
}

// 0 = a type, flags or args that decode would refuse
static size_t plen_of(const Frame& f) {
  switch (f.type) {
    case T_CLICK: return CLICK_MIN;
    case T_STATS: return STATS_MIN;
    case T_CMD:
      if (!f.mac || f.alert || f.fault || f.cmd.args_len > CMD_ARGS_MAX) return 0;
      return CMD_BASE + f.cmd.args_len;
    case T_ACK:
      if (!f.mac || f.alert || f.fault) return 0;
      return ACK_LEN;
    default: return 0;
  }
}

static void click_out(ByteWriter& w, const Click& c) {
  w.le16(c.cpm_x10);
  w.le16(c.hv_x10);
  w.le16(c.boot);
  w.le16(c.usv_x100);
  w.i16(c.temp_x10);
  w.u8(c.hum);
  w.le16(c.pres);
}

static void stats_out(ByteWriter& w, const Stats& s) {
  w.le32(s.uptime);
  w.le16(s.heap_kb);
  w.le16(s.lps_x100);
  w.le16(s.tick_us);
  w.le16(s.fw);
  w.u8(s.board);
  w.u8(s.region);
  size_t n = 0;
  while (n < TUBE_LEN && s.tube[n]) n++;
  w.bytes((const uint8_t*)s.tube, n);
  w.fill(0, TUBE_LEN - n);
  w.i8(s.rssi);
  w.u8(s.reset);
  w.le16(s.boot);
  w.le32(s.tx_ok);
  w.le16(s.tx_err);
  w.u8(s.pwm);
  w.i16(s.lat_x100);
  w.i16(s.lon_x100);
  w.le32(s.hwhash);
}

static void cmd_out(ByteWriter& w, const Cmd& c) {
  w.le16(c.gboot);
  w.le16(c.nb);
  w.u8(c.cmd);
  w.u8(c.args_len);
  w.bytes(c.args, c.args_len);
}

static void ack_out(ByteWriter& w, const Ack& a) {
  w.le16(a.boot);
  w.le16(a.cgb);
  w.le16(a.cgs);
  w.u8(a.cmd);
  w.u8(a.status);
}

static uint8_t flags_of(const Frame& f) {
  uint8_t flags = 0;
  if (f.alert) flags |= F_ALERT;
  if (f.fault) flags |= F_FAULT;
  if (f.mac) flags |= F_MAC;
  return flags;
}

static void body_out(ByteWriter& w, const Frame& f) {
  switch (f.type) {
    case T_CLICK: click_out(w, f.click); break;
    case T_STATS: stats_out(w, f.stats); break;
    case T_CMD: cmd_out(w, f.cmd); break;
    default: ack_out(w, f.ack); break;
  }
}

size_t encode(const Frame& f, uint8_t* out, size_t cap) {
  size_t plen = plen_of(f);
  if (!plen || ident_ok(f) != R_GOOD || fields_ok(f) != R_GOOD) return 0;
  ByteWriter w(out, cap);
  w.le24(f.id);
  w.le16(f.seq);
  w.le32(f.total);
  w.le16(f.delta);
  w.u8(flags_of(f));
  w.u8(f.type);
  w.u8((uint8_t)plen);
  body_out(w, f);
  if (w.at() + CRC_LEN != plen) return 0;
  w.le16(crc16(out, plen - CRC_LEN));
  if (f.mac) {
    w.u8(f.label);
    w.bytes(f.tag, TAG_LEN);
  }
  return w.ok() ? w.at() : 0;
}

}

#endif
