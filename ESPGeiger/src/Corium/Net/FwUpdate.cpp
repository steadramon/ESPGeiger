/*
  FwUpdate - the manifest and key certificate text, the trust rules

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

#include "Corium/Net/FwUpdate.h"

#if CORIUM_FW_UPDATE

#include <string.h>
#include "Corium/System/Spread.h"

const uint8_t corium::fwu::CTX_MAN[] = {'E', 'G', 'F', 'W', '-', 'M', 'A', 'N', '1'};
const uint8_t corium::fwu::CTX_KEY[] = {'E', 'G', 'F', 'W', '-', 'K', 'E', 'Y', '1'};

namespace {

using namespace corium::fwu;

// names NUL apart, an empty one ends. Place in the list = slot
const char MAN_KEYS[] PROGMEM =
    "fwm\0chan\0seq\0env\0ver\0size\0sha\0pub\0days\0state\0kid\0prev\0prevsize\0prevsha\0";
enum { M_FWM, M_CHAN, M_SEQ, M_ENV, M_VER, M_SIZE, M_SHA, M_PUB, M_DAYS, M_STATE, M_KID, M_PREV, M_PREVSIZE, M_PREVSHA, M_N };
const char CERT_KEYS[] PROGMEM = "fwk\0kid\0kpub\0scope\0";
enum { C_FWK, C_KID, C_KPUB, C_SCOPE, C_N };
const char CHAN_NAMES[] PROGMEM = "stable\0preview\0alpha\0";   // order of Chan, scope is a name too
const char KID_KEY[] PROGMEM = "kid\0";

const uint8_t FWM_KNOWN = 1;
const uint8_t FWK_KNOWN = 1;

struct Slot {
  const char* v;   // nullptr = not there
  uint8_t n;
};

bool key_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

// the place of a name in a list, -1 = not one
int8_t find_key(PGM_P keys, const char* k, size_t kl) {
  int8_t i = 0;
  for (; pgm_read_byte(keys); i++) {
    size_t l = strlen_P(keys);
    if (l == kl && memcmp_P(k, keys, kl) == 0) return i;
    keys += l + 1;
  }
  return -1;
}

// the nth name of a list, the first when there is no nth
PGM_P nth(PGM_P p, uint8_t n) {
  PGM_P first = p;
  for (uint8_t i = 0; i < n && pgm_read_byte(p); i++) p += strlen_P(p) + 1;
  return pgm_read_byte(p) ? p : first;
}

// size and bytes, before any line is read
Err check_text(const char* t, size_t n, size_t cap) {
  if (!t || n == 0 || n > cap) return E_SIZE;
  for (size_t i = 0; i < n; i++) {
    uint8_t c = (uint8_t)t[i];
    if (c == 0) return E_NUL;
    if (c != '\n' && (c < 0x20 || c > 0x7E)) return E_LINE;
  }
  return E_OK;
}

// One line, key=value up to eq and nl. A key this list has goes in its slot, once
Err take_line(const char* p, const char* eq, const char* nl, PGM_P keys, Slot* slots) {
  if (eq == p || eq + 1 == nl) return E_LINE;
  size_t kl = eq - p;
  size_t vl = nl - eq - 1;
  if (kl > KEY_MAX || vl > VAL_MAX) return E_LINE;
  for (size_t i = 0; i < kl; i++) {
    if (!key_char(p[i])) return E_LINE;
  }
  int8_t id = find_key(keys, p, kl);
  if (id < 0) return E_OK;
  if (slots[id].v) return E_DUP;
  slots[id].v = eq + 1;
  slots[id].n = (uint8_t)vl;
  return E_OK;
}

Err scan(const char* t, size_t n, size_t cap, PGM_P keys, Slot* slots) {
  Err e = check_text(t, n, cap);
  if (e != E_OK) return e;
  const char* p = t;
  const char* end = t + n;
  while (p < end) {
    const char* nl = (const char*)memchr(p, '\n', end - p);
    const char* eq = nl ? (const char*)memchr(p, '=', nl - p) : nullptr;
    if (!eq) return E_LINE;   // no LF at the end, or no =
    e = take_line(p, eq, nl, keys, slots);
    if (e != E_OK) return e;
    p = nl + 1;
  }
  return E_OK;
}

// Decimal digits only, no sign, no leading zero, fits a uint32
bool dec(const Slot& s, uint32_t* out) {
  if (!s.v || s.n == 0 || s.n > 10 || (s.v[0] == '0' && s.n > 1)) return false;
  uint32_t v = 0;
  for (uint8_t i = 0; i < s.n; i++) {
    if (s.v[i] < '0' || s.v[i] > '9') return false;
    uint8_t d = s.v[i] - '0';
    if (v > (0xFFFFFFFFu - d) / 10) return false;
    v = v * 10 + d;
  }
  *out = v;
  return true;
}

// 64 lower case hex digits to 32 bytes
bool hex32(const Slot& s, uint8_t* out) {
  if (!s.v || s.n != 64) return false;
  for (uint8_t i = 0; i < 32; i++) {
    uint8_t b = 0;
    for (uint8_t j = 0; j < 2; j++) {
      char c = s.v[2 * i + j];
      uint8_t x;
      if (c >= '0' && c <= '9') x = c - '0';
      else if (c >= 'a' && c <= 'f') x = c - 'a' + 10;
      else return false;
      b = (b << 4) | x;
    }
    out[i] = b;
  }
  return true;
}

bool same(const Slot& s, PGM_P lit) {
  size_t l = strlen_P(lit);
  return s.v && s.n == l && memcmp_P(s.v, lit, l) == 0;
}

bool ver_slot(const Slot& s, char* out) {
  if (!s.v || s.n > VER_MAX) return false;
  memcpy(out, s.v, s.n);
  out[s.n] = '\0';
  Ver v;
  return parseVer(out, &v);
}

const char ST_LIVE[] PROGMEM = "live";
const char ST_PAUSE[] PROGMEM = "pause";
const char ST_PULL[] PROGMEM = "pull";
const char ST_RECALL[] PROGMEM = "recall";

bool state_slot(const Slot& s, uint8_t* out) {
  if (same(s, ST_LIVE)) *out = LIVE;
  else if (same(s, ST_PAUSE)) *out = PAUSE;
  else if (same(s, ST_PULL)) *out = PULL;
  else if (same(s, ST_RECALL)) *out = RECALL;
  else return false;
  return true;
}

bool all_zero(const uint8_t* p, size_t n) {
  uint8_t x = 0;
  for (size_t i = 0; i < n; i++) x |= p[i];
  return x == 0;
}

// one prev group: all three, older than ver
Err prev_group(const Slot* sl, Manifest* m) {
  bool any = sl[M_PREV].v || sl[M_PREVSIZE].v || sl[M_PREVSHA].v;
  m->hasPrev = false;
  if (!any) return E_OK;
  Ver a, b;
  if (!ver_slot(sl[M_PREV], m->prev) || !dec(sl[M_PREVSIZE], &m->prevSize) || m->prevSize == 0 ||
      !hex32(sl[M_PREVSHA], m->prevSha)) {
    return E_PREV;
  }
  if (!parseVer(m->prev, &a) || !parseVer(m->ver, &b) || cmpVer(a, b) >= 0) return E_PREV;
  m->hasPrev = true;
  return E_OK;
}

}  // namespace

// in the order of Err
static const char WHY[] PROGMEM =
    "ok\0size\0nul\0line\0duplicate key\0missing key\0number\0hex\0format\0env\0channel\0key serial\0key scope\0version\0"
    "state\0prev\0seq replay\0older than the build\0ahead of the clock\0";

PGM_P corium::fwu::why(Err e) {
  return nth(WHY, e);
}

PGM_P corium::fwu::chanName(Chan c) {
  return nth(CHAN_NAMES, c);
}

PGM_P corium::fwu::chanPath(Chan c) {
  static const char STABLE[] PROGMEM = FWU_PATH_STABLE;
  static const char PREVIEW[] PROGMEM = FWU_PATH_PREVIEW;
  static const char ALPHA[] PROGMEM = FWU_PATH_ALPHA;
  return c == CH_ALPHA ? ALPHA : c == CH_PREVIEW ? PREVIEW : STABLE;
}

bool corium::fwu::peekKid(const char* t, size_t n, uint32_t* kid) {
  Slot sl[1] = {};
  uint32_t v;
  if (scan(t, n, FWU_MANIFEST_MAX, KID_KEY, sl) != E_OK || !dec(sl[0], &v) || v == 0) return false;
  *kid = v;
  return true;
}

// no scope line = a server key, only the one name is known
static corium::fwu::Err cert_scope(const Slot& s, corium::fwu::Cert* out) {
  using namespace corium::fwu;
  if (!s.v) return E_OK;
  if (!same(s, nth(CHAN_NAMES, CH_ALPHA))) return E_SCOPE;
  out->scope = SCOPE_ALPHA;
  return E_OK;
}

static corium::fwu::Err cert_fill(const char* t, size_t n, corium::fwu::Cert* out) {
  using namespace corium::fwu;
  Slot sl[C_N] = {};
  Err e = scan(t, n, FWU_CERT_MAX, CERT_KEYS, sl);
  if (e != E_OK) return e;
  uint32_t f;
  if (!sl[C_FWK].v || !sl[C_KID].v || !sl[C_KPUB].v) return E_MISSING;
  if (!dec(sl[C_FWK], &f)) return E_NUM;
  if (f != FWK_KNOWN) return E_FWM;
  if (!dec(sl[C_KID], &out->kid) || out->kid == 0) return E_NUM;
  if (!hex32(sl[C_KPUB], out->kpub)) return E_HEX;
  return cert_scope(sl[C_SCOPE], out);
}

corium::fwu::Err corium::fwu::peekCert(const char* t, size_t n, Cert* out) {
  memset(out, 0, sizeof(*out));
  Err e = cert_fill(t, n, out);
  if (e != E_OK) memset(out, 0, sizeof(*out));
  return e;
}

// the numbers, each strictly decimal
static corium::fwu::Err manifest_nums(const Slot* sl, corium::fwu::Manifest* m) {
  using namespace corium::fwu;
  uint32_t days;
  if (!dec(sl[M_SEQ], &m->seq) || m->seq == 0 || !dec(sl[M_PUB], &m->pub) || !dec(sl[M_SIZE], &m->size) ||
      m->size == 0 || !dec(sl[M_DAYS], &days) || days > FWU_DAYS_MAX || !dec(sl[M_KID], &m->kid) || m->kid == 0) {
    return E_NUM;
  }
  m->days = (uint16_t)days;
  return E_OK;
}

// all there, a known format, this env, this channel
static corium::fwu::Err manifest_head(const Slot* sl, const char* env, corium::fwu::Chan chan) {
  using namespace corium::fwu;
  for (uint8_t i = M_FWM; i <= M_KID; i++) {
    if (!sl[i].v) return E_MISSING;
  }
  uint32_t f;
  if (!dec(sl[M_FWM], &f)) return E_NUM;
  if (f != FWM_KNOWN) return E_FWM;
  size_t el = env ? strlen(env) : 0;
  if (el == 0 || sl[M_ENV].n != el || memcmp(sl[M_ENV].v, env, el) != 0) return E_ENV;
  int8_t c = find_key(CHAN_NAMES, sl[M_CHAN].v, sl[M_CHAN].n);
  return c >= 0 && (uint8_t)c == chan ? E_OK : E_CHAN;
}

// the words: hash, versions, state, the one before
static corium::fwu::Err manifest_words(const Slot* sl, corium::fwu::Manifest* m) {
  using namespace corium::fwu;
  if (!hex32(sl[M_SHA], m->sha)) return E_HEX;
  if (!ver_slot(sl[M_VER], m->ver)) return E_VER;
  if (!state_slot(sl[M_STATE], &m->state)) return E_STATE;
  Err e = prev_group(sl, m);
  if (e == E_OK && !m->hasPrev && (m->state == PULL || m->state == RECALL)) m->state = PAUSE;
  return e;
}

// fills m as it goes, the caller below clears it on any error
static corium::fwu::Err manifest_fill(const char* t, size_t n, const char* env, corium::fwu::Chan chan, uint32_t usedKid,
                                      corium::fwu::Manifest* m) {
  using namespace corium::fwu;
  Slot sl[M_N] = {};
  Err e = scan(t, n, FWU_MANIFEST_MAX, MAN_KEYS, sl);
  if (e == E_OK) e = manifest_head(sl, env, chan);
  if (e == E_OK) e = manifest_nums(sl, m);
  if (e == E_OK && m->kid != usedKid) e = E_KID;
  m->chan = chan;
  return e == E_OK ? manifest_words(sl, m) : e;
}

corium::fwu::Err corium::fwu::parseManifest(const char* t, size_t n, const char* env, Chan chan, uint32_t usedKid,
                                            Manifest* m) {
  memset(m, 0, sizeof(*m));
  Err e = manifest_fill(t, n, env, chan, usedKid, m);
  if (e != E_OK) memset(m, 0, sizeof(*m));
  return e;
}

// 1 to 4 digits, no leading zero
static bool ver_part(const char*& s, uint16_t* out) {
  uint8_t digits = 0;
  uint16_t x = 0;
  while (s[digits] >= '0' && s[digits] <= '9') {
    if (digits == VER_DIGITS) return false;
    x = x * 10 + (s[digits] - '0');
    digits++;
  }
  if (digits == 0 || (s[0] == '0' && digits > 1)) return false;
  s += digits;
  *out = x;
  return true;
}

// nothing, -rcN or -aN
static bool ver_tail(const char* s, corium::fwu::Ver* v) {
  using namespace corium::fwu;
  v->kind = V_FINAL;
  v->n = 0;
  if (*s == '\0') return true;
  if (*s++ != '-') return false;
  if (s[0] == 'r' && s[1] == 'c') {
    s += 2;
    v->kind = V_RC;
  } else if (*s == 'a') {
    s++;
    v->kind = V_ALPHA;
  } else {
    return false;
  }
  return ver_part(s, &v->n) && *s == '\0';
}

bool corium::fwu::parseVer(const char* s, Ver* v) {
  Ver got;
  uint16_t part[3];
  if (!s) return false;
  for (uint8_t i = 0; i < 3; i++) {
    if (!ver_part(s, &part[i])) return false;
    if (i < 2 && *s++ != '.') return false;
  }
  if (!ver_tail(s, &got)) return false;
  got.a = part[0];
  got.b = part[1];
  got.c = part[2];
  *v = got;
  return true;
}

// -aN, then -rcN, then the release
static int cmp_tail(const corium::fwu::Ver& a, const corium::fwu::Ver& b) {
  if (a.kind != b.kind) return a.kind < b.kind ? -1 : 1;
  if (a.n != b.n) return a.n < b.n ? -1 : 1;
  return 0;
}

int corium::fwu::cmpVer(const Ver& a, const Ver& b) {
  if (a.a != b.a) return a.a < b.a ? -1 : 1;
  if (a.b != b.b) return a.b < b.b ? -1 : 1;
  if (a.c != b.c) return a.c < b.c ? -1 : 1;
  return cmp_tail(a, b);
}

corium::fwu::Cmp corium::fwu::cmpOwn(const char* ver, const char* own) {
  Ver m, o;
  if (!parseVer(ver, &m) || !parseVer(own, &o)) return UNKNOWN;
  int c = cmpVer(m, o);
  return c > 0 ? NEWER : c < 0 ? OLDER : SAME;
}

corium::fwu::Chan corium::fwu::chanFor(const char* pref, const char* ownVer) {
  if (pref && *pref) {
    int8_t c = find_key(CHAN_NAMES, pref, strlen(pref));
    return c < 0 ? CH_STABLE : (Chan)c;
  }
  Ver v;
  if (!parseVer(ownVer, &v)) return CH_STABLE;
  if (FWU_CHAN_RC_PREVIEW && v.kind == V_RC) return CH_PREVIEW;
  if (FWU_CHAN_ALPHA_BUILD && v.kind == V_ALPHA) return CH_ALPHA;
  return CH_STABLE;
}

corium::fwu::Err corium::fwu::accept(const Manifest& m, const Kept& k, uint32_t builtEpoch, uint32_t now) {
  if (m.seq < (m.chan == CH_ALPHA ? k.aseq : k.seq)) return E_SEQ;
  if (m.seq < builtEpoch) return E_OLD;
  if (now && m.seq > (uint64_t)now + FWU_SEQ_AHEAD_D * 86400u) return E_AHEAD;
  return E_OK;
}

bool corium::fwu::keepSeq(Kept& k, const Manifest& m) {
  uint32_t& seq = m.chan == CH_ALPHA ? k.aseq : k.seq;
  bool forgot = (k.has & Kept::HAS_FAILED) && m.seq > k.fseq;
  if (forgot) clearFailed(k);
  if (m.seq <= seq) return forgot;
  seq = m.seq;
  return true;
}

uint32_t corium::fwu::keyKid(const Kept& k, Chan c) {
  return c == CH_ALPHA ? k.akid : k.kid;
}

const uint8_t* corium::fwu::keyPub(const Kept& k, Chan c) {
  if (!(k.has & (c == CH_ALPHA ? Kept::HAS_AKEY : Kept::HAS_KEY))) return nullptr;
  return c == CH_ALPHA ? k.akpub : k.kpub;
}

corium::fwu::KeyAct corium::fwu::keyFor(const Kept& k, uint32_t kid, Chan c) {
  if (!keyPub(k, c) || kid > keyKid(k, c)) return KEY_FETCH;
  return kid == keyKid(k, c) ? KEY_USE : KEY_REFUSE;
}

// a scoped key signs alpha only, a key with no scope never signs alpha
corium::fwu::CertAct corium::fwu::certAction(const Cert& c, const Kept& k, Chan chan) {
  if (c.kid == 0 || c.scope != (chan == CH_ALPHA ? SCOPE_ALPHA : SCOPE_NONE)) return CERT_REFUSE;
  const uint8_t* have = keyPub(k, chan);
  if (!have || c.kid > keyKid(k, chan)) return CERT_VERIFY;
  if (c.kid < keyKid(k, chan)) return CERT_REFUSE;
  return memcmp(c.kpub, have, PUB_LEN) == 0 ? CERT_SAME : CERT_REFUSE;
}

bool corium::fwu::adoptCert(Kept& k, const Cert& c, Chan chan) {
  if (certAction(c, k, chan) != CERT_VERIFY) return false;
  bool a = chan == CH_ALPHA;
  (a ? k.akid : k.kid) = c.kid;
  memcpy(a ? k.akpub : k.kpub, c.kpub, PUB_LEN);
  k.has |= a ? Kept::HAS_AKEY : Kept::HAS_KEY;
  if (FWU_SEQ_RESET_ON_KID) (a ? k.aseq : k.seq) = 0;
  return true;
}

const uint8_t* corium::fwu::rootPub() {
  static const uint8_t root[PUB_LEN] = FWU_ROOT_PUB;
  return root;
}

bool corium::fwu::rootSet() {
  return !all_zero(rootPub(), PUB_LEN);
}

// ram ok, pgm_read_byte reads both
uint32_t corium::fwu::slot(const Manifest& m) {
  return corium::spread((PGM_P)m.ver, (uint32_t)m.days * 86400u);
}

bool corium::fwu::slotOpen(const Manifest& m, uint32_t now) {
  return (uint64_t)now >= (uint64_t)m.pub + slot(m);
}

corium::fwu::Plan corium::fwu::planFor(const Manifest& m, const char* own) {
  Cmp c = cmpOwn(m.ver, own);
  if (m.state == LIVE) return c == NEWER || c == UNKNOWN ? PLAN_NEW : PLAN_NONE;
  if (!m.hasPrev || c != SAME) return PLAN_NONE;
  return m.state == PULL ? PLAN_PULL : m.state == RECALL ? PLAN_RECALL : PLAN_NONE;
}

corium::fwu::Target corium::fwu::target(const Manifest& m, Plan p) {
  bool back = p == PLAN_PULL || p == PLAN_RECALL;
  return {back ? m.prevSha : m.sha, back ? m.prevSize : m.size};
}

static corium::fwu::Refuse may_new(const corium::fwu::Manifest& m, corium::fwu::How how, const corium::fwu::Ctx& c) {
  using namespace corium::fwu;
  if (c.safe) return REF_SAFE;
  if (how == HOW_RECALL) return REF_NOTHING;
  if (how != HOW_ANYWAY) {
    if (!c.now) return REF_CLOCK;
    if (!slotOpen(m, c.now)) return REF_LATER;
  }
  if (how != HOW_AUTO) return REF_OK;
  if (!c.known) return REF_UNKNOWN;
  return c.failed ? REF_FAILED : c.have ? REF_HAVE : REF_OK;
}

static corium::fwu::Refuse may_back(corium::fwu::Plan p, corium::fwu::How how, const corium::fwu::Ctx& c) {
  using namespace corium::fwu;
  if (how == HOW_AUTO || (how == HOW_RECALL && p != PLAN_RECALL)) return REF_NOTHING;
  if (how != HOW_RECALL) return REF_OK;
  return c.failed ? REF_FAILED : c.have ? REF_HAVE : REF_OK;
}

corium::fwu::Refuse corium::fwu::may(const Manifest& m, Plan p, How how, const Ctx& c) {
  if (p == PLAN_NONE) return REF_NOTHING;
  return p == PLAN_NEW ? may_new(m, how, c) : may_back(p, how, c);
}

// in the order of Refuse
static const char REF_WORDS[] PROGMEM =
    "ok\0nothing to install\0not offered in safe mode\0the clock isn't set\0not open for this board yet\0"
    "failed its trial here before\0no version number in this build\0an install is running\0a check is running\0"
    "the new version is still on trial\0the board is saving its fallback copy, try again in a few minutes\0"
    "another update is running\0the check before it failed\0the manifest changed\0"
    "not saved\0no memory\0no answer\0too slow\0wrong length\0wrong checksum\0the writer refused it\0already on this board\0";

PGM_P corium::fwu::refWord(Refuse r) {
  return nth(REF_WORDS, r);
}

uint32_t corium::fwu::winSpan(uint8_t start, uint8_t end) {
  return ((end + 24u - start) % 24u) * 60u;
}

static uint32_t min_of_day(uint32_t local) {
  return (local / 60u) % 1440u;
}

uint32_t corium::fwu::winId(uint32_t local, uint8_t start) {
  return local / 86400u - (min_of_day(local) < start * 60u ? 1u : 0u);
}

uint32_t corium::fwu::winWait(uint32_t local, uint8_t start, uint8_t end, uint32_t at, bool done) {
  uint32_t span = winSpan(start, end);
  if (!span) return WIN_NEVER;
  uint32_t off = (min_of_day(local) + 1440u - start * 60u) % 1440u;   // minutes into the window, or past it
  bool in = off < span;
  if (in && off >= at && !done) return 0;
  uint32_t min = in && off < at && !done ? at - off : 1440u - off + at;
  return min * 60u - local % 60u;
}

void corium::fwu::setTried(Kept& k, const uint8_t* sha) {
  memcpy(k.tried, sha, HASH_LEN);
  k.has |= Kept::HAS_TRIED;
}

void corium::fwu::clearTried(Kept& k) {
  memset(k.tried, 0, HASH_LEN);
  k.has &= ~Kept::HAS_TRIED;
}

void corium::fwu::clearFailed(Kept& k) {
  memset(k.failed, 0, HASH_LEN);
  k.fseq = 0;
  k.has &= ~Kept::HAS_FAILED;
}

bool corium::fwu::failTried(Kept& k) {
  if (!(k.has & Kept::HAS_TRIED)) return false;
  memcpy(k.failed, k.tried, HASH_LEN);
  k.fseq = k.seq > k.aseq ? k.seq : k.aseq;   // the manifest it came with
  k.has |= Kept::HAS_FAILED;
  clearTried(k);
  return true;
}

bool corium::fwu::isFailed(const Kept& k, const uint8_t* sha) {
  return (k.has & Kept::HAS_FAILED) && memcmp(k.failed, sha, HASH_LEN) == 0;
}

#endif
