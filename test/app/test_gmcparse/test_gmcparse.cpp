/*
  test_gmcparse - GMC replies: the CPM width from GETVER, a GETCPM and a GETCPS judged by their length and width.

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
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600+Re 2.41"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 1.14"));   // GeigerLog's table, RFC1801 says 4: open
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-300Re 2.10"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-500Re 1.08"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-500Re 1.40"));
}

static void ver_600plus(void) {   // GeigerLog: below firmware 2.4 two bytes, from 2.4 four
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 1.08"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 2.00"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 2.10"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 2.22"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 2.26"));
  TEST_ASSERT_EQUAL_UINT8(2, width("GMC-600+Re 2.39"));
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600+Re 2.40"));
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600+Re 2.41"));
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600+Re 2.52"));
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-600Re 2.26"));   // no plus: the row is the 600+
}

static void ver_bounds(void) {
  TEST_ASSERT_EQUAL_UINT8(0, width("GMC-500+Re 2"));    // 12: a half reply
  TEST_ASSERT_EQUAL_UINT8(4, width("GMC-800Re1.08"));   // 13: the floor, a real GMC-800 reply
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
  const uint8_t b5k[] = { 0, 0, 0x13, 0x89 };                 // 5001: the old invented limit is gone
  const uint8_t at[] = { 0, 0x09, 0x27, 0xC0 }, over[] = { 0, 0x09, 0x27, 0xC1 };   // 600000, 600001
  const uint8_t huge[] = { 0xFF, 0xFF, 0xFF, 0xFF }, w2[] = { 0xFF, 0xFF };
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(b5k, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(5001, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(at, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(600000, v);
  TEST_ASSERT_EQUAL_UINT32(600000, Gmc::MAX_CPM);
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cpm_of(over, 4, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cpm_of(huge, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(600000, v);   // nothing written on a range fault
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cpm_of(w2, 2, 2, &v));   // 2 bytes: the type is the limit
  TEST_ASSERT_EQUAL_UINT32(65535, v);
}

static void cps_width(void) {
  uint32_t v = 99;
  const uint8_t b4[] = { 0, 0, 0, 0x1C }, b2[] = { 0x80, 0x1C };
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(b4, 4, 4, &v));      // RFC1801 example, 28
  TEST_ASSERT_EQUAL_UINT32(28, v);
  v = 99;
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(b2, 2, 2, &v));      // GeigerLog: top bit set, 28
  TEST_ASSERT_EQUAL_UINT32(28, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_LONG, Gmc::cps_of(b4, 4, 2, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cps_of(b2, 2, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_LONG, Gmc::cps_of(b4, 3, 2, &v));    // one over
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cps_of(b4, 3, 4, &v));   // one under
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cps_of(b4, 0, 2, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cps_of(b4, 4, 3, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_SHORT, Gmc::cps_of(b4, 4, 4, nullptr));
  TEST_ASSERT_EQUAL_UINT32(28, v);   // nothing written on a bad read
}

static void cps_mask(void) {
  uint32_t v = 0;
  const uint8_t ff[] = { 0xFF, 0xFF }, c0[] = { 0xC0, 0x00 }, hi[] = { 0x40, 0x01 }, top[] = { 0x3F, 0xFF };
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(ff, 2, 2, &v));
  TEST_ASSERT_EQUAL_UINT32(16383, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(c0, 2, 2, &v));      // only the reserved bits
  TEST_ASSERT_EQUAL_UINT32(0, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(hi, 2, 2, &v));
  TEST_ASSERT_EQUAL_UINT32(1, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(top, 2, 2, &v));
  TEST_ASSERT_EQUAL_UINT32(16383, v);
}

static void cps_limit(void) {
  uint32_t v = 0;
  const uint8_t at[] = { 0, 0, 0x27, 0x10 }, over[] = { 0, 0, 0x27, 0x11 };   // 10000, 10001
  const uint8_t huge[] = { 0xFF, 0xFF, 0xFF, 0xFF }, hi[] = { 0x80, 0, 0, 0 };
  TEST_ASSERT_EQUAL_UINT32(10000, Gmc::MAX_CPS);
  TEST_ASSERT_EQUAL_INT(Gmc::R_OK, Gmc::cps_of(at, 4, 4, &v));
  TEST_ASSERT_EQUAL_UINT32(10000, v);
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cps_of(over, 4, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cps_of(huge, 4, 4, &v));
  TEST_ASSERT_EQUAL_INT(Gmc::R_RANGE, Gmc::cps_of(hi, 4, 4, &v));   // 4 bytes are not masked
  TEST_ASSERT_EQUAL_UINT32(10000, v);
}

// replies of the lengths in the string against a table width: what each got (U use, W wait, B bad, A adopt), the width and the lock at the end
static void takes(uint8_t table, const char* lens, const char* want, uint8_t width, bool lock) {
  uint8_t w = table, cand = 0;
  bool l = false;
  char got[16] = {0};
  for (uint8_t i = 0; lens[i]; i++) {
    Gmc::Take t = Gmc::width_take((uint8_t)(lens[i] - '0'), &w, &cand, &l);
    got[i] = "UWBA"[t];
  }
  TEST_ASSERT_EQUAL_STRING(want, got);
  TEST_ASSERT_EQUAL_UINT8(width, w);
  TEST_ASSERT_EQUAL(lock, l);
}

static void take_agree(void) {
  takes(4, "4", "U", 4, false);          // one reply: used, not locked yet
  takes(4, "44", "UU", 4, true);
  takes(2, "222", "UUU", 2, true);
}

static void take_table_wrong(void) {     // the unit answers the other width
  takes(4, "2", "W", 4, false);          // first: not used
  takes(4, "22", "WA", 2, true);         // second in a row: adopted, used
  takes(4, "222", "WAU", 2, true);
  takes(2, "44", "WA", 4, true);         // wrong the other way
}

static void take_truncated(void) {       // a half reply is not a width
  takes(4, "24", "WU", 4, false);        // 2 then 4: the table stands
  takes(4, "2444", "WUUU", 4, true);
  takes(2, "42", "WU", 2, false);
}

static void take_disagree(void) {        // never two the same
  takes(4, "242", "WUW", 4, false);
  takes(4, "2424", "WUWU", 4, false);
}

static void take_locked(void) {          // a locked width does not move
  takes(4, "442", "UUB", 4, true);
  takes(4, "2224", "WAUB", 2, true);
  takes(2, "224", "UUB", 2, true);
}

static void take_other_lengths(void) {   // 0, 1, 3, 5 and more are bad and count for nothing
  takes(4, "3", "B", 4, false);
  takes(4, "1", "B", 4, false);
  takes(4, "5", "B", 4, false);
  takes(4, "0", "B", 4, false);
  takes(4, "232", "WBA", 2, true);       // a bad one does not break a pair, it is no reply of a length (a fault in use, then a reconnect)
  takes(4, "3", "B", 4, false);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(ver_generations);
  RUN_TEST(ver_600plus);
  RUN_TEST(ver_bounds);
  RUN_TEST(ver_junk);
  RUN_TEST(cpm_width);
  RUN_TEST(cpm_limit);
  RUN_TEST(cps_width);
  RUN_TEST(cps_mask);
  RUN_TEST(cps_limit);
  RUN_TEST(take_agree);
  RUN_TEST(take_table_wrong);
  RUN_TEST(take_truncated);
  RUN_TEST(take_disagree);
  RUN_TEST(take_locked);
  RUN_TEST(take_other_lengths);
  return UNITY_END();
}
