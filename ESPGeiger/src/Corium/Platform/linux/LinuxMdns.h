/*
  LinuxMdns.h - our own name over mDNS: read a query, build the A answer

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
#ifndef CORIUM_LINUX_MDNSWIRE_H
#define CORIUM_LINUX_MDNSWIRE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

constexpr size_t LX_MDNS_NAME_MAX = 255;   // wire form, length bytes and the end
constexpr uint8_t LX_MDNS_LABEL_MAX = 63;
constexpr uint8_t LX_MDNS_HOPS = 8;
constexpr uint16_t LX_MDNS_ASKS = 16;
constexpr uint16_t LX_MDNS_TYPE_A = 1;
constexpr uint16_t LX_MDNS_TYPE_ANY = 255;
constexpr uint32_t LX_MDNS_TTL = 120;
constexpr uint32_t LX_MDNS_TTL_LEGACY = 10;

// <host>.local, lower case
struct LxMdnsName {
  uint8_t b[LX_MDNS_NAME_MAX];
  size_t n = 0;
};

struct LxMdnsAsk {
  uint16_t id;
  uint16_t type;
  uint16_t cls;
};

inline uint16_t lx_mdns_be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }

inline uint8_t lx_mdns_lower(uint8_t c) { return (c >= 'A' && c <= 'Z') ? (uint8_t)(c + 32) : c; }

inline bool lx_mdns_name(const char* host, LxMdnsName* me) {
  me->n = 0;
  size_t len = strlen(host);
  if (len < 1 || len > LX_MDNS_LABEL_MAX) return false;
  me->b[0] = (uint8_t)len;
  for (size_t i = 0; i < len; i++) me->b[1 + i] = lx_mdns_lower((uint8_t)host[i]);
  static const uint8_t local[] = {5, 'l', 'o', 'c', 'a', 'l', 0};
  memcpy(me->b + 1 + len, local, sizeof(local));
  me->n = 1 + len + sizeof(local);
  return true;
}

// a name as plain labels (lower case, no pointers) into out[255], gives its length, 0 = bad
// next = the byte after it in the packet
inline size_t lx_mdns_unpack(const uint8_t* b, size_t n, size_t at, uint8_t* out, size_t* next) {
  size_t o = 0;
  uint8_t hops = 0;
  bool jumped = false;
  for (;;) {
    if (at >= n) return 0;
    uint8_t c = b[at];
    if ((c & 0xC0) == 0xC0) {
      if (at + 1 >= n) return 0;
      size_t to = (size_t)((c & 0x3F) << 8) | b[at + 1];
      if (to >= at || to < 12) return 0;   // back only, not into the header
      if (++hops > LX_MDNS_HOPS) return 0;
      if (!jumped) *next = at + 2;
      jumped = true;
      at = to;
      continue;
    }
    if (c & 0xC0) return 0;
    if (c == 0) {
      out[o++] = 0;
      if (!jumped) *next = at + 1;
      return o;
    }
    if (at + 1 + c > n || o + c + 2 > LX_MDNS_NAME_MAX) return 0;
    out[o++] = c;
    for (uint8_t i = 0; i < c; i++) out[o++] = lx_mdns_lower(b[at + 1 + i]);
    at += 1 + c;
  }
}

// a query asking for the name, A or ANY, class IN
inline bool lx_mdns_ask(const uint8_t* b, size_t n, const LxMdnsName& me, LxMdnsAsk* a) {
  if (n < 12) return false;
  if (lx_mdns_be16(b + 2) & 0xF80F) return false;   // reply, opcode, rcode
  uint16_t qd = lx_mdns_be16(b + 4);
  if (qd > LX_MDNS_ASKS) return false;
  uint8_t nm[LX_MDNS_NAME_MAX];
  size_t at = 12;
  bool hit = false;
  for (uint16_t i = 0; i < qd; i++) {
    size_t next = 0;
    size_t w = lx_mdns_unpack(b, n, at, nm, &next);
    if (!w || next + 4 > n) return false;
    uint16_t type = lx_mdns_be16(b + next);
    uint16_t cls = lx_mdns_be16(b + next + 2) & 0x7FFF;   // top bit is QU
    at = next + 4;
    if (hit || cls != 1 || (type != LX_MDNS_TYPE_A && type != LX_MDNS_TYPE_ANY)) continue;
    if (w == me.n && !memcmp(nm, me.b, w)) {
      a->id = lx_mdns_be16(b);
      a->type = type;
      a->cls = cls;
      hit = true;
    }
  }
  return hit;
}

// the A record. legacy = the asker's id and question go back, ttl 10, no cache flush
// 0 = no room, or no address yet
inline size_t lx_mdns_reply(uint8_t* out, size_t cap, const LxMdnsName& me, const uint8_t* ip, uint32_t ttl, const LxMdnsAsk* legacy) {
  if (!(ip[0] | ip[1] | ip[2] | ip[3])) return 0;
  size_t need = 12 + me.n + 10 + 4 + (legacy ? me.n + 4 : 0);
  if (cap < need) return 0;
  if (legacy && ttl > LX_MDNS_TTL_LEGACY) ttl = LX_MDNS_TTL_LEGACY;
  memset(out, 0, 12);
  size_t o = 12;
  out[2] = 0x84;
  out[7] = 1;
  if (legacy) {
    out[0] = (uint8_t)(legacy->id >> 8);
    out[1] = (uint8_t)legacy->id;
    out[5] = 1;
    memcpy(out + o, me.b, me.n);
    o += me.n;
    out[o++] = (uint8_t)(legacy->type >> 8);
    out[o++] = (uint8_t)legacy->type;
    out[o++] = (uint8_t)(legacy->cls >> 8);
    out[o++] = (uint8_t)legacy->cls;
  }
  memcpy(out + o, me.b, me.n);
  o += me.n;
  out[o++] = 0;
  out[o++] = LX_MDNS_TYPE_A;
  out[o++] = legacy ? 0x00 : 0x80;
  out[o++] = 1;
  out[o++] = (uint8_t)(ttl >> 24);
  out[o++] = (uint8_t)(ttl >> 16);
  out[o++] = (uint8_t)(ttl >> 8);
  out[o++] = (uint8_t)ttl;
  out[o++] = 0;
  out[o++] = 4;
  memcpy(out + o, ip, 4);
  o += 4;
  return o;
}

#endif
