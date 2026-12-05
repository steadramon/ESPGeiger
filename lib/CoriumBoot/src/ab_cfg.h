/* A/B config sectors, shared by eboot and the app
 *
 * Redistribution and use is permitted according to the conditions of the
 * 3-clause BSD license to be found in the LICENSE file.
 */

#ifndef AB_CFG_H
#define AB_CFG_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_SECTOR  0x1000
#define AB_GOOD    0x100000   // last-good image
#define AB_CFG     0x200000   // two sectors, the newest seq wins
#define AB_MAX     0x0FE000   // Updater stages at 0x300000 - len, keep it above AB_CFG
#ifndef AB_TRIALS
#define AB_TRIALS  3
#endif
#define AB_MAGIC   0xEBAB0001
#define AB_NONE    0xFFFFFFFF

// elf2bin puts the image length and crc here
#define AB_CRC_LEN 0x1010
#define AB_CRC_VAL 0x1014

struct ab_cfg {
  uint32_t magic;
  uint32_t seq;
  uint32_t src, dst, len;      // copy, len 0 = none
  uint32_t trial;              // crc of the image on trial, 0 = none
  uint32_t good_len, good_crc; // last-good, len 0 = none
  uint32_t crc;                // of the words above
  // 1 -> 0 only, no erase
  uint32_t copied;             // AB_NONE = copy pending
  uint32_t boots;              // trial boots left, a bit each
  uint32_t rolled;             // AB_NONE, else the crc rolled away from
};

// flash, 0 = ok. eboot has the ROM's, the app the core's
int ab_read(uint32_t addr, void* dst, size_t n);
int ab_write(uint32_t addr, const void* src, size_t n);
int ab_erase(uint32_t sector);

uint32_t ab_crc(uint32_t crc, const uint8_t* data, size_t n);   // elf2bin's
int ab_cfg_read(struct ab_cfg* c, uint32_t* at);    // 0 = found
int ab_cfg_write(struct ab_cfg* c, uint32_t* at);   // to the other sector
int ab_image(uint32_t addr, uint32_t* len, uint32_t* crc);   // 0 = the header's own, not checked against the bytes

#ifdef __cplusplus
}
#endif

#endif
