// Host test for ab.c: fake NOR flash, power cut at every write
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_cfg.h"
#include "ab.h"
#include "flash.h"

#define FLASH_SIZE 0x400000
static uint8_t fl[FLASH_SIZE];
static long budget = -1;   // writes/erases left before the cut, -1 = no cut
static long ops;
static long erased0;   // erases of sector 0, the bootloader
static jmp_buf cut;

static void tick(void) {
  ops++;
  if (budget > 0 && --budget == 0) longjmp(cut, 1);
}

int SPIRead(uint32_t a, void* d, size_t n) {
  if (a + n > FLASH_SIZE) return 1;
  memcpy(d, fl + a, n);
  return 0;
}
int SPIWrite(uint32_t a, void* s, size_t n) {
  if (a + n > FLASH_SIZE || (a & 3) || (n & 3)) return 1;
  const uint8_t* p = s;
  size_t done = (budget == 1) ? n / 2 : n;   // a cut lands halfway
  for (size_t i = 0; i < done; i++) fl[a + i] &= p[i];
  tick();
  return 0;
}
int SPIEraseSector(uint32_t s) {
  if ((s + 1) * FLASH_SECTOR_SIZE > FLASH_SIZE) return 1;
  if (s == 0) erased0++;
  memset(fl + s * FLASH_SECTOR_SIZE, 0xff, budget == 1 ? FLASH_SECTOR_SIZE / 2 : FLASH_SECTOR_SIZE);
  tick();
  return 0;
}
int ets_memcmp(const void* a, const void* b, size_t n) { return memcmp(a, b, n); }
void* ets_memcpy(void* d, const void* s, size_t n) { return memcpy(d, s, n); }
void* ets_memset(void* d, int c, size_t n) { return memset(d, c, n); }
static int wdt_off, wdt_on, wdt_mode = -1;
void ets_wdt_disable(void) { wdt_off++; }
void ets_wdt_enable(uint32_t mode) { wdt_on++; wdt_mode = (int)mode; }

// the device: RTC survives a reset, not a power cut
static uint32_t rtc[3];
static int rtc_ok;

static int boot(void) {
  if (setjmp(cut)) { rtc_ok = 0; budget = -1; return 1; }
  if (rtc_ok) { ab_boot(rtc); rtc_ok = 0; } else ab_boot(NULL);
  budget = -1;
  return 0;
}

static uint8_t img[3][0x90000];
static uint32_t ilen[3] = {0x8F123, 0x8C456, 0x8A789};
static uint32_t icrc[3];

static void mk(int k) {
  uint8_t* p = img[k];
  for (uint32_t i = 0; i < ilen[k]; i++) p[i] = (uint8_t)(i * 7 + (i >> 9) + k * 101);
  for (uint32_t i = 0; i < 0x1000; i++) p[i] = (uint8_t)(0xE9 ^ i);   // same eboot in all
  memset(p + AB_CRC_LEN, 0, 8);
  uint32_t c = ab_crc(0xffffffff, p, ilen[k]);
  memcpy(p + AB_CRC_LEN, &ilen[k], 4);
  memcpy(p + AB_CRC_VAL, &c, 4);
  icrc[k] = c;
}

static void usb(int k) {   // esptool write at 0
  memset(fl, 0xff, (ilen[k] + 0xfff) & ~0xfff);
  memcpy(fl, img[k], ilen[k]);
}

static void stage(int k) {   // what Updater does
  uint32_t r = (ilen[k] + 0xfff) & ~0xfff;
  uint32_t a = 0x300000 - r;
  memset(fl + a, 0xff, r);
  memcpy(fl + a, img[k], ilen[k]);
  rtc[0] = a; rtc[1] = 0; rtc[2] = ilen[k];
  rtc_ok = 1;
}

// which whole image runs, -1 = broken
static int running(void) {
  uint32_t v;
  if (ab_image_crc(0, &v)) return -1;
  for (int k = 0; k < 3; k++) if (v == icrc[k]) return k;
  return -1;
}

static struct ab_cfg cfg(uint32_t* at) {
  struct ab_cfg c;
  memset(&c, 0, sizeof(c));
  *at = AB_CFG + FLASH_SECTOR_SIZE;
  ab_cfg_read(&c, at);
  return c;
}

// the app side, 0.15
static void confirm(void) {
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  c.trial = 0;
  c.len = 0;
  ab_cfg_write(&c, &at);
}
static void save_good(void) {
  uint32_t at, v;
  ab_image_crc(0, &v);
  uint32_t len = 0;
  memcpy(&len, fl + AB_CRC_LEN, 4);
  ab_copy(0, AB_GOOD, len);
  struct ab_cfg c = cfg(&at);
  c.good_len = len;
  c.good_crc = v;
  c.len = 0;
  ab_cfg_write(&c, &at);
}

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); fails++; return; } } while (0)

static void fresh(void) {
  memset(fl, 0xff, FLASH_SIZE);
  rtc_ok = 0;
  budget = -1;
  usb(0);
}

// A runs, confirmed and saved as last-good
static void settled(void) {
  fresh();
  boot();
  confirm();
  save_good();
}

static void test_update(void) {
  fresh();
  stage(1);
  CHECK(boot() == 0);
  CHECK(running() == 1);
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.trial == icrc[1]);
  CHECK(c.copied == 0);
  CHECK(c.boots == ((1u << AB_TRIALS) - 1) >> 1);
}

static void test_confirm(void) {
  settled();
  stage(1);
  boot();
  confirm();
  for (int i = 0; i < 20; i++) boot();
  CHECK(running() == 1);
}

static void test_rollback(void) {
  settled();
  stage(1);
  boot();   // trial boot 1
  for (int i = 1; i < AB_TRIALS; i++) { boot(); CHECK(running() == 1); }
  boot();
  CHECK(running() == 0);
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.rolled == icrc[1]);
  CHECK(c.trial == 0);
  for (int i = 0; i < 10; i++) boot();
  CHECK(running() == 0);
}

static void test_no_good(void) {
  fresh();
  boot();
  stage(1);
  for (int i = 0; i < 20; i++) boot();
  CHECK(running() == 1);
}

static void test_bad_good(void) {
  settled();
  fl[AB_GOOD + 0x5000] ^= 1;   // last-good no longer checks out
  stage(1);
  for (int i = 0; i < 20; i++) boot();
  CHECK(running() == 1);
}

static void test_usb(void) {
  settled();
  stage(1);
  for (int i = 0; i < AB_TRIALS; i++) boot();
  usb(2);   // stale trial for 1 left in the config
  for (int i = 0; i < 20; i++) boot();
  CHECK(running() == 2);
}

static void test_reset_mid_copy(void) {
  settled();
  stage(1);
  budget = 40;
  if (setjmp(cut) == 0) ab_boot(rtc);   // a reset: the RTC command stays
  budget = -1;
  CHECK(rtc_ok == 1);
  boot();
  CHECK(running() == 1);
}

static void test_bad_copy(void) {
  settled();
  stage(1);
  fl[rtc[0] + 0x8000] ^= 1;   // staging rots after the md5 check
  boot();
  CHECK(running() == 0);
}

static void test_too_big(void) {
  fresh();
  boot();
  stage(1);
  rtc[2] = AB_MAX + 1;
  boot();
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.magic != AB_MAGIC);
}

static void test_seq_wrap(void) {
  fresh();
  struct ab_cfg c;
  memset(&c, 0, sizeof(c));
  uint32_t at = AB_CFG + FLASH_SECTOR_SIZE;
  c.seq = 0xFFFFFFFE;
  c.good_len = 1;
  ab_cfg_write(&c, &at);   // seq ffffffff at AB_CFG
  c.good_len = 2;
  ab_cfg_write(&c, &at);   // seq 0 at AB_CFG + 4k
  struct ab_cfg r = cfg(&at);
  CHECK(r.seq == 0);
  CHECK(r.good_len == 2);
}

// every write of the update boot, cut there, then boot until settled
// same image back on trial: nothing to roll back to, no bogus report
static void test_same_image(void) {
  settled();
  stage(0);
  for (int i = 0; i <= AB_TRIALS + 2; i++) boot();
  CHECK(running() == 0);
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.rolled == AB_NONE);
}

// sector 0 is rewritten only when the new image carries another eboot
static void test_sector0(void) {
  settled();
  stage(1);
  erased0 = 0;
  boot();
  CHECK(running() == 1);
  CHECK(erased0 == 0);
  img[2][0x10] ^= 0xff;   // another eboot
  {
    uint8_t* p = img[2];
    memset(p + AB_CRC_LEN, 0, 8);
    uint32_t c = ab_crc(0xffffffff, p, ilen[2]);
    memcpy(p + AB_CRC_LEN, &ilen[2], 4);
    memcpy(p + AB_CRC_VAL, &c, 4);
    icrc[2] = c;
  }
  stage(2);
  boot();
  CHECK(running() == 2);
  CHECK(erased0 == 1);
  CHECK(fl[0x10] == img[2][0x10]);
  img[2][0x10] ^= 0xff;
  mk(2);
}

// a normal boot leaves the watchdog alone; work is wrapped once, enabled with mode 0 as stock
static void test_wdt(void) {
  settled();
  wdt_off = wdt_on = 0;
  boot();
  boot();
  CHECK(wdt_off == 0 && wdt_on == 0);
  stage(1);
  boot();
  CHECK(wdt_off == 1 && wdt_on == 1 && wdt_mode == 0);
  confirm();
  wdt_off = wdt_on = 0;
  boot();
  CHECK(wdt_off == 0 && wdt_on == 0);
}

static void test_cut_update(void) {
  settled();
  stage(1);
  long base = ops;
  boot();
  long n = ops - base;
  CHECK(n > 10);
  for (long k = 1; k <= n; k++) {
    settled();
    stage(1);
    budget = k;
    boot();
    for (int i = 0; i < 3; i++) boot();
    int r = running();
    if (r != 0 && r != 1) { printf("FAIL cut at write %ld of %ld: running %d\n", k, n, r); fails++; return; }
  }
}

static void test_cut_rollback(void) {
  settled();
  stage(1);
  for (int i = 0; i < AB_TRIALS; i++) boot();
  long base = ops;
  boot();
  long n = ops - base;
  CHECK(running() == 0);
  for (long k = 1; k <= n; k++) {
    settled();
    stage(1);
    for (int i = 0; i < AB_TRIALS; i++) boot();
    budget = k;
    boot();
    for (int i = 0; i < 3; i++) boot();
    if (running() != 0) { printf("FAIL rollback cut at write %ld of %ld: running %d\n", k, n, running()); fails++; return; }
  }
}

int main(void) {
  for (int k = 0; k < 3; k++) mk(k);
  test_update();
  test_confirm();
  test_rollback();
  test_no_good();
  test_bad_good();
  test_usb();
  test_reset_mid_copy();
  test_bad_copy();
  test_too_big();
  test_seq_wrap();
  test_same_image();
  test_sector0();
  test_wdt();
  test_cut_update();
  test_cut_rollback();
  printf("%s, %d failed\n", fails ? "FAIL" : "ok", fails);
  return fails != 0;
}
