/*
  Buzzer.cpp - pulses, bursts and tones on the RMT, idle low.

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
#include "Buzzer.h"
#if BUZZER_BUILT
#include <Arduino.h>
#if BUZZER_RMT_NG
#include <driver/rmt_tx.h>
#include <driver/rmt_encoder.h>
#else
#include <driver/rmt.h>
#endif
#include <driver/gpio.h>
#include <esp_timer.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_periph.h>
#include <soc/gpio_sig_map.h>
#include "Corium/System/PinSafety.h"

namespace {

#if BUZZER_RMT_NG
typedef rmt_symbol_word_t Item;
rmt_channel_handle_t s_ch = nullptr;
rmt_encoder_handle_t s_enc = nullptr;
#else
typedef rmt_item32_t Item;
constexpr rmt_channel_t CH = RMT_CHANNEL_0;
#endif

int s_pin = -1;
corium::Buzzer::Limits s_lim = corium::Buzzer::DEFAULTS;
// Elapsed times rather than due times, since micros() wraps
volatile uint32_t s_sent_at = 0;
volatile uint32_t s_busy_us = 0;   // how long the sound lasts, watch() reads both of these
uint32_t s_wait_us = 0;            // quiet budget before the next sound
corium::Buzzer::Run s_run;
volatile bool s_fault = false;
uint8_t s_high_n = 0;
esp_timer_handle_t s_watch = nullptr;

bool ready(uint32_t now_us) {
  return s_pin >= 0 && !s_fault && now_us - s_sent_at >= s_wait_us;
}

void sent(uint32_t now_us, uint32_t busy, uint32_t wait) {
  s_sent_at = now_us;
  s_busy_us = busy;
  s_wait_us = wait;
}

#if BUZZER_RMT_NG
// driver reads items at start, a queued one needs its own copy
Item s_buf[2][corium::Buzzer::MAX_BURST];
uint8_t s_slot = 0;

// Two deep, the next one starts as the last one ends
CORIUM_NODISCARD bool put(const Item* items, int n, uint16_t loops) {
  Item* b = s_buf[s_slot];
  for (int i = 0; i < n; i++) b[i] = items[i];
  rmt_transmit_config_t t = {};
  t.loop_count = loops;
  t.flags.queue_nonblocking = 1;
  if (rmt_transmit(s_ch, s_enc, b, n * sizeof(Item), &t) != ESP_OK) return false;
  s_slot ^= 1;
  return true;
}
#else
void send(const Item* items, int n, uint16_t loops) {
  rmt_set_tx_loop_mode(CH, loops > 0);
  if (loops) {
    rmt_set_tx_loop_count(CH, loops);
    rmt_enable_tx_loop_autostop(CH, true);
  }
  rmt_write_items(CH, items, n, false);
}

CORIUM_NODISCARD bool put(const Item* items, int n, uint16_t loops) {
  send(items, n, loops);
  return true;
}
#endif

Item cycle(uint32_t high, uint32_t low) {
  Item it;
  it.duration0 = high;
  it.level0 = 1;
  it.duration1 = low;
  it.level1 = 0;
  return it;
}

// slides the stamp it read, a sound stamped meanwhile stays
bool slide(uint32_t seen, uint32_t now) {
  return __atomic_compare_exchange_n(&s_sent_at, &seen, now - corium::Buzzer::STALE_US / 2, false,
                                     __ATOMIC_RELAXED, __ATOMIC_RELAXED);
}

// Runs on the esp_timer task
void watch(void*) {
  uint32_t now = micros();
  uint32_t seen = s_sent_at;
  uint32_t gone = now - seen;
  // idle a long while: stamp stops where it can't wrap under the budget
  if ((int32_t)gone >= (int32_t)corium::Buzzer::STALE_US) {
    gone = slide(seen, now) ? corium::Buzzer::STALE_US / 2 : 0;   // lost = a sound just started
  }
  s_run.settle(now);
  if (gone < s_busy_us + 1000 || !gpio_get_level((gpio_num_t)s_pin)) {
    s_high_n = 0;
    return;
  }
  if (++s_high_n < corium::Buzzer::GUARD_MS / corium::Buzzer::GUARD_POLL_MS) return;
#if BUZZER_RMT_NG
  rmt_disable(s_ch);
#else
  rmt_tx_stop(CH);
#endif
  esp_rom_gpio_connect_out_signal(s_pin, SIG_GPIO_OUT_IDX, false, false);
  gpio_set_level((gpio_num_t)s_pin, 0);
  s_fault = true;
  esp_timer_stop(s_watch);
}

}

const char corium::Buzzer::NAME[] PROGMEM = "Buzzer";

bool corium::Buzzer::begin(int pin, Limits lim) {
  if (corium::PinSafety::take(pin, corium::PinSafety::USE_OUT, NAME) < 0) return false;
#if BUZZER_RMT_NG
  rmt_tx_channel_config_t c = {};
  c.gpio_num = (gpio_num_t)pin;
  c.clk_src = RMT_CLK_SRC_DEFAULT;
  c.resolution_hz = 1000000;   // 1 us
  c.mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL;
  c.trans_queue_depth = 2;
  rmt_copy_encoder_config_t e = {};
  if (rmt_new_tx_channel(&c, &s_ch) != ESP_OK || rmt_new_copy_encoder(&e, &s_enc) != ESP_OK || rmt_enable(s_ch) != ESP_OK) return false;
#else
  rmt_config_t c = RMT_DEFAULT_CONFIG_TX((gpio_num_t)pin, CH);
  c.clk_div = 80;   // 1 us
  c.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
  c.tx_config.idle_output_en = true;
  if (rmt_config(&c) != ESP_OK || rmt_driver_install(CH, 0, 0) != ESP_OK) return false;
#endif
  const esp_timer_create_args_t w = { .callback = &watch, .name = "buzzer" };
  if (esp_timer_create(&w, &s_watch) != ESP_OK) return false;
  // Lets watch() read the pad back, the output stays routed to the RMT
#if BUZZER_RMT_NG
  gpio_input_enable((gpio_num_t)pin);
#else
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[pin]);
#endif
  s_lim = fit(lim);
  s_pin = pin;
  esp_timer_start_periodic(s_watch, GUARD_POLL_MS * 1000);
  return true;
}

bool corium::Buzzer::pulse(uint32_t now_us, uint16_t us) {
  if (!ready(now_us)) return false;
  if (us > s_lim.maxHighUs) us = s_lim.maxHighUs;
  if (!us) us = 1;
  Item it = cycle(us, 1);
  if (!put(&it, 1, 0)) return false;
  sent(now_us, us + 1, gapUs(us, s_lim.gapX));
  return true;
}

bool corium::Buzzer::burst(uint32_t now_us, uint16_t hz, uint8_t cycles) {
  if (!ready(now_us) || !cycles) return false;
  if (cycles > MAX_BURST) cycles = MAX_BURST;
  hz = clampHz(hz, s_lim);
  uint32_t period = 1000000UL / hz;
  uint32_t high = highUs(hz, capDuty(50, s_lim.dutyPct), s_lim.maxHighUs);
  Item its[MAX_BURST];
  for (uint8_t i = 0; i < cycles; i++) its[i] = cycle(high, period - high);
  if (!put(its, cycles, 0)) return false;
  sent(now_us, cycles * period, gapUs(cycles * high, s_lim.gapX));
  return true;
}

// The player keeps the budget for tones, only the run cap is applied here
bool corium::Buzzer::beep(uint32_t now_us, uint16_t hz, uint16_t cycles, uint8_t duty_pct) {
  if (!ready(now_us) || !cycles) return false;
  if (cycles > MAX_CYCLES) cycles = MAX_CYCLES;
  hz = clampHz(hz, s_lim);
  uint32_t period = 1000000UL / hz;
  cycles = s_run.take(now_us, s_sent_at + s_busy_us, cycles, period, s_lim);
  if (!cycles) return false;
  uint32_t high = highUs(hz, capDuty(duty_pct, s_lim.dutyPct), s_lim.maxHighUs);
  Item it = cycle(high, period - high);
  if (!put(&it, 1, cycles)) return false;
  sent(now_us, cycles * period, cycles * period);
  return true;
}

uint32_t corium::Buzzer::waitUs(uint32_t now_us) {
  uint32_t gone = now_us - s_sent_at;
  return gone >= s_wait_us ? 0 : s_wait_us - gone;
}

bool corium::Buzzer::faulted() { return s_fault; }
#endif
