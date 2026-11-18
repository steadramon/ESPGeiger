/*
  test_gmcparse - GMC replies: the CPM width from GETVER, a GETCPM judged by its length.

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

#include <unity.h>
#include <Arduino.h>
#include <string.h>

#include "GeigerInput/GmcParse.h"

void setUp(void)    {}
void tearDown(void) {}

static uint8_t width(const char* s) { return Gmc::ver_width((const uint8_t*)s, (uint8_t)strlen(s)); }

static void ver_generations(void) {
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-500+Re 2.28"));
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600+Re 2.01"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 1.14"));   // GeigerLog's table, RFC1801 says 4: open
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-300Re 2.10"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-500Re 1.08"));
}

static void ver_bounds(void) {
  TEST_ASSERT_EQUAL_UINT8(0, width("GMC-500+Re 2."));   // 13: a half reply
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-300Re 2.10"));                              // 14
  const uint8_t big[Gmc::VER_MAX + 1] = { 'G', 'M', 'C', '-', '5', '0', '0', '+', 'R', 'e', ' ', '2', '.', '2', '8' };
  TEST_ASSERT_EQUAL_UINT8(4, Gmc::ver_width(big, Gmc::VER_MAX));
  TEST_ASSERT_EQUAL_UINT8(0, Gmc::ver_width(big, Gmc::VER_MAX + 1));
  TEST_ASSERT_EQUAL_UINT8(0, Gmc::ver_width(nullptr, 15));
}

static void ver_junk(void) {
  TEST_ASSERT_EQUAL_UINT8(0, width("XMC-500+Re 2.28"));
  TEST_ASSERT_EQUAL_UINT8(0, width("GMC-700+Re 2.28"));
  TEST_ASSERT_EQUAL_UINT8(0, width("GMC-500+Re 2.\x01\x02"));
}

static void cpm_width(void) {
  uint32_t v = 99;
  const uint8_t b4[] = { 0, 0, 0x02, 0x58 }, b2[] = { 0x02, 0x58 };
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(b4, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(600, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(b2, 2, 2, &v));
  TEST_ASSERT_EQUAL_UINT32(600, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cpm_of(b4, 2, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_LONG, Gmc::cpm_of(b4, 4, 2, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cpm_of(b4, 4, 3, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_LONG, Gmc::cpm_of(b4, 3, 2, &v));    // one byte over
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cpm_of(b4, 3, 4, &v));   // one byte under
  TEST_ASSERT_EQUAL_UINT32(600, v);   // nothing written on a bad read
}

static void cpm_limit(void) {
  uint32_t v = 0;
  const uint8_t at[] = { 0, 0, 0x13, 0x88 }, over[] = { 0, 0, 0x13, 0x89 }, huge[] = { 0xFF, 0xFF, 0xFF, 0xFF };
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(at, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(5000, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cpm_of(over, 4, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cpm_of(huge, 4, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cpm_of(huge, 2, 2, &v));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(ver_generations);
  RUN_TEST(ver_bounds);
  RUN_TEST(ver_junk);
  RUN_TEST(cpm_width);
  RUN_TEST(cpm_limit);
  return UNITY_END();
}
