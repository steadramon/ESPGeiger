/*
  RadioFrame.h - The radio frame: encode and decode, no keys.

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

#ifndef RADIO_FRAME_H
#define RADIO_FRAME_H

#include <stddef.h>
#include <stdint.h>

namespace radio {

// Wire sizes, a change is a format change
static constexpr size_t HDR_LEN = 14;
static constexpr size_t CRC_LEN = 2;
static constexpr size_t TAG_LEN = 8;
static constexpr size_t LABEL_LEN = 1;
static constexpr size_t TRAILER_LEN = LABEL_LEN + TAG_LEN;
static constexpr size_t CLICK_MIN = 29;
static constexpr size_t STATS_MIN = 65;
static constexpr size_t CMD_BASE = 22;
static constexpr size_t CMD_ARGS_MAX = 8;
static constexpr size_t ACK_LEN = 24;
static constexpr size_t PLEN_MAX = 255;
static constexpr size_t FRAME_MAX = PLEN_MAX + TRAILER_LEN;
static constexpr size_t TUBE_LEN = 16;
// ack status: ok, unknown, rate, args, refused, full, old
static constexpr uint8_t ACK_STATUS_MAX = 6;

// The generation in a label, and so in both strings
static constexpr uint8_t GEN_MIN = 1;
static constexpr uint8_t GEN_MAX = 15;
static constexpr uint8_t LABEL_GEN_MASK = 0x0F;

static constexpr uint8_t T_CLICK = 0;
static constexpr uint8_t T_STATS = 2;
static constexpr uint8_t T_CMD = 3;
static constexpr uint8_t T_ACK = 4;

static constexpr uint8_t F_ALERT = 0x01;
static constexpr uint8_t F_FAULT = 0x02;
static constexpr uint8_t F_MAC = 0x20;
// bits 2, 3, 4, 6, 7
static constexpr uint8_t F_RESERVED = 0xDC;

static constexpr uint32_t ID_NONE = 0x000000;
static constexpr uint32_t ID_BCAST = 0xFFFFFF;
static constexpr uint32_t ID_MASK = 0xFFFFFF;

// Absent and special values, never a flag bit
static constexpr uint16_t ABSENT_U16 = 0xFFFF;
static constexpr uint16_t SATURATED_U16 = 0xFFFE;
static constexpr int16_t ABSENT_I16 = -32768;
static constexpr uint8_t ABSENT_U8 = 0xFF;
static constexpr int8_t ABSENT_I8 = -128;
static constexpr uint8_t PCT_MAX = 100;
static constexpr int16_t LAT_MAX = 9000;
static constexpr int16_t LON_MAX = 18000;

// Why a frame was refused, a counter each. len is also a wrong exact length, id is also seq 0
enum Reason : uint8_t { R_GOOD, R_LEN, R_TYPE, R_ID, R_PLEN, R_FLAG, R_CRC, R_RANGE, R_LABEL, R_COUNT };

struct Click {
  uint16_t cpm_x10, hv_x10, boot, usv_x100;
  int16_t temp_x10;
  uint8_t hum;
  uint16_t pres;
};

struct Stats {
  uint32_t uptime;
  uint16_t heap_kb, lps_x100, tick_us, fw;
  uint8_t board, region;
  char tube[TUBE_LEN + 1];
  int8_t rssi;
  uint8_t reset;
  uint16_t boot;
  uint32_t tx_ok;
  uint16_t tx_err;
  uint8_t pwm;
  int16_t lat_x100, lon_x100;
  uint32_t hwhash;
};

struct Cmd {
  uint16_t gboot, nb;
  uint8_t cmd, args_len;
  uint8_t args[CMD_ARGS_MAX];
};

struct Ack {
  uint16_t boot, cgb, cgs;
  uint8_t cmd, status;
};

// total is the clicks since boot, or on types 3 and 4 an id (top byte 0)
struct Frame {
  uint32_t id;
  uint16_t seq;
  uint32_t total;
  uint16_t delta;
  uint8_t type;
  bool alert, fault, mac;
  uint8_t plen;
  uint8_t label;
  uint8_t tag[TAG_LEN];
  Click click;
  Stats stats;
  Cmd cmd;
  Ack ack;
};

// Pure, no heap, reads nothing past len. out is only set when it returns R_GOOD
Reason decode(const uint8_t* p, size_t len, Frame& out);

// header, body, CRC, then label and tag if f.mac. Bytes written, 0 if no fit or decode would refuse
size_t encode(const Frame& f, uint8_t* out, size_t cap);

inline bool id_ok(uint32_t id) {
  return id != ID_NONE && id != ID_BCAST;
}

// A label is a generation 1 to 15 and nothing in the high nibble
inline bool label_ok(uint8_t label) {
  uint8_t gen = label & LABEL_GEN_MASK;
  return gen >= GEN_MIN && gen <= GEN_MAX && label == gen;
}

// The key id: a command is keyed by its target, the rest by their sender
inline uint32_t key_id(const Frame& f) {
  return f.type == T_CMD ? (f.total & ID_MASK) : f.id;
}

// A gateway takes 0, 2 and 4, a node takes 3. Checked before any key work
inline bool gateway_takes(uint8_t type) {
  return type == T_CLICK || type == T_STATS || type == T_ACK;
}
inline bool node_takes(uint8_t type) {
  return type == T_CMD;
}

}

#endif
