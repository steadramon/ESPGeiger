/*
  MathUtil.h - Small numeric helpers shared across modules.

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

#ifndef CORIUM_MATHUTIL_H
#define CORIUM_MATHUTIL_H

#include <math.h>
#include <stdint.h>
#include <string.h>

template <typename T>
constexpr T clamp(T v, T lo, T hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

// 0-100 -> 0..top, squared since eyes see more change at the low end
inline uint32_t brightnessCurve(uint32_t pct, uint32_t top) {
  if (pct > 100) pct = 100;
  return (pct * pct * top + 5000) / 10000;
}

// Not NaN or inf. Tests the bits as an int, so no soft-float call
inline bool isFinite(float v) {
  uint32_t b;
  memcpy(&b, &v, sizeof(b));
  return (b & 0x7F800000u) != 0x7F800000u;
}

// 0-1000, a part past whole gives 1000
inline uint16_t perMille(uint32_t part, uint32_t whole) {
  if (whole == 0) return 0;
  if (part >= whole) return 1000;
  return (uint16_t)(((uint64_t)part * 1000u) / whole);
}

inline int16_t sat16(int32_t v) {
  if (v >  32767) v =  32767;
  if (v < -32768) v = -32768;
  return (int16_t)v;
}

// 7/8 old, 1/8 new
inline uint32_t ema8(uint32_t avg, uint32_t v) {
  return (avg * 7 + v) >> 3;
}

// A NAN avg takes v, a NAN v keeps avg
inline float emaNan(float avg, float v, float alpha) {
  if (isnan(v)) return avg;
  if (isnan(avg)) return v;
  return avg * (1.0f - alpha) + v * alpha;
}

// p to sea level at altM m, p / (1 - altM / 44330) ^ 5.255. Degree 7 fit over 0..9000 m,
// within 0.0003 hPa of powf at 1100 hPa, keeps powf's 2.6 KB out
inline float seaLevel(float p, uint16_t altM) {
  float x = (float)altM * (1.0f / 44330.0f);
  float k = 1641.52515f;
  k = k * x - 244.272949f;
  k = k * x + 248.028275f;
  k = k * x + 72.2966614f;
  k = k * x + 40.2670479f;
  k = k * x + 16.4214745f;
  k = k * x + 5.2551322f;
  k = k * x + 0.999999762f;
  return p * k;
}

// Marsaglia 13/17/5, 0 stays 0
inline uint32_t xorshift32(uint32_t x) {
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return x;
}

// folds a hwid into a seed, hi ^ lo
inline uint32_t fold32(uint64_t v) {
  return (uint32_t)(v ^ (v >> 32));
}

#endif
