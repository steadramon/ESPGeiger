/*
  EGLed.cpp - non-blocking LED driver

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
#include "EGLed.h"
#include <EGClock.h>

#ifdef ESP32
#include <driver/ledc.h>
#endif

void EGLed::setClock(MillisFn fn) { EGClock::set(fn); }

#ifdef EGLED_LEDC3

namespace {
  constexpr uint32_t LED_HZ   = 5000;
  constexpr uint8_t  LED_BITS = 8;
  // Classic esp32 keeps hv alone in the high speed group, the rest take the low speed one
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  constexpr uint8_t FIRST_CHANNEL = SOC_LEDC_CHANNEL_NUM;
  constexpr uint8_t END_CHANNEL   = SOC_LEDC_CHANNEL_NUM * 2;
#else
  constexpr uint8_t FIRST_CHANNEL = EGLED_HV_CHANNEL + 1;
  constexpr uint8_t END_CHANNEL   = SOC_LEDC_CHANNEL_NUM;
#endif
  uint8_t s_next_chan = FIRST_CHANNEL;
#if EGLED_APB_CLK
  bool    s_clk_set   = false;
#endif
}  // namespace

uint8_t EGLed::nextChannel() {
#if EGLED_APB_CLK
  // global, refused once any channel is attached, so before the first attach of any user
  if (!s_clk_set) {
    s_clk_set = true;
    ledcSetClockSource(LEDC_USE_APB_CLK);
  }
#endif
  return s_next_chan < END_CHANNEL ? s_next_chan++ : 255;
}

#elif defined(ESP32)

namespace {
  constexpr uint8_t LED_CHANNELS = SOC_LEDC_CHANNEL_NUM;
  constexpr int     LED_HZ       = 5000;
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  constexpr ledc_timer_t LED_TIMER = LEDC_TIMER_0;
#elif SOC_LEDC_CHANNEL_NUM > 6
  // 0 hv, 1 tone, 3 analogWrite (ch 7/6)
  constexpr ledc_timer_t LED_TIMER = LEDC_TIMER_2;
#else
  // 0 hv, 1 tone, 2 analogWrite (ch 5/4)
  constexpr ledc_timer_t LED_TIMER = LEDC_TIMER_3;
#endif
  // Same clock ledcSetup uses, c3/s3 have one source for all timers. Never auto, on s3 the APLL fights I2S
#ifdef SOC_LEDC_SUPPORT_XTAL_CLOCK
  constexpr ledc_clk_cfg_t LED_CLK = LEDC_USE_XTAL_CLK;
#else
  constexpr ledc_clk_cfg_t LED_CLK = LEDC_USE_APB_CLK;
#endif

  uint8_t s_next_chan   = 0;
  bool    s_timer_ready = false;

  void ensure_timer() {
    if (s_timer_ready) return;
    ledc_timer_config_t cfg = {};
    cfg.speed_mode      = LEDC_LOW_SPEED_MODE;
    cfg.duty_resolution = LEDC_TIMER_8_BIT;
    cfg.timer_num       = LED_TIMER;
    cfg.freq_hz         = LED_HZ;
    cfg.clk_cfg         = LED_CLK;
    ledc_timer_config(&cfg);
    s_timer_ready = true;
  }

  uint8_t next_chan() {
    uint8_t c = (uint8_t)(s_next_chan++ % LED_CHANNELS);
#ifndef SOC_LEDC_SUPPORT_HS_MODE
    // Low speed only, skip the hv and tone channels, same numbers as Arduino's
    while (c == EGLED_HV_CHANNEL || c == EGLED_TONE_CHANNEL)
      c = (uint8_t)(s_next_chan++ % LED_CHANNELS);
#endif
    return c;
  }
}  // namespace

#endif  // ESP32

EGLed::EGLed(uint8_t pin, bool low_active)
    : _pin(NO_PIN), _low_active(low_active) {
#ifdef EGLED_LEDC3
  _chan = nextChannel();
#elif defined(ESP32)
  ensure_timer();
  _chan = next_chan();
#endif
  attach(pin, low_active);
}

void EGLed::attach(uint8_t pin, bool low_active) {
  if (pin == NO_PIN) return;
  _low_active = low_active;
#ifdef EGLED_LEDC3
  if (_pin != NO_PIN) ledcDetach(_pin);
  _pin = NO_PIN;
  if (!ledcAttachChannel(pin, LED_HZ, LED_BITS, _chan)) return;   // dark
#elif defined(ESP32)
  ledc_channel_config_t cfg = {};
  cfg.gpio_num   = pin;
  cfg.speed_mode = LEDC_LOW_SPEED_MODE;
  cfg.channel    = (ledc_channel_t)_chan;
  cfg.intr_type  = LEDC_INTR_DISABLE;
  cfg.timer_sel  = LED_TIMER;
  cfg.duty       = 0;
  cfg.hpoint     = 0;
  ledc_channel_config(&cfg);
#else
#ifdef ESP8266
  analogWriteRange(1023);   // core default is 255
#endif
  pinMode(pin, OUTPUT);
#endif
  _pin = pin;
  writeDuty(0);
}

void EGLed::writeDuty(uint8_t duty) {
  if (_pin == NO_PIN) return;
  const uint8_t out = _low_active ? (uint8_t)(255 - duty) : duty;
#ifdef ESP8266
  // 10 bit, +3 so the low end glows
  uint16_t d;
  if (out == 0)        d = 0;
  else if (out == 255) d = 1023;
  else                 d = ((uint16_t)out << 2) + 3;
  analogWrite(_pin, d);
#elif defined(EGLED_LEDC3)
  ledcWrite(_pin, out);   // not ledcWriteChannel, it breaks on 8..15
#elif defined(ESP32)
  // 256 = 100%, 255 leaves one low tick
  const uint32_t d = (out == 255) ? 256u : out;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)_chan, d);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)_chan);
#else
  analogWrite(_pin, out);
#endif
}

void EGLed::blink(uint16_t on_ms, uint16_t off_ms) {
  blinkN(on_ms, off_ms, 1);
}

void EGLed::pulse(uint16_t on_ms) {
  blinkN(on_ms, 1, 1);
}

void EGLed::blinkN(uint16_t on_ms, uint16_t off_ms, uint8_t count) {
  if (count == 0) { off(); return; }
  _on_ms       = on_ms;
  _off_ms      = off_ms;
  _cycles_left = count;
  writeDuty(_brightness);
  _state   = PHASE_ON;
  _next_ms = EGClock::now() + on_ms;
}

void EGLed::fade(uint8_t shift) {
  _fade_shift = shift > 7 ? 7 : shift;
  // Start at 254 at most, 255 detaches pwm on esp8266
  uint8_t start = _brightness > 254 ? 254 : _brightness;
  _fade_value = start;
  writeDuty(_fade_value);
  _state   = PHASE_FADE;
  _next_ms = EGClock::now() + 5;
}

void EGLed::on() {
  _state       = IDLE;
  _cycles_left = 0;
  writeDuty(_brightness);
}

void EGLed::off() {
  _state       = IDLE;
  _cycles_left = 0;
  _fade_value  = 0;
  writeDuty(0);
}

void EGLed::update() {
  if (_state == IDLE) return;
  uint32_t now = EGClock::now();
  if ((int32_t)(now - _next_ms) < 0) return;
  // Fade takes value >> shift off every 5 ms, at least 1
  if (_state == PHASE_FADE) {
    uint8_t delta = _fade_value >> _fade_shift;
    if (delta == 0) delta = 1;
    if (_fade_value <= delta + 1) {
      _fade_value = 0;
      writeDuty(0);
      _state = IDLE;
      return;
    }
    _fade_value = (uint8_t)(_fade_value - delta);
    writeDuty(_fade_value);
    _next_ms = now + 5;
    return;
  }
  if (_state == PHASE_ON) {
    writeDuty(0);
    _state   = PHASE_OFF;
    _next_ms = now + _off_ms;
    return;
  }
  _cycles_left--;
  if (_cycles_left == 0) {
    _state = IDLE;
    return;
  }
  writeDuty(_brightness);
  _state   = PHASE_ON;
  _next_ms = now + _on_ms;
}
