/*
  SlhVerify - FIPS 205 verify, SHA2-128s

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

#include "App/AppConfig.h"

#if CORIUM_FW_UPDATE

#include <new>
#include <string.h>
#include "Corium/Util/SlhVerify.h"
#include "Corium/Util/Sha256.h"

namespace {

// SHA2-128s
const uint8_t N = 16;
const uint8_t K = 14;
const uint8_t A = 12;
const uint8_t D = 7;
const uint8_t HP = 9;
const uint8_t WL = 35;

// R, the FORS trees, the hypertree layers
const uint8_t UNITS = 1 + K + D;
const uint16_t FORS_SZ = (A + 1) * N;
const uint16_t LAYER_SZ = (WL + HP) * N;

static_assert(N + K * FORS_SZ + D * LAYER_SZ == corium::SlhVerify::SIG_LEN, "signature layout");
// the sha length is counted in 32 bits
static_assert(corium::SlhVerify::MSG_MAX + corium::SlhVerify::CTX_MAX + 2 + 3 * N < (1UL << 28), "message length");

enum { T_WOTS_HASH, T_WOTS_PK, T_TREE, T_FORS_TREE, T_FORS_ROOTS };

struct Adrs { uint8_t b[22]; };   // compressed: layer, tree(8), type, 3 words

// A running sha256 over the block call
struct Hs {
  uint32_t st[8];
  uint8_t buf[64];
  uint8_t n;
  uint32_t total;
};

void hs_start(Hs& h) {
  Sha256Class::iv(h.st);
  h.n = 0;
  h.total = 0;
}

void hs_upd(Hs& h, const uint8_t* p, size_t len) {
  h.total += len;
  while (len) {
    size_t k = 64 - h.n;
    if (k > len) k = len;
    memcpy(h.buf + h.n, p, k);
    h.n += k;
    p += k;
    len -= k;
    if (h.n == 64) {
      Sha256Class::block(h.st, h.buf);
      h.n = 0;
    }
  }
}

void hs_fin(Hs& h, uint8_t* out) {   // 32 bytes
  uint32_t bits = h.total * 8;       // total is capped, see MSG_MAX
  h.buf[h.n++] = 0x80;
  if (h.n > 56) {
    memset(h.buf + h.n, 0, 64 - h.n);
    Sha256Class::block(h.st, h.buf);
    h.n = 0;
  }
  memset(h.buf + h.n, 0, 60 - h.n);
  h.buf[60] = bits >> 24;
  h.buf[61] = bits >> 16;
  h.buf[62] = bits >> 8;
  h.buf[63] = bits;
  Sha256Class::block(h.st, h.buf);
  for (uint8_t i = 0; i < 8; i++) {
    out[4 * i] = h.st[i] >> 24;
    out[4 * i + 1] = h.st[i] >> 16;
    out[4 * i + 2] = h.st[i] >> 8;
    out[4 * i + 3] = h.st[i];
  }
}

void adrs_set(Adrs* a, uint8_t layer, uint64_t tree, uint8_t type, uint32_t w1, uint32_t w2, uint32_t w3) {
  a->b[0] = layer;
  for (uint8_t i = 0; i < 8; i++) a->b[1 + i] = tree >> (56 - 8 * i);
  a->b[9] = type;
  for (uint8_t i = 0; i < 4; i++) {
    a->b[10 + i] = w1 >> (24 - 8 * i);
    a->b[14 + i] = w2 >> (24 - 8 * i);
    a->b[18 + i] = w3 >> (24 - 8 * i);
  }
}

uint16_t unit_size(uint8_t u) {
  if (u == 0) return N;
  return u <= K ? FORS_SZ : LAYER_SZ;
}

}  // namespace

struct corium::SlhSt {
  uint8_t seed[N];
  uint8_t root[N];
  uint32_t seedst[8];   // sha state after PK.seed and 48 zeros
  const uint8_t* ctx;
  const uint8_t* msg;
  uint16_t mlen;
  uint8_t ctxlen;
  uint8_t md[21];
  uint64_t tree;
  uint16_t leaf;
  uint8_t unit;
  uint16_t have;   // bytes of this unit in buf
  bool ok;
  uint8_t node[N];
  uint8_t roots[K * N];
  uint8_t buf[LAYER_SZ];
};

namespace {

typedef corium::SlhSt St;

// Trunc16(SHA256(PK.seed || 48 zeros || adrs || m))
void thash(const St* s, const Adrs* a, const uint8_t* m, size_t mlen, uint8_t* out) {
  uint8_t full[32];
  Hs h;
  memcpy(h.st, s->seedst, 32);
  h.n = 0;
  h.total = 64;
  hs_upd(h, a->b, 22);
  hs_upd(h, m, mlen);
  hs_fin(h, full);
  memcpy(out, full, N);
}

// R is the first unit. The message hash picks the FORS indices and the hypertree leaf
void hmsg(St* s, const uint8_t* R) {
  uint8_t inner[32], seed[64], dig[32];
  Hs h;
  hs_start(h);
  hs_upd(h, R, N);
  hs_upd(h, s->seed, N);
  hs_upd(h, s->root, N);
  const uint8_t pre[2] = {0, s->ctxlen};
  hs_upd(h, pre, 2);
  hs_upd(h, s->ctx, s->ctxlen);
  hs_upd(h, s->msg, s->mlen);
  hs_fin(h, inner);
  memcpy(seed, R, N);
  memcpy(seed + N, s->seed, N);
  memcpy(seed + 2 * N, inner, 32);
  static const uint8_t ctr[4] = {0, 0, 0, 0};
  hs_start(h);
  hs_upd(h, seed, 64);
  hs_upd(h, ctr, 4);
  hs_fin(h, dig);
  // 30 bytes of the first mgf1 block: md 21, tree 7, leaf 2
  memcpy(s->md, dig, 21);
  uint64_t t = 0;
  for (uint8_t i = 0; i < 7; i++) t = (t << 8) | dig[21 + i];
  s->tree = t & (((uint64_t)1 << 54) - 1);
  s->leaf = (((uint16_t)dig[28] << 8) | dig[29]) & ((1 << HP) - 1);
}

uint16_t fors_idx(const uint8_t* md, uint8_t i) {
  uint16_t v = 0;
  for (uint8_t b = 0; b < A; b++) {
    uint16_t bit = i * A + b;
    v = (v << 1) | ((md[bit >> 3] >> (7 - (bit & 7))) & 1);
  }
  return v;
}

void fors_unit(St* s, uint8_t t, const uint8_t* d) {
  uint16_t idx = fors_idx(s->md, t);
  Adrs a;
  uint32_t w3 = (uint32_t)t * (1u << A) + idx;
  adrs_set(&a, 0, s->tree, T_FORS_TREE, s->leaf, 0, w3);
  uint8_t node[N], buf[2 * N];
  thash(s, &a, d, N, node);
  const uint8_t* auth = d + N;
  for (uint8_t j = 0; j < A; j++) {
    w3 >>= 1;
    adrs_set(&a, 0, s->tree, T_FORS_TREE, s->leaf, j + 1, w3);
    if (((idx >> j) & 1) == 0) {
      memcpy(buf, node, N);
      memcpy(buf + N, auth + j * N, N);
    } else {
      memcpy(buf, auth + j * N, N);
      memcpy(buf + N, node, N);
    }
    thash(s, &a, buf, 2 * N, node);
  }
  memcpy(s->roots + t * N, node, N);
}

void layer_unit(St* s, uint8_t j, const uint8_t* d) {
  uint8_t dig[WL];
  const uint8_t* n = s->node;
  uint32_t cs = 0;
  for (uint8_t i = 0; i < 32; i++) {
    dig[i] = (i & 1) ? (n[i >> 1] & 15) : (n[i >> 1] >> 4);
    cs += 15 - dig[i];
  }
  cs <<= 4;
  dig[32] = (cs >> 12) & 15;
  dig[33] = (cs >> 8) & 15;
  dig[34] = (cs >> 4) & 15;
  Adrs a;
  uint8_t chain[WL * N];
  for (uint8_t i = 0; i < WL; i++) {
    uint8_t x[N];
    memcpy(x, d + i * N, N);
    for (uint8_t c = dig[i]; c < 15; c++) {
      adrs_set(&a, j, s->tree, T_WOTS_HASH, s->leaf, i, c);
      thash(s, &a, x, N, x);
    }
    memcpy(chain + i * N, x, N);
  }
  adrs_set(&a, j, s->tree, T_WOTS_PK, s->leaf, 0, 0);
  uint8_t node[N], buf[2 * N];
  thash(s, &a, chain, WL * N, node);
  const uint8_t* auth = d + WL * N;
  uint32_t w3 = s->leaf;
  for (uint8_t k = 0; k < HP; k++) {
    w3 >>= 1;
    adrs_set(&a, j, s->tree, T_TREE, 0, k + 1, w3);
    if (((s->leaf >> k) & 1) == 0) {
      memcpy(buf, node, N);
      memcpy(buf + N, auth + k * N, N);
    } else {
      memcpy(buf, auth + k * N, N);
      memcpy(buf + N, node, N);
    }
    thash(s, &a, buf, 2 * N, node);
  }
  memcpy(s->node, node, N);
  s->leaf = s->tree & ((1 << HP) - 1);
  s->tree >>= HP;
}

// the unit in buf, the longest step is one layer
void step(St* s) {
  uint8_t u = s->unit;
  if (u == 0) {
    hmsg(s, s->buf);
    return;
  }
  if (u <= K) {
    fors_unit(s, u - 1, s->buf);
    if (u == K) {
      Adrs a;
      adrs_set(&a, 0, s->tree, T_FORS_ROOTS, s->leaf, 0, 0);
      thash(s, &a, s->roots, K * N, s->node);
    }
    return;
  }
  layer_unit(s, u - K - 1, s->buf);
  if (u == UNITS - 1) s->ok = memcmp(s->node, s->root, N) == 0;
}

}  // namespace

bool corium::SlhVerify::begin(const uint8_t* pub, const uint8_t* ctx, size_t ctxLen,
                              const uint8_t* msg, size_t msgLen, size_t sigLen) {
  drop();
  st_ = BAD;
  if (!pub || sigLen != SIG_LEN || ctxLen > CTX_MAX || msgLen > MSG_MAX) return false;
  if ((ctxLen && !ctx) || (msgLen && !msg)) return false;
  s_ = new (std::nothrow) St;
  if (!s_) return false;
  St* s = s_;
  memcpy(s->seed, pub, N);
  memcpy(s->root, pub + N, N);
  s->ctx = ctx;
  s->ctxlen = (uint8_t)ctxLen;
  s->msg = msg;
  s->mlen = (uint16_t)msgLen;
  s->unit = 0;
  s->have = 0;
  s->ok = false;
  Hs h;
  hs_start(h);
  uint8_t z[48];
  memset(z, 0, sizeof(z));
  hs_upd(h, s->seed, N);
  hs_upd(h, z, 48);
  memcpy(s->seedst, h.st, 32);   // 64 bytes in, so no partial block
  st_ = RUN;
  return true;
}

size_t corium::SlhVerify::feed(const uint8_t* d, size_t len) {
  if (!len) return 0;
  if (st_ != RUN) return len;   // dropped, a latched bad stays bad
  St* s = s_;
  if (!d || s->unit == UNITS) {   // no data, or bytes past the signature
    bad();
    return len;
  }
  uint16_t size = unit_size(s->unit);
  size_t n = size - s->have;
  if (n > len) n = len;
  memcpy(s->buf + s->have, d, n);
  s->have += n;
  if (s->have == size) {
    step(s);
    s->unit++;
    s->have = 0;
  }
  return n;
}

bool corium::SlhVerify::final() {
  bool ok = st_ == RUN && s_->unit == UNITS && s_->ok;
  drop();
  st_ = DONE;
  return ok;
}

void corium::SlhVerify::bad() {
  drop();
  st_ = BAD;
}

void corium::SlhVerify::drop() {
  delete s_;
  s_ = nullptr;
}

#endif
