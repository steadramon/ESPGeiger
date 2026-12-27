/*
  HV.cpp - HV generator and feedback class

  Copyright (C) 2023 @steadramon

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
#ifdef ESPG_HV

#include <EGHttpServer.h>
#include "HV.h"
#include "App/AppKeys.h"
#include "App/FeatureBits.h"
#include "App/Health.h"
#include "App/MeasureIds.h"
#include "Counter/Counter.h"
#include "Corium/Console/Console.h"
#include "Corium/Logger/Logger.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Module/Registry.h"
#include "Corium/Measure/Measure.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Util/MathUtil.h"
#include "Corium/System/PinSafety.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Words.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/RtcMap.h"
#include "Corium/Platform/Chip.h"
#if CORIUM_HAS_LEDC
#include "hal/clk_gate_ll.h"
#include "soc/ledc_struct.h"
#if CORIUM_ARDUINO3
#include "driver/ledc.h"
#include "driver/gpio.h"
#if HV_GUARD
#include "soc/gpio_struct.h"
#endif
#endif
#endif
#if defined(ESPG_HV_ADC) && CORIUM_ARDUINO3 && CORIUM_ESP32_CLASSIC
#define HV_OWN_CALI 1
#else
#define HV_OWN_CALI 0
#endif
#if HV_OWN_CALI
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#endif
#include "GeigerInput/GeigerInput.h"
#if !GEIGER_IS_PULSE(GEIGER_TYPE)
#error "ESPG_HV needs a pulse build"
#endif
#if CORIUM_HAS_TIMER1
#ifndef EG_TIMER1
#error "ESP8266 HV runs on EGTimer1 (EG_TIMER1)"
#endif
#ifndef EG_TIMER1_PWM
#error "ESPG_HV needs EG_TIMER1_PWM"
#endif
#include <EGTimer1.h>
#include "Corium/System/AppHooks.h"
// Stop the PWM on a crash, the NMI would keep driving the gate while the stack prints
void corium::AppHooks::onCrash() { EGTimer1::pwm_stop(); }
#endif
#include "Corium/WebPortal/WebPortal.h"
#include "HVJS_BUNDLE.gz.h"
#include "App/Notice.h"

#if defined(EG_HVREGS) && CORIUM_HAS_LEDC
#define HV_REGS 1
#endif

CORIUM_PSTR(HV_NOTICE, "HV fault");
CORIUM_PSTR(K_DUTY,   "duty");
CORIUM_PSTR(K_OFFSET, "offset");
CORIUM_PSTR(K_TARGET, "target");
#ifdef ESPG_HV_ADC
CORIUM_PSTR(K_OV_V,   "ov_v");
CORIUM_PSTR(K_OV_S,   "ov_s");
CORIUM_PSTR(K_TRIM_MAX, "trim_max");
CORIUM_PSTR(K_TRIM_S, "trim_s");
CORIUM_PSTR(K_SETTLE_S, "settle_s");
CORIUM_PSTR(K_BOOT_S, "boot_s");
#if CORIUM_HAS_ADC_MV && !defined(ESPGEIGER_HW32) && !defined(HV_RATIO_MV)
#define HV_RATIO_MV
#endif
#ifdef HV_RATIO_MV
CORIUM_PSTR(K_RATIO_MV, "ratio_mv");
#endif
#endif


HV hv;
CORIUM_REGISTER_FEATURE(hv, FEAT_HV)

CORIUM_PSTR(HW_L_FRQ, "PWM frequency");
CORIUM_PSTR(HW_H_FRQ, "HV generator frequency (Hz)");
CORIUM_PSTR(HW_L_DTY, "PWM duty");
CORIUM_PSTR(HW_H_DTY, "HV generator duty, out of " STR(HV_PWM_MAX));
#ifdef ESPG_HV_ADC
CORIUM_PSTR(HW_L_RAT, "Divider ratio");
CORIUM_PSTR(HW_H_RAT, "Voltage divider ratio, 0 = off");
CORIUM_PSTR(HW_L_OFF, "Divider offset");
CORIUM_PSTR(HW_H_OFF, "Voltage divider offset");
CORIUM_PSTR(HW_L_TGT, "HV target");
CORIUM_PSTR(HW_H_TGT, "Auto-trim duty toward this target voltage, 0 = open loop");
#endif

static const corium::Pref HW_PREF_ITEMS[] PROGMEM = {
  {EG_K_FREQ,  HW_L_FRQ, HW_H_FRQ, STR(GEIGERHW_FREQ), nullptr, GEIGERHW_MIN_FREQ, GEIGERHW_MAX_FREQ, 0, corium::P_UINT, corium::P_ADVANCED},
  {K_DUTY,     HW_L_DTY, HW_H_DTY, STR(GEIGERHW_DUTY), nullptr, 1, GEIGERHW_MAX_DUTY, 0, corium::P_UINT, corium::P_ADVANCED},
#ifdef ESPG_HV_ADC
  {EG_K_RATIO, HW_L_RAT, HW_H_RAT, STR(GEIGERHW_ADC_RATIO),  nullptr, 0,    GEIGERHW_MAX_RATIO, 0, corium::P_INT, corium::P_ADVANCED},
  {K_OFFSET,   HW_L_OFF, HW_H_OFF, STR(GEIGERHW_ADC_OFFSET), nullptr, -100, 100,   0, corium::P_INT, corium::P_ADVANCED},
  {K_TARGET,   HW_L_TGT, HW_H_TGT, "0", nullptr, 0, GEIGERHW_MAX_V, 0, corium::P_UINT, 0},
  {K_OV_V,     nullptr,  nullptr,  STR(GEIGERHW_OV_V), nullptr, 0, 2000, 0, corium::P_UINT, corium::P_HIDDEN},
  {K_OV_S,     nullptr,  nullptr,  STR(GEIGERHW_OV_S), nullptr, 1, 60, 0, corium::P_UINT, corium::P_HIDDEN},
  {K_TRIM_MAX, nullptr,  nullptr,  STR(GEIGERHW_TRIM_MAX), nullptr, 0, 20, 0, corium::P_UINT, corium::P_HIDDEN},
  // at least HV_TRIM_N so each step sees the result of the last one
  {K_TRIM_S,   nullptr,  nullptr,  STR(GEIGERHW_TRIM_S), nullptr, HV_TRIM_N, 120, 0, corium::P_UINT, corium::P_HIDDEN},
  {K_SETTLE_S, nullptr,  nullptr,  STR(GEIGERHW_SETTLE_S), nullptr, 0, 600, 0, corium::P_UINT, corium::P_HIDDEN},
  {K_BOOT_S,   nullptr,  nullptr,  STR(GEIGERHW_BOOT_S), nullptr, 0, 1800, 0, corium::P_UINT, corium::P_HIDDEN},
#ifdef HV_RATIO_MV
  {K_RATIO_MV, nullptr,  nullptr,  "0", nullptr, 0, 1, 0, corium::P_UINT, corium::P_HIDDEN},
#endif
#endif
};

static const corium::PrefGroup HW_PREF_GROUP PROGMEM = {
  "espghw", "HV Generator", 1,
  HW_PREF_ITEMS,
  sizeof(HW_PREF_ITEMS) / sizeof(HW_PREF_ITEMS[0]),
  corium::P_CAT_SYSTEM | corium::P_CAT_BOARD, nullptr, 0,
};

const corium::PrefGroup* HV::prefsGroup() { return &HW_PREF_GROUP; }

#ifdef ESPG_HV_ADC
// Without the ratio_mv flag the stored ratio is an old raw count, convert it to mV
static int stored_ratio() {
  int r = (int)corium::Prefs::getInt("espghw", EG_K_RATIO);
#ifdef HV_RATIO_MV
  if (!corium::Prefs::getUInt("espghw", K_RATIO_MV)) r = hv_ratio_to_mv(r, GEIGERHW_ADC_RATIO, GEIGERHW_MAX_RATIO);
#endif
  return r;
}
#endif

void HV::onPrefsLoaded() {
  set_freq((int)corium::Prefs::getUInt("espghw", EG_K_FREQ));
  set_duty((int)corium::Prefs::getUInt("espghw", K_DUTY));
  clear_ov();
#ifdef ESPG_HV_ADC
  set_vd_ratio(stored_ratio());
  set_vd_offset((int)corium::Prefs::getInt("espghw", K_OFFSET));
  set_hv_target((uint16_t)corium::Prefs::getUInt("espghw", K_TARGET));
  _ov_v = hv_ov_limit(corium::Prefs::getUInt("espghw", K_OV_V), GEIGERHW_OV_V);
#if GEIGERHW_OV_V > 0
#define OV_ZERO "default"
#else
#define OV_ZERO "off"
#endif
  _ov_trip_s = (uint8_t)corium::Prefs::getUInt("espghw", K_OV_S);
  _trim_max = (uint8_t)corium::Prefs::getUInt("espghw", K_TRIM_MAX);
  _trim_s = (uint8_t)corium::Prefs::getUInt("espghw", K_TRIM_S);
  _settle_s = (uint16_t)corium::Prefs::getUInt("espghw", K_SETTLE_S);
  _boot_s = (uint16_t)corium::Prefs::getUInt("espghw", K_BOOT_S);
  corium::Log::console(PSTR("HV: freq: %d duty: %d vd: %d target: %d"), _freq, _duty, _vd_ratio, _hv_target);
  if (_ov_v != GEIGERHW_OV_V) {
    corium::Log::console(PSTR("HV: Overvoltage cut-off %u V, build default %u V (0 = " OV_ZERO ")"),
                         _ov_v, (unsigned)GEIGERHW_OV_V);
  }
#else
  corium::Log::console(PSTR("HV: freq: %d duty: %d"), _freq, _duty);
#endif
}

// A new freq or duty goes through the same safe path as /hvset
void HV::onPrefsSaved() {
  int f = (int)corium::Prefs::getUInt("espghw", EG_K_FREQ);
  int d = (int)corium::Prefs::getUInt("espghw", K_DUTY);
  if ((f != _freq || d != _duty) && !apply_freq_duty_safe(f, d)) return;
  onPrefsLoaded();
}

// legacy import
static const corium::LegacyAlias HW_LEGACY[] PROGMEM = {
  {"freq",   "freq"},
  {"duty",   "duty"},
#ifdef ESPG_HV_ADC
  {"ratio",  "ratio"},
  {"offset", "offset"},
#endif
  {},
};
corium::LegacyRows HV::legacyAliases() { return HW_LEGACY; }

HV::HV() {
}

#if !CORIUM_HAS_TIMER1 && !CORIUM_ARDUINO3
#define HV_WRITE(pin, d)  ledcWrite(EGLED_HV_CHANNEL, d)
#define HV_DETACH(pin)    ledcDetachPin(pin)
#endif
#if CORIUM_ARDUINO3
// 1 = classic esp32: HV owns the high speed group, 2.0.17 calls, AUTO clock
// 0 = Arduino ledc api and its global clock (APB on classic, see EGLed)
#ifndef HV_CLK_AUTO
#define HV_CLK_AUTO 1
#endif
#if HV_CLK_AUTO && defined(SOC_LEDC_SUPPORT_HS_MODE)
#define HV_OWN_GROUP 1
#endif
#if HV_CLK_AUTO && CORIUM_ESP32_CLASSIC && !defined(HV_OWN_GROUP)
#error "classic esp32 HV runs the high speed group itself (SOC_LEDC_SUPPORT_HS_MODE), or build -DHV_CLK_AUTO=0"
#endif

static void gate_off();   // below

static bool s_attached;   // set_freq before begin() only keeps the number
static constexpr int HV_LATCH_MS = 20;   // two periods at 100 Hz: a duty of 0 is in before the pin is let go
static_assert(HV_LATCH_MS * GEIGERHW_MIN_FREQ >= 2000, "HV_LATCH_MS is under two periods at GEIGERHW_MIN_FREQ");

// stopped timer latches no duty. Classic: an update waits for an earlier one (ledc_ll_set_duty_start)
static bool hv_paused() {
  return LEDC.timer_group[0].timer[LEDC.channel_group[0].channel[EGLED_HV_CHANNEL].conf0.timer_sel].conf.pause;
}

// 0 by register, no IDF update call (classic waits in it). Timer must run or it never latches
static bool hv_zero() {
  auto& ch = LEDC.channel_group[0].channel[EGLED_HV_CHANNEL];
  if (hv_paused()) return false;
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  if (ch.conf1.duty_start) return false;   // an update is still waiting
#endif
  ch.duty.duty = 0;
  ch.conf1.duty_start = 1;
  return true;
}

#if HV_GUARD
// what the chip holds for HV: timer, divider, resolution, clock, pause, pad matrix word,
// output enable, idle level, duty. Duty is HV's last write (s_duty), rest as the attach left it
struct HvLedc {
  uint32_t div, pad, duty;
  uint8_t timer, res, clk, pause, out, idle;
};
static HvLedc s_set;
static uint32_t s_duty;       // HV's last write, as the register holds it
static uint32_t s_guard_at;   // fastMillis, the next look

static HvLedc hv_read(int pin) {
  auto& ch = LEDC.channel_group[0].channel[EGLED_HV_CHANNEL];
  unsigned t = ch.conf0.timer_sel;
  auto& tm = LEDC.timer_group[0].timer[t].conf;
  HvLedc r;
  r.timer = (uint8_t)t;
  r.div = tm.clock_divider;
  r.res = tm.duty_resolution;
  r.pause = tm.pause;
  r.out = ch.conf0.sig_out_en;
  r.idle = ch.conf0.idle_lv;   // ledc_stop(.., 1) holds the pad high
  r.duty = ch.duty.duty >> 4;
  r.pad = GPIO.func_out_sel_cfg[pin].val;   // signal, invert and enable
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  r.clk = tm.tick_sel;   // the high speed timer picks its own
#else
  r.clk = LEDC.conf.apb_clk_sel;   // c3: the one global clock
#endif
  return r;
}

static bool hv_same(const HvLedc& r) {
  if (r.pause || r.div != s_set.div || r.timer != s_set.timer || r.res != s_set.res || r.clk != s_set.clk || r.pad != s_set.pad) return false;
  return r.out == s_set.out && r.idle == s_set.idle && r.duty == s_duty;
}

// after the timer config and the attach, what the chip holds for it. The next look is a period on
static void hv_note(int pin) {
  s_set = hv_read(pin);
  s_guard_at = corium::fastMillis() + HV_GUARD_MS;
}

// retune writes divider and clock only, rest kept
static void hv_renote(int pin) {
  HvLedc r = hv_read(pin);
  s_set.div = r.div;
  s_set.clk = r.clk;
}
#endif

// all bits set is full on, as ledcWrite did
static inline uint32_t hv_reg(int duty) {
  uint32_t d = (uint32_t)duty;
  return d == (uint32_t)HV_PWM_MAX ? d + 1 : d;
}

#ifdef HV_OWN_GROUP
// EGLed takes the low speed group, high speed is HV's: no Arduino attach, one timer config
// then the pin, as 2.0.17. Pin never live on a clock that isn't the final one, starts at 0
static bool hv_timer(int, int freq) {
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_HIGH_SPEED_MODE;
  t.timer_num = LEDC_TIMER_0;   // channel 0's, (chan / 2) % 4
  t.duty_resolution = (ledc_timer_bit_t)HV_PWM_BITS;
  t.freq_hz = (uint32_t)freq;
  t.clk_cfg = LEDC_AUTO_CLK;
  return ledc_timer_config(&t) == ESP_OK;
}

static void hv_write(int pin, int duty) {
  if (pin < 0 || !s_attached || hv_paused()) return;
  uint32_t d = hv_reg(duty);
  ledc_set_duty(LEDC_HIGH_SPEED_MODE, (ledc_channel_t)EGLED_HV_CHANNEL, d);
  ledc_update_duty(LEDC_HIGH_SPEED_MODE, (ledc_channel_t)EGLED_HV_CHANNEL);
#if HV_GUARD
  s_duty = d;
#endif
}

static bool hv_attach(int pin, int freq) {
  gate_off();
  if (!hv_timer(pin, freq)) return false;
  ledc_channel_config_t c = {};
  c.gpio_num = pin;
  c.speed_mode = LEDC_HIGH_SPEED_MODE;
  c.channel = (ledc_channel_t)EGLED_HV_CHANNEL;
  c.timer_sel = LEDC_TIMER_0;
  c.intr_type = LEDC_INTR_DISABLE;
  c.duty = 0;   // not the one it had, 2.0.17 took that
  c.hpoint = 0;
  if (ledc_channel_config(&c) != ESP_OK) return false;
  s_attached = true;
#if HV_GUARD
  s_duty = 0;
  hv_note(pin);
#endif
  return true;
}

// pad low first, then the 0 and channel off by register, as gate_off
static void hv_raw_off(int pin) {
  gpio_set_level((gpio_num_t)pin, 0);
  pinMatrixOutDetach((uint8_t)pin, false, false);
  hv_zero();   // the timer runs on, the 0 latches by itself
  gate_off();
  s_attached = false;
}

static void hv_detach(int pin) {
  if (!s_attached) return;
  if (hv_paused()) {   // the 0 can't latch
    hv_raw_off(pin);
    return;
  }
  hv_write(pin, 0);
  delay(HV_LATCH_MS);
  pinMatrixOutDetach((uint8_t)pin, false, false);
  s_attached = false;
}
#else
static bool hv_timer(int pin, int freq) {
  return ledcChangeFrequency((uint8_t)pin, (uint32_t)freq, HV_PWM_BITS) != 0;
}

// Arduino 3 takes the pin, 0 as a channel would be GPIO0
static void hv_write(int pin, int duty) {
  if (pin < 0 || !s_attached || hv_paused()) return;
  ledcWrite((uint8_t)pin, (uint32_t)duty);
#if HV_GUARD
  s_duty = hv_reg(duty);
#endif
}

static bool hv_attach(int pin, int freq) {
  gate_off();
  if (!ledcAttachChannel((uint8_t)pin, (uint32_t)freq, HV_PWM_BITS, EGLED_HV_CHANNEL)) return false;
  s_attached = true;
  hv_write(pin, 0);   // the attach took the duty the channel had
#if HV_GUARD
  hv_note(pin);
#endif
  return true;
}

// pad low first (bus is ledc, digitalWrite does nothing), then 0 and channel off by register as gate_off. Core's tables last
static void hv_raw_off(int pin) {
  gpio_set_level((gpio_num_t)pin, 0);
  pinMatrixOutDetach((uint8_t)pin, false, false);
  bool zero = hv_zero();
  gate_off();
  if (zero) delay(HV_LATCH_MS);   // the detach pauses the timer, the 0 latches first
  ledcDetach((uint8_t)pin);
  s_attached = false;
}

// detach pauses the timer: 0 in first or the next attach takes the old duty
static void hv_detach(int pin) {
  if (!s_attached) return;
  if (hv_paused()) {   // the 0 can't latch
    hv_raw_off(pin);
    return;
  }
  hv_write(pin, 0);
  delay(HV_LATCH_MS);
  ledcDetach((uint8_t)pin);
  s_attached = false;
}
#endif
#define HV_WRITE(pin, d)  hv_write(pin, d)
#define HV_DETACH(pin)    hv_detach(pin)
#endif

#if HV_REGS
// rig only: the HV timer and channel as the chip has them, the same line on 2.0.17 and Arduino 3
static bool s_regs;   // after begin()
static void hv_regs(const char* why, int freq) {
  auto& ch = LEDC.channel_group[0].channel[EGLED_HV_CHANNEL];
  unsigned t = ch.conf0.timer_sel;
  auto& tm = LEDC.timer_group[0].timer[t].conf;
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  unsigned tick = tm.tick_sel;   // 1 APB, 0 REF_TICK
#else
  unsigned tick = 0;   // c3: the global clock only
#endif
  corium::Log::console(PSTR("HVREGS %s f %d timer %u div %u tick %u gclk %u res %u duty %u hp %u out %u"),
                       why, freq, t, (unsigned)tm.clock_divider, tick, (unsigned)LEDC.conf.apb_clk_sel,
                       (unsigned)tm.duty_resolution, (unsigned)ch.duty.duty, (unsigned)ch.hpoint.hpoint,
                       (unsigned)ch.conf0.sig_out_en);
}
#endif

bool HV::set_freq(int freq) {
  freq = clamp(freq, GEIGERHW_MIN_FREQ, GEIGERHW_MAX_FREQ);
#if CORIUM_HAS_TIMER1
  force_write();  // loop() posts freq and duty together
#else
#if HV_GUARD
  guard_look();   // a change made before this retune is seen, not taken in by it
#endif
#ifdef GEIGERHW_MAX_ON_US
  // Old duty at a lower freq means a longer on-time, so cap the duty first
  int cap = hv_duty_cap(freq, GEIGERHW_MAX_ON_US);
  if (_cur_duty > cap) {
    HV_WRITE(_pwm_pin, cap);
    _cur_duty = cap;
  }
#endif
  // returns 0 if refused, the old timer keeps running
#if CORIUM_ARDUINO3
  if (s_attached && !hv_timer(_pwm_pin, freq)) {
#else
  if (!ledcChangeFrequency(EGLED_HV_CHANNEL, freq, HV_PWM_BITS)) {
#endif
    pwm_off(freq);
    return false;
  }
#if HV_GUARD
  if (s_attached) hv_renote(_pwm_pin);
#endif
#endif
  _freq = freq;
#if HV_REGS
  if (s_regs) hv_regs("freq", freq);
#endif
  return true;
}

#if !CORIUM_HAS_TIMER1
// Same as a failed pwm_begin
void HV::pwm_off(int freq) {
  corium::Log::console(PSTR("HV: PWM can't run %d Hz - HV inactive"), freq);
  if (_pwm_pin >= 0) {
    HV_DETACH(_pwm_pin);
    pinMode(_pwm_pin, OUTPUT);
    digitalWrite(_pwm_pin, LOW);
  }
  _pwm_pin = -1;
  corium::Registry::every(this, 0);
}
#endif

int HV::max_duty() const {
  int top = GEIGERHW_MAX_DUTY;
#ifdef GEIGERHW_MAX_ON_US
  int cap = hv_duty_cap(_freq, GEIGERHW_MAX_ON_US);
  if (cap < top) top = cap;
#endif
#if !CORIUM_HAS_TIMER1
  // ledc writes 1023 as full on, EGTimer1 keeps its own off time
  int low = HV_PWM_MAX - 1 - hv_duty_cap(_freq, HV_MIN_OFF_US);
  if (low < top) top = low;
#endif
  return top;
}

void HV::set_duty(int duty) {
  _duty = clamp(duty, 1, max_duty());
}

void HV::clear_ov() {
  if (_ov_trip) corium::Log::console(PSTR("HV: Overvoltage cut-off cleared"));
  _ov_trip = false;
  _over_s = 0;
  _duty_trim = 0;
  if (!latched())   // a latch stays till restart
    Notice::end(HV_NOTICE);
  force_write();
}

void HV::write_duty() {
  if (latched()) return;   // pin has been released
  // Duty 1 while tripped or held
  int eff_duty = (_ov_trip || _held) ? 1 : clamp(_duty + _duty_trim, 1, max_duty());
#ifdef ESPGEIGER_HW32
  eff_duty = hv_ramp_duty(eff_duty, _ramp, GEIGERHW_RAMP_S);
#endif
  if (_cur_duty == eff_duty) return;
#if CORIUM_HAS_TIMER1
  EGTimer1::pwm_set((uint32_t)_freq, (uint32_t)eff_duty, HV_PWM_MAX);
#else
  HV_WRITE(_pwm_pin, eff_duty);
#endif
  _cur_duty = eff_duty;
}

// Write the duty now, HV::loop doesn't run during OTA
void HV::hold(bool restarting) {
  _held = true;
#ifdef ESPGEIGER_HW32
  _ramp = 0;   // soft start again if the OTA fails
#endif
#if CORIUM_ARDUINO3
  if (!restarting) write_duty();   // a second write inside a period waits for the first
#else
  write_duty();
#endif
  if (!restarting) return;
#if CORIUM_HAS_TIMER1
  EGTimer1::pwm_stop();   // leaves the pin low
#else
  HV_WRITE(_pwm_pin, 0);
#endif
}

void HV::release_hold() {
  _held = false;
  force_write();
  write_duty();
}

static void hv_lifecycle(corium::Lifecycle::Event e) {
  if (e == corium::Lifecycle::OTA_FAILED) hv.release_hold();
  else hv.hold(e == corium::Lifecycle::SHUTDOWN);
}

void HV::set_pwm_pin(int pin) {
#ifdef ESP8266
  if (pin == 16) {
    corium::Log::console(PSTR("HV: pin=16 unsafe (no PWM on GPIO16)"));
    pin = -1;
  }
#endif
  pin = corium::PinSafety::take(pin, corium::PinSafety::USE_OUT, PSTR("HV"));
  _pwm_pin = pin;
  if (pin < 0) return;
  // Hold the gate low until begin(), in safe mode too
  pinMode(pin, OUTPUT);
  digitalWrite(pin, LOW);
}

#ifdef HV_RATIO_MV
// One-off move to a mV ratio, ratio and flag in one write.
// If it's refused the stored ratio stays raw and is still converted when read.
static void ratio_to_mv(int mv) {
  if (corium::Prefs::getUInt("espghw", K_RATIO_MV)) return;
  int raw = (int)corium::Prefs::getInt("espghw", EG_K_RATIO);
  // Both ratio and flag, or neither
  if (!corium::Prefs::putInt("espghw", EG_K_RATIO, mv) || !corium::Prefs::putUInt("espghw", K_RATIO_MV, 1)) {
    corium::Prefs::revert("espghw");
    return;
  }
  if (mv != raw) corium::Log::console(PSTR("HV: Ratio %d now %d (mV), check it"), raw, mv);
  (void)corium::Prefs::commit(false);   // if it fails both stay pending and go with the next save
}
#endif

#if CORIUM_HAS_LEDC
// A crash or restart only resets the CPU, LEDC keeps driving the gate at its last duty.
// Runs before setup and the pin isn't known until prefs load, so registers only (the driver's state was in RAM)
__attribute__((constructor)) static void gate_off() {
  if (!periph_ll_periph_enabled(PERIPH_LEDC_MODULE)) return;   // cold power on, already off
  // group 0: esp32 high speed, c3 low speed
  LEDC.channel_group[0].channel[EGLED_HV_CHANNEL].conf0.idle_lv = 0;
  LEDC.channel_group[0].channel[EGLED_HV_CHANNEL].conf0.sig_out_en = 0;
#if !SOC_LEDC_SUPPORT_HS_MODE
  LEDC.channel_group[0].channel[EGLED_HV_CHANNEL].conf0.low_speed_update = 1;   // low speed waits for this
#endif
}
#endif

void HV::begin() {
  if (_pwm_pin < 0) {
    corium::Log::console(PSTR("HV: PWM pin disabled (-1) - HV inactive"));
    corium::Registry::every(this, 0);
  } else {
    corium::Log::console(PSTR("HV: PWM Setup on pin %d"), _pwm_pin);
#if CORIUM_HAS_TIMER1
    pinMode(_pwm_pin, OUTPUT);
    digitalWrite(_pwm_pin, LOW);
    if (!EGTimer1::pwm_begin(_pwm_pin)) {
      corium::Log::console(PSTR("HV: Pin %d can't run the PWM - HV inactive"), (int)_pwm_pin);
      _pwm_pin = -1;
      corium::Registry::every(this, 0);
    }
#else
#if CORIUM_ARDUINO3
    if (!hv_attach(_pwm_pin, _freq)) pwm_off(_freq);
#else
    if (ledcSetup(EGLED_HV_CHANNEL, _freq, HV_PWM_BITS)) ledcAttachPin(_pwm_pin, EGLED_HV_CHANNEL);
    else pwm_off(_freq);
#endif
#endif
#if HV_REGS
    if (_pwm_pin >= 0) {
      s_regs = true;
      hv_regs("begin", _freq);
    }
#endif
    if (_pwm_pin >= 0) {
      corium::Lifecycle::on(hv_lifecycle);
      corium::Registry::every(this, LOOP_MS);
    }
  }
#ifdef ESPG_HV_ADC
  hvReading.begin();
#ifdef HV_RATIO_MV
  ratio_to_mv(_vd_ratio);
#endif
  _settle.set(corium::fastMillis() + (unsigned long)_boot_s * 1000UL);
  restore_trim();
#endif
}

// Health bits 4-6, only when the board has a reading
static void note_health(HV& h) {
  bool on = h.get_pwm_pin() >= 0 && h.get_vd_ratio() != 0;
  health().put(H_HV, on ? (uint16_t)(h.hv_low() << H_HV_LOW |
                                     h.ov_tripped() << H_HV_HIGH |
                                     h.fb_fault() << H_HV_FB) : 0);
}

void HV::loop(unsigned long now) {
#ifdef ESPG_HV_ADC
  sample_adc();
#endif
#if HV_GUARD
  check_guard();
#endif
#if CORIUM_HAS_TIMER1
  check_handler();
#endif
#if CORIUM_HAS_TIMER1 || defined(ESPG_HV_ADC)
  if (++_pass < LOOP_SLOW) return;
  _pass = 0;
#endif
#if CORIUM_HAS_TIMER1 && defined(EG_TIMER1_STATS)
  EGTimer1::stats_tick();
#endif
#ifdef ESPGEIGER_HW32
  check_feedback();   // sample is from last second's duty. Ratio 0 doesn't turn this check off
  if (_ramp < GEIGERHW_RAMP_S) _ramp++;
  note_low();
#endif
  if (_pwm_pin >= 0) write_duty();
  note_health(*this);
#ifdef ESPG_HV_ADC
  adc_second(now);
#endif
}

#ifdef ESPG_HV_ADC
void HV::adc_second(unsigned long now) {
  if (_settle.due(now)) _settle.clear();   // clear once due, else it goes wrong after the millis() wrap
  if (_vd_ratio == 0) {
    _adc_n = 0;
    return;
  }
  bool settled = gcounter.is_warm() && !_settle.armed();
  int volts = read_hv();
  check_overvoltage(volts);
  if (_hv_target > 0 && !_ov_trip && settled) trim_step();
}
#endif

#if CORIUM_HAS_TIMER1
// A stalled Timer1 handler can leave the pin high, stop it and restart a few times
void HV::check_handler() {
  if (_pwm_pin < 0) return;
  uint32_t n = EGTimer1::entries();
  bool stalled = EGTimer1::pwm_running() && n == _t1_entries;
  _t1_entries = n;
  if (!stalled) return;
  EGTimer1::pwm_stop();
  if (_t1_restarts >= PWM_RESTARTS) {
    corium::Log::console(PSTR("HV: PWM handler stopped - pin held low"));
    return;
  }
  _t1_restarts++;
  EGTimer1::restart();
  EGTimer1::pwm_begin(_pwm_pin);
  force_write();
  write_duty();
  corium::Log::console(PSTR("HV: PWM handler stopped - restarted (%u of %u)"),
                       (unsigned)_t1_restarts, (unsigned)PWM_RESTARTS);
}
#endif

#if HV_GUARD
// anything else on HV's timer, channel or pad (tone(), analogWrite()): gate off, like a feedback fault
bool HV::guard_look() {
  if (!s_attached || hv_same(hv_read(_pwm_pin))) return false;
  _guard_fault = true;
  hv_raw_off(_pwm_pin);
#ifdef ESPG_HV_ADC
  unstash_trim();   // learned beside someone else's waveform
#endif
  pinMode(_pwm_pin, OUTPUT);
  digitalWrite(_pwm_pin, LOW);
  corium::Log::console(PSTR("HV: LEDC changed behind HV, off until restart"));
  corium::Registry::emit(TOPIC_FAULT);
  Notice::show(HV_NOTICE);
  return true;
}

void HV::check_guard() {
  if (!s_attached || !corium::dueEvery(corium::fastMillis(), s_guard_at, HV_GUARD_MS)) return;
  guard_look();
}
#endif

#ifdef ESPG_HV_ADC
#if HV_OWN_CALI
static adc_cali_handle_t s_cali = nullptr;
static bool s_cali_looked = false;

// no eFuse cal: core 3 reads 0, core 2 took 1100 mV
static uint32_t adc_mv(uint8_t pin) {
  if (!s_cali_looked) {
    s_cali_looked = true;
    adc_cali_line_fitting_efuse_val_t ef;
    adc_unit_t unit;
    adc_channel_t chan;
    if (adc_cali_scheme_line_fitting_check_efuse(&ef) == ESP_OK && ef == ADC_CALI_LINE_FITTING_EFUSE_VAL_DEFAULT_VREF &&
        adc_oneshot_io_to_channel(pin, &unit, &chan) == ESP_OK) {
      adc_cali_line_fitting_config_t cfg = {};
      cfg.unit_id = unit;
      cfg.atten = ADC_ATTEN_DB_12;   // as analogRead
      cfg.bitwidth = ADC_BITWIDTH_12;
      cfg.default_vref = 1100;
      (void)adc_cali_create_scheme_line_fitting(&cfg, &s_cali);
    }
  }
  if (!s_cali) return analogReadMilliVolts(pin);
  int mv = 0;
  (void)adc_cali_raw_to_voltage(s_cali, analogRead(pin), &mv);
  return (uint32_t)mv;
}
#endif

// Median gets rid of the ADC spikes from WiFi
void HV::sample_adc() {
  if (_adc_n >= HV_ADC_MAX) return;
#if HV_OWN_CALI
  _adc[_adc_n++] = adc_mv(GEIGER_VFEEDBACKPIN);
#elif CORIUM_HAS_ADC_MV
  _adc[_adc_n++] = analogReadMilliVolts(GEIGER_VFEEDBACKPIN);   // calibrated, ratio in mV
#else
  _adc[_adc_n++] = analogRead(GEIGER_VFEEDBACKPIN);
#endif
}

int HV::read_hv() {
  int volts = hv_volts(_vd_ratio, hv_median2(_adc, _adc_n), 2, _vd_offset);
  _adc_n = 0;
  // Ring sums in 16 bits, clamp so a mis-set ratio reads high instead of wrapping low
  uint16_t v = (uint16_t)clamp(volts, 0, (int)(UINT16_MAX / HV_TRIM_N));
  hvReading.add(v);
  _hv_prev = v;
  return volts;
}

// Uses the raw reading, not the average, so it trips within seconds
void HV::check_overvoltage(int volts) {
  if (_ov_trip) return;
  _over_s = hv_over_count(_over_s, volts, _ov_v);
  if (_over_s < _ov_trip_s) return;
  _ov_trip = true;
  unstash_trim();   // a restart starts the trim from 0, not from the trip's
  if (_pwm_pin >= 0) write_duty();
  corium::Log::console(PSTR("HV: %d V is over the %u V limit - duty held at minimum until settings are saved"),
                       volts, _ov_v);
  corium::Registry::emit(TOPIC_FAULT);
  Notice::show(HV_NOTICE);
}

#ifdef ESPGEIGER_HW32
// An open divider reads ~0 while driving, an open low leg reads the top of the ADC
void HV::check_feedback() {
  if (latched() || _pwm_pin < 0 || !_adc_n) return;
  int mv = (int)(hv_median2(_adc, _adc_n) / 2);
  _fb_bad_s = hv_bad_count(_fb_bad_s, mv, _cur_duty > 1, GEIGERHW_FB_LOW_MV, GEIGERHW_FB_HIGH_MV);
  if (_fb_bad_s < GEIGERHW_FB_BAD_S) return;
  _fb_fault = true;
  HV_WRITE(_pwm_pin, 0);   // 2.0.17: the detach has no 0 of its own, keep
  HV_DETACH(_pwm_pin);
  pinMode(_pwm_pin, INPUT);   // base pull-down holds it off
  corium::Log::console(PSTR("HV: Feedback %d mV out of range, off until restart"), mv);
  corium::Registry::emit(TOPIC_FAULT);
  Notice::show(HV_NOTICE);
}
#endif

static int trim_band(int ratio) {
  int band = hvtrim_band(ratio);
  return band < GEIGERHW_TRIM_BAND_MIN ? GEIGERHW_TRIM_BAND_MIN : band;
}

#ifdef ESPGEIGER_HW32
// Uses last second's reading
void HV::note_low() {
  if (latched()) return;
  bool top = _hv_target > 0 && _vd_ratio > 0 && hv_no_room(_duty, _duty_trim, _trim_max, max_duty());
  int err = (int)_hv_target - (int)hvReading.get();
  _low_s = hv_low_count(_low_s, err, trim_band(_vd_ratio), top);
}
#endif

// One duty step every trim_s when outside the band, up to +-trim_max
void HV::trim_step() {
  if (latched() || ++_trim_age_s < _trim_s) return;
  _trim_age_s = 0;
  int err = (int)_hv_target - (int)hvReading.get();
  int band = trim_band(_vd_ratio);
  int8_t old_trim = _duty_trim;
  if      (err >  band && _duty_trim <  _trim_max) _duty_trim++;
  else if (err < -band && _duty_trim > -_trim_max) _duty_trim--;
  if (_duty_trim != old_trim) {
    corium::Log::console(PSTR("HV: Trim %d -> %d (err %d, band %d)"), old_trim, _duty_trim, err, band);
    stash_trim();
  }
}

// Trim kept in RTC memory over a restart, lost on a power cut
namespace {
constexpr uint32_t TRIM_RTC_MAGIC = 0xCAFE7121;  // bump on layout change
struct TrimRtc { uint32_t magic; uint32_t freq; uint16_t duty, target, ratio; int8_t trim; uint8_t pad; };
CORIUM_RTC_SLOT(TrimSlot, TrimRtc, corium::RtcMap::APP2_AT, corium::RtcMap::APP2_WORDS);
}

void HV::stash_trim() {
  TrimSlot::write(TrimRtc{TRIM_RTC_MAGIC, (uint32_t)_freq, (uint16_t)_duty, _hv_target,
                          (uint16_t)_vd_ratio, _duty_trim, 0});
}

void HV::unstash_trim() { TrimSlot::clear(); }

// Only restore it if duty, freq, target and ratio match what it was learned at
void HV::restore_trim() {
  TrimRtc r;
  if (!TrimSlot::read(r) || r.magic != TRIM_RTC_MAGIC) return;
  if (r.freq != (uint32_t)_freq || r.duty != _duty || r.target != _hv_target || r.ratio != _vd_ratio) return;
  _duty_trim = (int8_t)clamp((int)r.trim, -(int)_trim_max, (int)_trim_max);
}
#endif

bool HV::apply_freq_duty_safe(int new_freq, int new_duty) {
  if (_pwm_pin >= 0) {
#if CORIUM_HAS_TIMER1
    EGTimer1::pwm_set((uint32_t)_freq, 1, HV_PWM_MAX);
#else
    HV_WRITE(_pwm_pin, 1);
#endif
    delay(20);
  }
  if (!set_freq(new_freq)) return false;
  set_duty(new_duty);
  force_write();
  _duty_trim = 0;
  if (_pwm_pin >= 0) write_duty();   // now, not on the next second
  _settle.set(corium::fastMillis() + (unsigned long)_settle_s * 1000UL);
  return true;
}

// Returns false if any put is refused, the rest are still saved
bool HV::saveconfig() {
  bool ok = corium::Prefs::putInt("espghw", EG_K_FREQ, _freq);
  ok &= corium::Prefs::putInt("espghw", K_DUTY, _duty);
#ifdef ESPG_HV_ADC
#ifdef HV_RATIO_MV
  // mV ratio only goes in with its flag, if refused the stored one still reads the same
  uint32_t was = corium::Prefs::getUInt("espghw", K_RATIO_MV);
  bool mv = corium::Prefs::putUInt("espghw", K_RATIO_MV, 1) && corium::Prefs::putInt("espghw", EG_K_RATIO, _vd_ratio);
  if (!mv && !was) (void)corium::Prefs::putUInt("espghw", K_RATIO_MV, 0);
  ok &= mv;
#else
  ok &= corium::Prefs::putInt("espghw", EG_K_RATIO, _vd_ratio);
#endif
  ok &= corium::Prefs::putInt("espghw", K_OFFSET, _vd_offset);
  ok &= corium::Prefs::putInt("espghw", K_TARGET, _hv_target);
#endif
  return corium::Prefs::commitSoon(corium::fastMillis()) && ok;
}

extern const char HV_STATUS_PAGE_BODY[] PROGMEM = R"HTML(
<canvas id=g1></canvas><div id=g2></div>
<div class="a aw">
<strong>Disconnect your tube before adjusting! This reading is indicative only.</strong> Confirm with your HV meter.
</div>
<table><tr><th><label for=freq>PWM frequency:</label></th><td><input type="range" id="freq" min=")HTML" STR(GEIGERHW_MIN_FREQ) R"HTML(" max=")HTML" STR(GEIGERHW_MAX_FREQ) R"HTML(" step="100" value="50"><input id="sfreq" aria-label=Frequency class=mt type="number" min=")HTML" STR(GEIGERHW_MIN_FREQ) R"HTML(" max=")HTML" STR(GEIGERHW_MAX_FREQ) R"HTML(" style="width:6em"> Hz</td></tr>
<tr><th><label for=duty>PWM duty:</label></th><td><input type="range" id="duty" min="1" max=")HTML" STR(GEIGERHW_MAX_DUTY) R"HTML(" value="50"><input id="sduty" aria-label=Duty class=mt type="number" min="1" max=")HTML" STR(GEIGERHW_MAX_DUTY) R"HTML(" style="width:6em"> <small id="pduty" data-fs=")HTML" STR(HV_PWM_MAX) R"HTML("></small></td></tr>
<tr><th><label for=ratio>Divider ratio:</label></th><td><input id="ratio" value="-" type="number" min="0" max=")HTML" STR(GEIGERHW_MAX_RATIO) R"HTML("> <small>(0 = off)</small></td></tr>
<tr><th><label for=tgt>HV target:</label></th><td><input id="tgt" value="-" type="number" min="0" max=")HTML" STR(GEIGERHW_MAX_V) R"HTML("> V <small>(0 = open loop) <span id="strim" role=status></span></small></td></tr>

<tr><td><button id="submit" disabled>Loading...</button></td></tr></table>
)HTML"
#if !CORIUM_HAS_FEW_SOCKETS
R"HTML(<script src="/pgjs)HTML" CORIUM_CACHE_BUST R"HTML("></script>
)HTML"
#endif
R"HTML(<script src="/hvjs)HTML" CORIUM_CACHE_BUST R"HTML("></script>
)HTML";

#if !EG_GZ_HVJS_BUNDLE
extern const char hvJS[] PROGMEM = R"JS(
var e=new Graph("g1",["Volts"],"V","g2",5,null,0,!0,!0,5,15),
G1=byID('g1'),G2=byID('g2'),
FQ=byID('freq'),DU=byID('duty'),RT=byID('ratio'),TG=byID('tgt'),
SF=byID('sfreq'),SD=byID('sduty'),PD=byID('pduty'),ST=byID('strim'),SB=byID('submit'),
TRow=TG.closest('tr'),
M=['','(overvoltage cut-off: save to retry)','(feedback fault: HV off until restart)','(at its limit, still under target: raise duty or lower target)'],
ge=!0,inited=!1;
e.av=3;
function showGraph(on){if(on===ge)return;ge=on;var d=on?'':'none';G1.style.display=d;G2.style.display=d;TRow.style.display=d}
var hvK=live('/hvjson',1e3,function(s){
  if(s==null){ST.textContent='(not updating)';return 1e3}
  var o=JSON.parse(s);
  showGraph(o.ratio>0);
  if(o.ratio>0)e.update([o.volts]);
  if(!inited){
    inited=!0;
    if(o.fmax)FQ.max=SF.max=o.fmax;
    if(o.dmax)DU.max=SD.max=o.dmax;
    FQ.value=o.freq;DU.value=o.duty;RT.value=o.ratio;TG.value=o.target;
    SF.value=o.freq;SD.value=o.duty;ton();
    SB.disabled=!1;SB.textContent='Submit';
  }
  ST.textContent=M[o.ov]||(o.trim?'(trim '+(o.trim>0?'+':'')+o.trim+')':'');
});
addEventListener("load",()=>hvK(0));
function tie(r,n,f){
  f=f||function(){};
  r.addEventListener("input",function(){n.value=r.value;f()});
  n.addEventListener("input",function(){r.value=n.value;f()});
  n.addEventListener("change",function(){if(n.value!=='')n.value=Math.min(Math.max(Math.round(n.value),n.min),n.max);f()});
}
function ton(){PD.textContent=SD.value&&SF.value>0?'('+(SD.value*1e6/PD.dataset.fs/SF.value).toFixed(1)+' \xb5s on)':''}
tie(FQ,SF,ton);tie(DU,SD,ton);
SB.addEventListener("click",function(){
  fetch('/hvset?f='+SF.value+'&d='+SD.value+'&r='+RT.value+'&t='+TG.value).then(r=>{
    if(r.ok){SF.value='';SD.value='';ton();inited=!1}else r.text().then(alert)
  });
});
)JS";
#endif

#if CORIUM_HAS_FEW_SOCKETS
extern const char picographJS[] PROGMEM;
#endif

static void hHv(EGHttpRequest& req, EGHttpResponse& res, void*) {
  corium::WebPortal::beginPage(res, F("HV"));
  res.sendChunk(FPSTR(HV_STATUS_PAGE_BODY));
  corium::WebPortal::endPage(res);
}

static bool hv_is_off(EGHttpResponse& res) {
  if (!hv.latched()) return false;
  res.send(409, FPSTR(HTTP_CT_PLAIN), F("Not saved: HV is off until restart"));
  return true;
}

static void hHvSet(EGHttpRequest& req, EGHttpResponse& res, void*) {
  if (hv_is_off(res)) return;
  // arg() returns a shared buffer, parse each one straight away
  int new_freq = -1, new_duty = -1, new_ratio = -1, new_target = -1;
  int32_t v;
  const char* p = req.arg(F("d")); if (parseI32(p, &v)) new_duty   = (int)v;
  p = req.arg(F("f"));              if (parseI32(p, &v)) new_freq   = (int)v;
  p = req.arg(F("r"));              if (parseI32(p, &v)) new_ratio  = (int)v;
  p = req.arg(F("t"));              if (parseI32(p, &v)) new_target = (int)v;

  bool changed = false;
  if (new_duty >= 0 || new_freq >= 0) {
    int f = new_freq >= 0 ? new_freq : hv.get_freq();
    int d = new_duty >= 0 ? new_duty : hv.get_duty();
    if (!hv.apply_freq_duty_safe(f, d)) {
      res.send(400, FPSTR(HTTP_CT_PLAIN), F("Not saved: the PWM can't run that frequency, HV off"));
      return;
    }
    if (hv_is_off(res)) return;   // the look in set_freq tripped
    changed = true;
  }
  if (new_ratio >= 0)  { hv.set_vd_ratio(new_ratio); changed = true; }
  if (new_target >= 0) {
    hv.set_hv_target((uint16_t)clamp(new_target, 0, GEIGERHW_MAX_V));
    changed = true;
  }
  if (changed) {
    hv.clear_ov();   // also resets the trim
    if (!hv.saveconfig()) {
      // Same message as the Config page
      char why[CORIUM_PREFS_FROZEN_MAX];
      corium::Prefs::whyNotSaved(why, sizeof(why));
      char buf[sizeof("Not saved: ") + CORIUM_PREFS_FROZEN_MAX];
      snprintf_P(buf, sizeof(buf), PSTR("Not saved: %s"), why);
      res.send(500, FPSTR(HTTP_CT_PLAIN), buf);
      return;
    }
  }
  res.send(200, FPSTR(HTTP_CT_PLAIN), FPSTR(W_OK_TEXT));
}

static void hHvJs(EGHttpRequest& req, EGHttpResponse& res, void*) {
#if EG_GZ_HVJS_BUNDLE
  corium::WebPortal::sendGz(res, FPSTR(HTTP_CT_JS), HVJS_BUNDLE_GZ, HVJS_BUNDLE_GZ_LEN);
#else
  res.addHeader(FPSTR(HTTP_H_CACHE), FPSTR(HTTP_CACHE_FOREVER));
#if CORIUM_HAS_FEW_SOCKETS
  res.beginChunked(200, FPSTR(HTTP_CT_JS));
  res.sendChunk(FPSTR(picographJS));
  res.sendChunk(FPSTR(hvJS));
  res.endChunked();
#else
  res.send(200, FPSTR(HTTP_CT_JS), FPSTR(hvJS));
#endif
#endif
}

#ifdef ESPG_HV_ADC
static void hHvJson(EGHttpRequest& req, EGHttpResponse& res, void*) {
  int volts = hv.get_volts();
  char buf[256];
  snprintf_P(buf, sizeof(buf),
    PSTR("{\"volts\":%d,\"freq\":%d,\"duty\":%d,\"ratio\":%d,\"target\":%d,\"trim\":%d,\"fmax\":%d"
         ",\"dmax\":%d,\"ov\":%d}"),
    volts,
    hv.get_freq(),
    hv.get_duty(),
    hv.get_vd_ratio(),
    hv.get_hv_target(),
    hv.get_duty_trim(),
    GEIGERHW_MAX_FREQ,
    hv.max_duty(),
    hv.status());
  res.send(200, FPSTR(HTTP_CT_JSON), buf);
}

static bool m_hv(corium::MValue* v) {
  if (hv.get_pwm_pin() < 0 || hv.get_vd_ratio() == 0) return false;
  v->i = (int32_t)(hv.hvReading.get() + 0.5f);
  return true;
}

// Over the limit, or a fault latched
static bool m_hv_fault(corium::MValue* v) {
  if (hv.get_pwm_pin() < 0 || hv.get_vd_ratio() == 0) return false;
  v->b = hv.ov_tripped() || hv.latched();
  return true;
}

static bool m_hv_tgt(corium::MValue* v)  { v->u = hv.get_hv_target(); return true; }
static bool m_hv_duty(corium::MValue* v) { v->u = (uint32_t)hv.get_duty(); return true; }
static bool m_hv_trim(corium::MValue* v) { v->i = hv.get_duty_trim(); return true; }

static const char MP_HV[] PROGMEM = "device_hv_volts";
static const char MH_HV[] PROGMEM = "Tube high voltage";
static const char MP_HVF[] PROGMEM = "device_hv_fault";
static const char MH_HVF[] PROGMEM = "1 while HV is held off: over the voltage limit or a feedback fault";

static const corium::MProm HV_PROM[] PROGMEM = {
  {MP_HV,  nullptr, MH_HV},
  {MP_HVF, nullptr, MH_HVF},
};
static const corium::MRow HV_ROWS[] PROGMEM = {
  CORIUM_M_PROW("hv", "", m_hv, corium::M_I32, 0, corium::MU_VOLT, corium::M_OUT_ALL, 0, 1),
  CORIUM_M_PROW("hv_fault", "", m_hv_fault, corium::M_BOOL, 0, corium::MU_NONE, corium::M_OUT_ALL, 0, 2),
  // read by id for the UdpBlip HV packet
  CORIUM_M_ROW("hv_tgt",  "", m_hv_tgt,  corium::M_U32, 0, corium::MU_VOLT, corium::M_OUT_ID, 0),
  CORIUM_M_ROW("hv_duty", "", m_hv_duty, corium::M_U32, 0, corium::MU_NONE, corium::M_OUT_ID, 0),
  CORIUM_M_ROW("hv_trim", "", m_hv_trim, corium::M_I32, 0, corium::MU_NONE, corium::M_OUT_ID, 0),
};

corium::MeasureRows HV::measurements() { return corium::MeasureRows(HV_ROWS, HV_PROM); }
#endif

static const corium::MenuEntry HV_MENU[] PROGMEM = {
  {"/hv", "HV Config"},
  {"", ""}
};
const corium::MenuEntry* HV::menuEntries() { return HV_MENU; }

void HV::registerRoutes(EGHttpServer& http) {
  http.on(F("/hv"),     EGHttpRequest::GET, hHv);
  http.on(F("/hvset"),  EGHttpRequest::GET, hHvSet);
  http.on(F("/hvjs"),   EGHttpRequest::GET, hHvJs);
#ifdef ESPG_HV_ADC
  http.on(F("/hvjson"), EGHttpRequest::GET, hHvJson);
#endif
}

// console
#ifdef ESPG_HV_ADC
static void cmd_hv() { corium::Log::console(PSTR("HV: %d"), (int)hv.hvReading.get()); }
CORIUM_REGISTER_CMD(hv, cmd_hv)
#endif
#if HV_REGS
static void cmd_hvregs() { hv_regs("cmd", hv.get_freq()); }
CORIUM_REGISTER_CMD(hvregs, cmd_hvregs)
#endif
#ifdef EG_HV_STALL_TEST
static void cmd_t1stop() { timer1_disable(); }
CORIUM_REGISTER_CMD(t1stop, cmd_t1stop)
#endif

#endif
