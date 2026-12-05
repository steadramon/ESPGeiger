/* A/B config sectors, see ab_cfg.h
 *
 * Redistribution and use is permitted according to the conditions of the
 * 3-clause BSD license to be found in the LICENSE file.
 */

#include "ab_cfg.h"

uint32_t ab_crc(uint32_t crc, const uint8_t* data, size_t n) {
  while (n--) {
    uint8_t c = *data++;
    for (uint32_t i = 0x80; i > 0; i >>= 1) {
      int bit = (crc & 0x80000000) != 0;
      if (c & i) bit = !bit;
      crc <<= 1;
      if (bit) crc ^= 0x04c11db7;
    }
  }
  return crc;
}

static uint32_t cfg_crc(const struct ab_cfg* c) {
  return ab_crc(0xffffffff, (const uint8_t*)c, offsetof(struct ab_cfg, crc));
}

int ab_cfg_read(struct ab_cfg* c, uint32_t* at) {
  struct ab_cfg t;
  int found = 0;
  for (uint32_t a = AB_CFG; a <= AB_CFG + AB_SECTOR; a += AB_SECTOR) {
    if (ab_read(a, &t, sizeof(t))) continue;
    if (t.magic != AB_MAGIC || t.crc != cfg_crc(&t)) continue;
    if (found && (int32_t)(t.seq - c->seq) <= 0) continue;
    for (size_t i = 0; i < sizeof(t) / 4; i++) ((uint32_t*)c)[i] = ((const uint32_t*)&t)[i];   // no memcpy in eboot
    *at = a;
    found = 1;
  }
  if (found) c->boots &= (1u << AB_TRIALS) - 1;   // outside the crc, never more trials than AB_TRIALS
  return !found;
}

// to the other sector, so a cut here leaves the old one
int ab_cfg_write(struct ab_cfg* c, uint32_t* at) {
  uint32_t a = (*at == AB_CFG) ? AB_CFG + AB_SECTOR : AB_CFG;
  c->magic = AB_MAGIC;
  c->seq++;
  c->crc = cfg_crc(c);
  if (ab_erase(a / AB_SECTOR) || ab_write(a, c, sizeof(*c))) return 1;
  *at = a;
  return 0;
}

int ab_image(uint32_t addr, uint32_t* len, uint32_t* crc) {
  uint32_t h[2];
  if (ab_read(addr + AB_CRC_LEN, h, sizeof(h))) return 1;
  if (h[0] <= AB_CRC_VAL + 4 || h[0] > AB_MAX) return 1;
  *len = h[0];
  *crc = h[1];
  return 0;
}
