// Host test for ab.c: fake NOR flash, power cut at every write
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_cfg.h"
#include "ab.h"
#include "flash.h"

#define FLASH_SIZE 0x400000
#ifndef FAKE_PUYA
#define FAKE_PUYA 0   // 1 = a PUYA chip: a write puts back the bytes it was sent, no AND
#endif
static uint8_t fl[FLASH_SIZE];
static long budget = -1;   // writes/erases left before the cut, -1 = no cut
static long ops;
static long erased0;   // erases of sector 0, the bootloader
static int cut0;   // the cut landed on sector 0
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
  if (budget == 1 && a < FLASH_SECTOR_SIZE) cut0 = 1;
  for (size_t i = 0; i < done; i++) fl[a + i] = FAKE_PUYA ? p[i] : (fl[a + i] & p[i]);
  tick();
  return 0;
}
int SPIEraseSector(uint32_t s) {
  if ((s + 1) * FLASH_SECTOR_SIZE > FLASH_SIZE) return 1;
  if (s == 0) erased0++;
  if (budget == 1 && s == 0) cut0 = 1;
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

// length and crc over the image without them or the flash mode (Updater sets it)
static void seal(int k) {
  uint8_t* p = img[k];
  uint8_t mode = p[2];
  memset(p + AB_CRC_LEN, 0, 8);
  p[2] = 0;
  uint32_t c = ab_crc(0xffffffff, p, ilen[k]);
  p[2] = mode;
  memcpy(p + AB_CRC_LEN, &ilen[k], 4);
  memcpy(p + AB_CRC_VAL, &c, 4);
  icrc[k] = c;
}

// elf2bin's own: the flash mode byte counted
static void seal_stock(int k) {
  uint8_t* p = img[k];
  memset(p + AB_CRC_LEN, 0, 8);
  uint32_t c = ab_crc(0xffffffff, p, ilen[k]);
  memcpy(p + AB_CRC_LEN, &ilen[k], 4);
  memcpy(p + AB_CRC_VAL, &c, 4);
  icrc[k] = c;
}

static void mk(int k) {
  uint8_t* p = img[k];
  for (uint32_t i = 0; i < ilen[k]; i++) p[i] = (uint8_t)(i * 7 + (i >> 9) + k * 101);
  for (uint32_t i = 0; i < 0x1000; i++) p[i] = (uint8_t)(0xE9 ^ i);   // same eboot in all
  seal(k);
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
  seal(2);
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

// Updater sets the flash mode of the staged image to the chip's: still the same image
static void test_mode(void) {
  settled();
  stage(1);
  fl[rtc[0] + 2] ^= 3;
  boot();
  CHECK(running() == 1);
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.copied == 0);
  CHECK(c.trial == icrc[1]);
}

// a bin from the stock build, the crc with the flash mode byte in it
static void test_stock_crc(void) {
  settled();
  uint32_t masked = icrc[1];
  seal_stock(1);
  CHECK(icrc[1] != masked);   // the two crcs differ for this image
  stage(1);
  boot();
  CHECK(running() == 1);
  uint32_t at;
  struct ab_cfg c = cfg(&at);
  CHECK(c.copied == 0);
  CHECK(c.trial == icrc[1]);
  for (int i = 1; i < AB_TRIALS; i++) { boot(); CHECK(running() == 1); }
  boot();
  CHECK(running() == 0);   // and it is on trial like any other
  mk(1);
}

// its mode byte rewritten on the way (the chip's mode is another): matches neither crc, not copied
static void test_stock_mode(void) {
  settled();
  seal_stock(1);
  uint32_t at;
  struct ab_cfg before = cfg(&at);
  stage(1);
  fl[rtc[0] + 2] ^= 3;
  boot();
  CHECK(running() == 0);
  struct ab_cfg c = cfg(&at);
  CHECK(c.seq == before.seq && c.trial == 0);
  mk(1);
}

static void test_stock_flip(void) {
  settled();
  seal_stock(1);
  stage(1);
  fl[rtc[0] + 0x8000] ^= 0x10;
  boot();
  CHECK(running() == 0);
  mk(1);
}

// a staged image that does not start with 0xE9 (a gzip) is not copied, the old one boots on
static void test_not_image(void) {
  settled();
  uint32_t at;
  struct ab_cfg before = cfg(&at);
  stage(1);
  fl[rtc[0]] = 0x1f;
  fl[rtc[0] + 1] = 0x8b;
  boot();
  CHECK(running() == 0);
  struct ab_cfg c = cfg(&at);
  CHECK(c.seq == before.seq && c.trial == 0 && c.copied == 0);
  for (int i = 0; i < 10; i++) boot();
  CHECK(running() == 0);
  // no config yet: none is made for it
  fresh();
  stage(1);
  fl[rtc[0]] = 0x1f;
  boot();
  CHECK(running() == 0);
  c = cfg(&at);
  CHECK(c.magic != AB_MAGIC);
  // another first byte, and the image then sent properly is taken
  stage(1);
  fl[rtc[0]] = 0;
  boot();
  CHECK(running() == 0);
  stage(1);
  boot();
  CHECK(running() == 1);
}

// staged image failing its own crc is not copied
static void test_bad_crc(void) {
  fresh();
  boot();
  stage(1);
  fl[rtc[0] + 0x2000] ^= 1;
  boot();
  CHECK(running() == 0);
  for (int i = 0; i < 10; i++) boot();
  CHECK(running() == 0);
  settled();
  stage(1);
  fl[rtc[0] + 0x2000] ^= 1;
  boot();
  CHECK(running() == 0);
  uint32_t at;
  CHECK(cfg(&at).trial == 0);
}

// an app copy longer than AB_MAX is not copied, last-good stays
static void test_oversize(void) {
  settled();
  uint32_t g;
  stage(1);
  rtc[2] = AB_MAX + FLASH_SECTOR_SIZE;
  boot();
  CHECK(running() == 0);
  CHECK(ab_image_crc(AB_GOOD, &g) == 0);
  stage(1);
  rtc[2] = 0x180000;
  boot();
  CHECK(running() == 0);
  CHECK(ab_image_crc(AB_GOOD, &g) == 0);
}

// a copy that is not for the app (another destination) is not done, nothing makes one
static void test_not_app(void) {
  settled();
  uint8_t was = fl[0x180000];
  stage(1);
  rtc[1] = 0x180000;
  rtc[2] = 0x2000;
  boot();
  CHECK(fl[0x180000] == was);
  CHECK(running() == 0);
  stage(1);
  rtc[1] = 0x1000;   // into the running image
  boot();
  CHECK(running() == 0);
}

// command shorter than the image's length: not copied
static void test_short_cmd(void) {
  fresh();
  boot();
  stage(1);
  rtc[2] = ilen[1] - 0x1000;
  boot();
  CHECK(running() == 0);
  for (int i = 0; i < 10; i++) boot();
  CHECK(running() == 0);
  settled();
  stage(1);
  rtc[2] = ilen[1] - 0x1000;
  boot();
  CHECK(running() == 0);
}

// boots is outside the config crc: flash faults never give more than AB_TRIALS trial boots
static void test_boots_mask(void) {
  settled();
  stage(1);
  boot();   // trial boot 1
  uint32_t at;
  cfg(&at);
  memset(fl + at + offsetof(struct ab_cfg, boots), 0xff, 4);
  int n = 0;
  while (running() == 1 && n < 40) { boot(); n++; }
  CHECK(running() == 0);
  CHECK(n <= AB_TRIALS + 1);   // a fresh trial at most, then the rollback boot
}

// elf2bin's crc, from its own python
static void test_crc(void) {
  uint8_t b[40];
  for (int i = 0; i < 40; i++) b[i] = (uint8_t)i;
  CHECK(ab_crc(0xffffffff, (const uint8_t*)"123456789", 9) == 0x0376e6e7);
  CHECK(ab_crc(0xffffffff, b, 40) == 0xab948752);
}

// a torn sector or one that is not ours is passed over for the other
static void test_cfg_torn(void) {
  fresh();
  struct ab_cfg c;
  memset(&c, 0, sizeof(c));
  uint32_t at = AB_CFG + FLASH_SECTOR_SIZE;
  c.good_len = 1;
  ab_cfg_write(&c, &at);   // seq 1 at AB_CFG
  c.good_len = 2;
  ab_cfg_write(&c, &at);   // seq 2 at AB_CFG + 4k
  fl[AB_CFG + FLASH_SECTOR_SIZE + 12] ^= 1;   // torn: the newest fails its crc
  struct ab_cfg r = cfg(&at);
  CHECK(r.good_len == 1 && at == AB_CFG);
  fl[AB_CFG + FLASH_SECTOR_SIZE + 12] ^= 1;
  r = cfg(&at);
  CHECK(r.good_len == 2 && at == AB_CFG + FLASH_SECTOR_SIZE);
  // not ours, crc fine
  uint32_t bad = 0x12345678;
  memcpy(&r, fl + AB_CFG + FLASH_SECTOR_SIZE, sizeof(r));
  r.magic = bad;
  r.crc = ab_crc(0xffffffff, (const uint8_t*)&r, offsetof(struct ab_cfg, crc));
  memset(fl + AB_CFG + FLASH_SECTOR_SIZE, 0xff, FLASH_SECTOR_SIZE);
  memcpy(fl + AB_CFG + FLASH_SECTOR_SIZE, &r, sizeof(r));
  r = cfg(&at);
  CHECK(r.good_len == 1 && at == AB_CFG);
  // nothing at all
  memset(fl + AB_CFG, 0xff, 2 * FLASH_SECTOR_SIZE);
  CHECK(ab_cfg_read(&r, &at) != 0);
}

// the length at the limits
static void test_image_bounds(void) {
  fresh();
  uint32_t len, crc;
  uint32_t v[2] = {0, 0xabcd};
  const uint32_t cases[] = {AB_CRC_VAL + 4, AB_CRC_VAL + 5, AB_MAX - 1, AB_MAX, AB_MAX + 1, 0, 0xFFFFFFFF};
  const int ok[] = {0, 1, 1, 1, 0, 0, 0};
  for (int i = 0; i < 7; i++) {
    v[0] = cases[i];
    memcpy(fl + AB_CRC_LEN, v, 8);
    int r = ab_image(0, &len, &crc);
    if ((r == 0) != ok[i]) { printf("FAIL image length %x: %d\n", cases[i], r); fails++; return; }
    if (!r) CHECK(len == cases[i] && crc == 0xabcd);
  }
}

// the copy at AB_GOOD is whole, but not the one the config names: not gone back to
static void test_good_stale(void) {
  settled();
  stage(1);
  boot();
  confirm();
  ab_copy(0, AB_GOOD, ilen[1]);   // image 1 saved over the last-good, the config not told
  stage(2);
  for (int i = 0; i < 3 * AB_TRIALS; i++) boot();
  CHECK(running() == 2);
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

// power-on runs sector 0's eboot; 0.14's has no copy to finish, boots what is there
static void power_on(void) {
  if (memcmp(fl, img[0], FLASH_SECTOR_SIZE)) rtc_ok = 0;
  else boot();
}

// back to an image with another eboot: no cut leaves it over half an image
static void test_cut_other_eboot(void) {
  img[2][0x10] ^= 0xff;
  seal(2);
  settled();
  stage(2);
  long base = ops;
  boot();
  long n = ops - base;
  CHECK(running() == 2);
  int on0 = 0;
  for (long k = 1; k <= n; k++) {
    settled();
    stage(2);
    cut0 = 0;
    budget = k;
    boot();
    if (cut0) { on0++; continue; }   // a cut in the bootloader's own sector: USB, as for any eboot
    for (int i = 0; i < 3; i++) power_on();
    int r = running();
    if (r != 0 && r != 2) { printf("FAIL other eboot, cut at write %ld of %ld: running %d\n", k, n, r); fails++; break; }
  }
  img[2][0x10] ^= 0xff;
  mk(2);
  CHECK(on0 == 2);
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
  test_mode();
  test_stock_crc();
  test_stock_mode();
  test_stock_flip();
  test_not_image();
  test_bad_crc();
  test_oversize();
  test_not_app();
  test_short_cmd();
  test_boots_mask();
  test_crc();
  test_cfg_torn();
  test_image_bounds();
  test_good_stale();
  test_cut_update();
  test_cut_rollback();
  test_cut_other_eboot();
  printf("%s, %d failed\n", fails ? "FAIL" : "ok", fails);
  return fails != 0;
}
