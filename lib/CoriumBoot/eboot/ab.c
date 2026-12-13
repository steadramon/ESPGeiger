/* A/B for eboot: the copy resumes after a power cut, a new image gets AB_TRIALS
 * boots to confirm itself, then the last-good one comes back. The config is ab_cfg.h's
 *
 * Redistribution and use is permitted according to the conditions of the
 * 3-clause BSD license to be found in the LICENSE file.
 */

#include <stdbool.h>
#include "ab_cfg.h"
#include "ab.h"
#include "flash.h"

extern int ets_memcmp(const void* a, const void* b, size_t n);
extern void* ets_memset(void* d, int c, size_t n);
// stock eboot only calls these around a copy, enable with the copy's 0 as the mode
extern void ets_wdt_disable(void);
extern void ets_wdt_enable(uint32_t mode);

static uint8_t buf[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));
static uint8_t buf2[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));
static bool busy;

int ab_read(uint32_t addr, void* dst, size_t n) { return SPIRead(addr, dst, n); }
int ab_write(uint32_t addr, const void* src, size_t n) { return SPIWrite(addr, (void*)src, n); }
int ab_erase(uint32_t sector) { return SPIEraseSector(sector); }

// a normal boot never touches the watchdog
static void work(void) {
  if (!busy) ets_wdt_disable();
  busy = true;
}

static int put(uint32_t at, size_t field, uint32_t v) {
  return ab_write(at + field, &v, sizeof(v));
}

// 0 = the image's own crc checks out: elf2bin's as it is, or with the flash mode byte zeroed
// (Updater sets that one, so a stock bin whose mode it changed matches neither)
int ab_image_crc(uint32_t addr, uint32_t* crc) {
  uint32_t len;
  if (ab_image(addr, &len, crc)) return 1;
  work();
  uint32_t v = 0xffffffff, w = v;
  for (uint32_t off = 0; off < len; off += FLASH_SECTOR_SIZE) {
    uint32_t n = len - off < FLASH_SECTOR_SIZE ? len - off : FLASH_SECTOR_SIZE;
    if (SPIRead(addr + off, buf, (n + 3) & ~3)) return 1;
    if (off == APP_START_OFFSET) ets_memset(buf + (AB_CRC_LEN & 0xfff), 0, 8);
    v = ab_crc(v, buf, n);
    if (off == 0) buf[2] = 0;
    w = ab_crc(w, buf, n);
  }
  return v != *crc && w != *crc;
}

static int copy_sector(uint32_t src, uint32_t dst) {
  if (SPIRead(src, buf, FLASH_SECTOR_SIZE)) return 3;
  // sector 0 is the bootloader, rewritten only when it differs
  if (dst == 0) {
    if (SPIRead(0, buf2, FLASH_SECTOR_SIZE)) return 4;
    if (!ets_memcmp(buf, buf2, FLASH_SECTOR_SIZE)) return 0;
  }
  if (SPIEraseSector(dst / FLASH_SECTOR_SIZE)) return 2;
  if (SPIWrite(dst, buf, FLASH_SECTOR_SIZE)) return 4;
  return 0;
}

int ab_copy(uint32_t src, uint32_t dst, uint32_t len) {
  if ((src | dst) & (FLASH_SECTOR_SIZE - 1)) return 1;
  work();
  // the bootloader goes last: a cut before it leaves this eboot to finish the copy
  for (uint32_t off = dst ? 0 : FLASH_SECTOR_SIZE; off < len; off += FLASH_SECTOR_SIZE) {
    int r = copy_sector(src + off, dst + off);
    if (r) return r;
  }
  return dst || !len ? 0 : copy_sector(src, 0);
}

static void run_copy(struct ab_cfg* c, uint32_t at) {
  uint32_t v;
  if (ab_copy(c->src, c->dst, c->len) || ab_image_crc(c->dst, &v)) return;   // stays pending
  put(at, offsetof(struct ab_cfg, copied), 0);
  c->copied = 0;
}

// an esp8266 image starts with 0xE9, a gzip or anything else is not for us
static int is_image(uint32_t addr) {
  uint32_t w;
  return !SPIRead(addr, &w, sizeof(w)) && (w & 0xff) == 0xE9;
}

static void boot(const uint32_t* cmd) {
  struct ab_cfg c;
  uint32_t at = AB_CFG + FLASH_SECTOR_SIZE;
  if (ab_cfg_read(&c, &at)) ets_memset(&c, 0, sizeof(c));

  // only an app copy of a whole image that fits and checks out. main clears the command, old image boots
  uint32_t len, t, v;
  if (cmd && (cmd[1] || cmd[2] > AB_MAX || !is_image(cmd[0]) || ab_image(cmd[0], &len, &t) || len > cmd[2]
              || ab_image_crc(cmd[0], &v))) cmd = NULL;

  if (cmd) {
    c.src = cmd[0];
    c.dst = 0;
    c.len = cmd[2];
    c.trial = t;
    c.copied = AB_NONE;
    c.boots = (1 << AB_TRIALS) - 1;
    c.rolled = AB_NONE;
    if (ab_cfg_write(&c, &at)) {
      ab_copy(cmd[0], cmd[1], cmd[2]);
      return;
    }
  }
  if (c.magic != AB_MAGIC) return;
  if (c.len && c.copied == AB_NONE) run_copy(&c, at);

  uint32_t now;
  if (!c.trial || SPIRead(AB_CRC_VAL, &now, 4) || now != c.trial) return;   // a USB install isn't ours
  if (c.boots && c.copied != AB_NONE) {
    put(at, offsetof(struct ab_cfg, boots), c.boots >> 1);
    return;
  }

  // out of boots, or the copy won't check out: back to last-good
  uint32_t g;
  if (!c.good_len || c.good_crc == c.trial) return;
  if (ab_image_crc(AB_GOOD, &g) || g != c.good_crc) return;
  c.src = AB_GOOD;
  c.len = c.good_len;
  c.trial = 0;
  c.copied = AB_NONE;
  c.boots = 0;
  c.rolled = now;
  if (ab_cfg_write(&c, &at)) return;
  run_copy(&c, at);
}

// eboot doesn't clear bss
void ab_boot(const uint32_t* cmd) {
  busy = false;
  boot(cmd);
  if (busy) ets_wdt_enable(0);
  busy = false;
}
