/* A/B for eboot, the config is in ab_cfg.h
 *
 * Redistribution and use is permitted according to the conditions of the
 * 3-clause BSD license to be found in the LICENSE file.
 */

#ifndef AB_H
#define AB_H

#include <stdint.h>
#include <stddef.h>

int ab_image_crc(uint32_t addr, uint32_t* crc);
int ab_copy(uint32_t src, uint32_t dst, uint32_t len);
void ab_boot(const uint32_t* cmd);   // src, dst, len from eboot's RTC command, or NULL

#endif
