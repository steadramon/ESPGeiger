/*
  HV.h - HV generator and feedback class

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

#ifndef HV_H
#define HV_H
#include <stdint.h>
#include "Corium/Platform/Flash.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "App/Topics.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/FastMillis.h"
#include "Corium/Util/EGSmoothed.h"
#include "Corium/Util/MathUtil.h"
#include "HVTrim.h"
#include "Corium/Platform/Chip.h"
#if CORIUM_HAS_LEDC
#include <EGLed.h>
#endif

// Hard limits for this board, not prefs
#ifdef ESPGEIGER_HW32
#define GEIGER_PWMPIN 7
#define GEIGER_VFEEDBACKPIN 4
#define GEIGERHW_MAX_FREQ 6000
#define GEIGERHW_DUTY 215           // 35 us at 6 kHz, ~396 V
#define GEIGERHW_MAX_ON_US 46
#define GEIGERHW_MAX_DUTY 282       // MAX_ON_US at MAX_FREQ
#define GEIGERHW_ADC_RATIO 336      // 328.3 in mV
#define GEIGERHW_MAX_V 450          // boost tops out ~460 V at the cap
#define GEIGERHW_OV_V 520
#define GEIGERHW_TRIM_BAND_MIN 3    // volts, the band from the mV ratio rounds to 0
#define GEIGERHW_FB_LOW_MV 150      // under ~50 V while driving, divider is open
#define GEIGERHW_FB_HIGH_MV 2400    // ADC at the top, low leg is open
#define GEIGERHW_FB_BAD_S 5
#define GEIGERHW_RAMP_S 4           // Soft start at boot, one step a second
#define GEIGERHW_LOW_S 30           // full trim and still under target this long, /hv shows a hint
#endif

#ifndef GEIGER_PWMPIN
#ifdef ESPGEIGER_HW
#define GEIGER_PWMPIN 12
#else
#define GEIGER_PWMPIN -1  // HV off until set
#endif
#endif

#ifndef GEIGER_VFEEDBACKPIN
#ifdef ESPGEIGER_HW
#define GEIGER_VFEEDBACKPIN A0
#elif defined(ESP32)
#define GEIGER_VFEEDBACKPIN 36  // ADC1, no wifi conflict
#else
#define GEIGER_VFEEDBACKPIN A0
#endif
#endif

// Hz
#ifndef GEIGERHW_FREQ
#define GEIGERHW_FREQ 6000
#endif

// out of HV_PWM_MAX
#ifndef GEIGERHW_DUTY
#define GEIGERHW_DUTY 280
#endif

#ifndef GEIGERHW_MAX_FREQ
#ifdef ESPGEIGER_HW
#define GEIGERHW_MAX_FREQ 9000   // bistable above ~10 kHz
#elif defined(ESP32)
#define GEIGERHW_MAX_FREQ 78000  // ledc 80 MHz / 1024
#else
#define GEIGERHW_MAX_FREQ 40000  // analogWriteFreq max
#endif
#endif

#ifndef GEIGERHW_MIN_FREQ
#define GEIGERHW_MIN_FREQ 100
#endif

// volts = adc * ratio >> 10
#ifndef GEIGERHW_ADC_RATIO
#define GEIGERHW_ADC_RATIO 1035
#endif
#define GEIGERHW_MAX_RATIO 50000

#ifndef GEIGERHW_ADC_OFFSET
#define GEIGERHW_ADC_OFFSET 0
#endif

// Max for the target pref, volts
#ifndef GEIGERHW_MAX_V
#define GEIGERHW_MAX_V 700
#endif

// PWM full scale, saved duties are out of this
#define HV_PWM_BITS 10
#define HV_PWM_MAX  1023
static_assert(HV_PWM_MAX == (1 << HV_PWM_BITS) - 1, "HV_PWM_MAX is the top of HV_PWM_BITS");
#define HV_MIN_OFF_US 4   // pin goes low every period, same as EGTimer1

// Coil saturates past this
#ifndef GEIGERHW_MAX_DUTY
#ifdef ESPGEIGER_HW
#define GEIGERHW_MAX_DUTY 600
#else
#define GEIGERHW_MAX_DUTY HV_PWM_MAX
#endif
#endif

// Arduino 3: ms between LEDC register readbacks, off if changed. 0 = never
#ifndef HV_GUARD_MS
#define HV_GUARD_MS 1000
#endif
#if CORIUM_ARDUINO3 && HV_GUARD_MS
#define HV_GUARD 1
#endif

#ifdef GEIGERHW_MAX_ON_US
static_assert(GEIGERHW_MAX_DUTY <= GEIGERHW_MAX_ON_US * GEIGERHW_MAX_FREQ * 1024LL / 1000000,
              "GEIGERHW_MAX_DUTY over the on-time cap");
#endif

// volts, 0 = off
#ifndef GEIGERHW_OV_V
#define GEIGERHW_OV_V 0
#endif

#ifndef GEIGERHW_TRIM_BAND_MIN
#define GEIGERHW_TRIM_BAND_MIN 0
#endif

// These can be set over serial with espghw.<key>
#ifndef GEIGERHW_TRIM_MAX
#define GEIGERHW_TRIM_MAX 5       // steps either side of saved duty
#endif
#ifndef GEIGERHW_TRIM_S
#define GEIGERHW_TRIM_S 10
#endif
#ifndef GEIGERHW_SETTLE_S
#define GEIGERHW_SETTLE_S 30      // no trim after a change
#endif
#ifndef GEIGERHW_BOOT_S
#define GEIGERHW_BOOT_S 300       // or this long after boot
#endif
#ifndef GEIGERHW_OV_S
#define GEIGERHW_OV_S 3           // seconds over ov_v before the cut-off
#endif

class HV : public corium::Module {
    public:
      HV();
      const char* name() override { return PSTR("hv"); }
      uint8_t priority() override { return CORIUM_PRIORITY_HARDWARE; }
#ifdef ESPG_HV_ADC
      uint8_t displayOrder() override { return 0; }
#else
      uint8_t displayOrder() override { return 16; }
#endif
      void loop(unsigned long now) override;
      void begin() override;
      const corium::PrefGroup* prefsGroup() override;
      void onPrefsLoaded() override;
      void onPrefsSaved() override;
      void registerRoutes(EGHttpServer& http) override;
      const corium::MenuEntry* menuEntries() override;
#ifdef ESPG_HV_ADC
      corium::MeasureRows measurements() override;
#endif
      corium::LegacyRows legacyAliases() override;
      const char* legacyFile() override { return "/espgeigerhw.json"; }  // legacy import
      // false = the PWM can't run it, HV off
      bool set_freq(int freq);
      int get_freq() {
        return _freq;
      }
      // keep out of line
      void set_duty(int duty);
      int get_duty() {
        return _duty;
      }
      // GEIGERHW_MAX_DUTY, or lower if MAX_ON_US or the LEDC off time limits it at this freq
      int max_duty() const;
      void set_vd_ratio(int ratio) {
        _vd_ratio = clamp(ratio, 0, GEIGERHW_MAX_RATIO);   // 0 = ADC off
      }
      void set_vd_offset(int offset) {
        _vd_offset = offset;
      }
      int get_vd_ratio() {
        return _vd_ratio;
      }
      bool saveconfig();
      // Pin goes low first so the old duty never runs at the new freq
      bool apply_freq_duty_safe(int new_freq, int new_duty);
      void set_pwm_pin(int pin);   // reboot to apply
      int get_pwm_pin() const { return _pwm_pin; }
      void set_hv_target(uint16_t v) { _hv_target = v; }
      uint16_t get_hv_target() const { return _hv_target; }
      int8_t get_duty_trim() const { return _duty_trim; }
      bool ov_tripped() const { return _ov_trip; }
      // Sent from loop() when the feedback fault latches
      static constexpr uint8_t TOPIC_FAULT = Topic::HV_FAULT;
#ifdef ESPGEIGER_HW32
      bool fb_fault() const { return _fb_fault; }
      bool hv_low() const { return _low_s >= GEIGERHW_LOW_S; }
#else
      bool fb_fault() const { return false; }
      bool hv_low() const { return false; }
#endif
#if HV_GUARD
      bool guard_fault() const { return _guard_fault; }
#else
      bool guard_fault() const { return false; }
#endif
      // off until restart, the notice stays up
      bool latched() const { return fb_fault() || guard_fault(); }
      // reported as ov in /hvjson
      enum : uint8_t { HV_OK, HV_OVER, HV_FB_FAULT, HV_LOW };
      uint8_t status() const {
        if (fb_fault())   return HV_FB_FAULT;
        if (ov_tripped()) return HV_OVER;
        return hv_low() ? HV_LOW : HV_OK;
      }
      void clear_ov();
      void write_duty();
      // Call release_hold() if the OTA fails
      void hold(bool restarting);
      void release_hold();
      // volts
      uint16_t get_volts() const { return _hv_prev; }
      EGRingAvg<uint16_t, HV_TRIM_N> hvReading;
    private:
      void check_handler();
#if HV_GUARD
      void check_guard();
      bool guard_look();   // true = it tripped
      bool _guard_fault = false;   // latched until restart
#endif
      void pwm_off(int freq);
      void sample_adc();
      void adc_second(unsigned long now);
      int read_hv();
      void check_overvoltage(int volts);
      void trim_step();
      void stash_trim();
      void unstash_trim();
      void restore_trim();
#ifdef ESPGEIGER_HW32
      void check_feedback();
      void note_low();
      bool    _fb_fault = false;   // latched until restart
      uint8_t _fb_bad_s = 0;
      uint8_t _ramp = 0;
      uint8_t _low_s = 0;
#endif
      int _pwm_pin = GEIGER_PWMPIN;
      int _freq = GEIGERHW_FREQ;
      int _duty = GEIGERHW_DUTY;
      static constexpr int DUTY_UNSENT = -1;
      void force_write() { _cur_duty = DUTY_UNSENT; }
      int _cur_duty = 0;
      int _vd_ratio = GEIGERHW_ADC_RATIO;
      int _vd_offset = GEIGERHW_ADC_OFFSET;
      uint16_t _hv_target = 0;
      uint16_t _hv_prev = 0;    // 0 = none
      uint16_t _adc[HV_ADC_MAX];
      uint8_t  _adc_n = 0;
      int8_t   _duty_trim = 0;
      corium::Deadline _settle;   // fastMillis(), cleared once reached
      bool    _ov_trip = false;
      bool    _held = false;
      uint16_t _ov_v = GEIGERHW_OV_V;
      uint8_t _over_s = 0;
      uint8_t _ov_trip_s = GEIGERHW_OV_S;
      uint8_t _trim_max = GEIGERHW_TRIM_MAX;
      uint8_t _trim_s = GEIGERHW_TRIM_S;
      uint8_t _trim_age_s = 0;
      uint16_t _settle_s = GEIGERHW_SETTLE_S;
      uint16_t _boot_s = GEIGERHW_BOOT_S;
#if CORIUM_HAS_TIMER1
      uint32_t _t1_entries = 0;
      uint8_t  _t1_restarts = 0;
      static constexpr uint8_t PWM_RESTARTS = 3;   // per boot, then pin stays low
#endif
#if CORIUM_HAS_TIMER1 || defined(ESPG_HV_ADC)
      uint8_t  _pass = 0;
      static constexpr uint8_t LOOP_SLOW = 10;   // 10 ADC reads a second for the median, also the 8266 PWM watchdog
#else
      static constexpr uint8_t LOOP_SLOW = 1;
#endif
      static constexpr uint16_t LOOP_MS = 1000 / LOOP_SLOW;
};

extern HV hv;

#endif
