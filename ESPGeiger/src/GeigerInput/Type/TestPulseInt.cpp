/*
  GeigerInput/Type/TestPulseInt.cpp - Class for Test Pulse Interrupt type counter

  Copyright (C) 2024 @steadramon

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
#include "TestPulseInt.h"

#if GEIGER_TYPE == GEIGER_TYPE_TESTPULSEINT

#include "Corium/Logger/Logger.h"
#if defined(USE_PCNT) || defined(CORIUM_LINUX)
#include "Counter/Counter.h"
#endif
#include "TestTimer.h"
#ifdef CORIUM_LINUX
#include "Corium/Platform/linux/LinuxGpio.h"
#else
#include "Corium/System/FastPin.h"
#endif

static volatile uint32_t s_half;   // ticks, isr reads it
#ifndef CORIUM_LINUX
static uint32_t s_tx_mask;   // 0 = no TX pin
static bool s_tx_hi;
#endif
static bool s_high = false;

GeigerTestPulseInt::GeigerTestPulseInt() {
  strlcpy(_test_type, "TestPulsePWM", sizeof(_test_type));
};

#ifdef CORIUM_LINUX
// gpiochip loopback: TX driven, 1k jumper to RX, RX counted like the gpio input.
// Sent is exact, total_clicks must match at the end
void lx_watch(int fd);   // the loop's wait ends when this fd has data (LinuxMain.cpp)

// pulses a run sends, then the generator stops and the counts are compared; 0 = never stops
#ifndef GEIGER_TESTPULSE_RUN
#define GEIGER_TESTPULSE_RUN 0
#endif
// s between the progress lines
#ifndef GEIGER_TESTPULSE_REPORT_S
#define GEIGER_TESTPULSE_REPORT_S 10
#endif
// s after the last pulse before the counts are compared: the counter takes the edges once a second
static const uint32_t SETTLE_S = 3;
// edges per pass: more is left for the next one (the fd stays readable)
static const size_t EDGE_BATCH = 64;

static LinuxGpio s_tx, s_rx;
static uint32_t s_sent;   // falling edges written
static uint32_t s_got;    // edges read from RX
static uint32_t s_fail;   // writes the kernel refused
static uint32_t s_quiet_s;
static bool s_over = false;

void GeigerTestPulseInt::begin() {
  GeigerInput::begin();
  corium::Log::console(PSTR("TestPulseInt: TX line %d, RX line %d"), _tx_pin, _rx_pin);
  // the pin check refuses the second claim of a line, so both are -1 or two different lines
  if (_tx_pin < 0 || _rx_pin < 0) {
    corium::Log::console(PSTR("TestPulseInt: needs two different GPIO lines (Settings: RX pin, TX pin)"));
    return;
  }
  const LinuxGpioCfg& c = lx_gpio_cfg();
  std::string why;
  // TX first and low, so RX sees no edge of its own
  if (!s_tx.openOut(c.chip, (unsigned)_tx_pin, &why) || !s_rx.open(c.chip, (unsigned)_rx_pin, c.edge, c.bias, &why)) {
    corium::Log::console(PSTR("TestPulseInt: %s"), why.c_str());
    s_tx.close();
    s_rx.close();
    return;
  }
  corium::Log::console(PSTR("TestPulseInt: %s, %d runs, jumper TX to RX"), s_rx.chipName(), GEIGER_TESTPULSE_RUN);
  lx_watch(s_rx.fd());
  CPMAdjuster();
  _target_half = calcPWM();
  s_half = (uint32_t)_target_half;
  TestTimer::start(pulseInterrupt, s_half);
  _cur_half = _target_half;
  runTimer();
}

void GeigerTestPulseInt::loop() {
  take();
  runTimer();
  LinuxGpio::Event ev[EDGE_BATCH];
  size_t n = s_rx.read(ev, EDGE_BATCH);
  if (!n) return;
  // each edge at its own time: micros() less how long ago the kernel stamped it
  const uint64_t now_ns = LinuxGpio::nowNs();
  const uint32_t now_us = (uint32_t)micros();
  noInterrupts();
  for (size_t i = 0; i < n; i++) {
    const uint64_t age = now_ns > ev[i].ns ? now_ns - ev[i].ns : 0;
    countAt(now_us - (uint32_t)(age / 1000));
  }
  interrupts();
  s_got += (uint32_t)n;
  if (n == EDGE_BATCH) post();   // there may be more waiting
}

static void report() {
  const bool ended = GEIGER_TESTPULSE_RUN && s_sent >= GEIGER_TESTPULSE_RUN;
  const uint32_t sent = s_sent;
  static uint32_t s_sec = 0;
  if (ended) {
    if (s_over || ++s_quiet_s < SETTLE_S) return;
    s_over = true;
    const uint32_t counted = gcounter.total_clicks;
    corium::Log::console(PSTR("TestPulseInt: done, sent %u, counted %u, %s"), (unsigned)sent, (unsigned)counted,
                         counted == sent ? PSTR("OK") : PSTR("MISMATCH"));
    return;
  }
  if (++s_sec % GEIGER_TESTPULSE_REPORT_S || !sent) return;
  corium::Log::console(PSTR("TestPulseInt: sent %u, counted %u, read %u, dropped %u, refused %u"), (unsigned)sent,
                       (unsigned)gcounter.total_clicks, (unsigned)s_got, (unsigned)s_rx.lost(), (unsigned)s_fail);
}
#else
void GeigerTestPulseInt::begin() {
  GeigerInput::begin();
  corium::Log::console(PSTR("TestPulsePWM: Setting up PWM test geiger ..."));
#ifdef GEIGER_COUNT_TXPULSE
  corium::Log::console(PSTR("TestPulsePWM: TX pulse counting enabled"));
#endif

#ifdef USE_PCNT
  corium::Log::console(PSTR("TestPulsePWM: PCNT RXPIN: %d"), _rx_pin);
  pcnt_begin(_rx_pin, GPIO_PULLDOWN_ONLY);
#else
  corium::Log::console(PSTR("TestPulsePWM: Interrupt RXPIN: %d"), _rx_pin);
  pinMode(_rx_pin, INPUT);
  corium::IsrLock::pinOnFall(_rx_pin, countInterrupt);
#endif

  corium::Log::console(PSTR("TestPulsePWM: Test TXPIN: %d"), _tx_pin);
  if (corium::FastPin::bits(_tx_pin, s_tx_mask, s_tx_hi)) {
    pinMode(_tx_pin, OUTPUT);
  } else if (_tx_pin >= 0) {
    corium::Log::console(PSTR("TestPulsePWM: TXPIN %d can't be driven, no TX"), _tx_pin);
  }
  CPMAdjuster();
  _target_half = calcPWM();
  s_half = (uint32_t)_target_half;
  TestTimer::start(pulseInterrupt, s_half);
  _cur_half = _target_half;
}

void GeigerTestPulseInt::loop() {
  take();
  countTimerPulses();
}
#endif

void GeigerTestPulseInt::stopForOTA() { TestTimer::stop(); }

void GeigerTestPulseInt::restartAfterOTA() { TestTimer::start(pulseInterrupt, s_half); }

// Returns ticks to the next edge
uint32_t CORIUM_ISR_ATTR GeigerTestPulseInt::pulseInterrupt() {
#ifdef CORIUM_LINUX
  const bool high = !s_high;
  if (!s_tx.set(high)) {
    s_fail++;
    return s_half;
  }
  s_high = high;
  if (high) return s_half;
  s_sent++;
  if (GEIGER_TESTPULSE_RUN && s_sent >= GEIGER_TESTPULSE_RUN) return 0;   // the line stays low
#else
  s_high = !s_high;
  corium::FastPin::write(s_tx_mask, s_tx_hi, s_high);
#ifdef GEIGER_COUNT_TXPULSE
  if (!s_high) GeigerInputTest::timerPulse();
#endif
#endif
  return s_half;
}

// half period in ticks
double GeigerTestPulseInt::calcPWM() {
  double r = (GEIGER_TEST_TIMER_DIV / GeigerInputTest::getTargetCPS()) / 2;
  // a 0 would re-fire nonstop
  if (r < _pulse_width_ticks) r = _pulse_width_ticks;
  if (r < 1) r = 1;
  if (r > UINT32_MAX) r = UINT32_MAX;
  return r;
}

void GeigerTestPulseInt::secondTicker() {
#ifdef CORIUM_LINUX
  report();
#elif !defined(USE_PCNT)
  checkIsrStorm();
#endif
  CPMAdjuster();
  _target_half = calcPWM();
  if (_target_half != _cur_half) {
    s_half = (uint32_t)_target_half;   // next edge picks it up
    _cur_half = _target_half;
  }
}

#ifdef USE_PCNT
// s_event_counter stays 0, UdpBlip adds it to total_clicks
int GeigerTestPulseInt::collect() {
  int16_t n = pcnt_take();
  if (n > 0) {
    setLastBlip();
    Counter::on_pulse_batch((uint16_t)n, (uint32_t)micros(), 1000000UL);
  }
  return n;
}
#endif
#endif // GEIGER_TYPE_TESTPULSEINT
