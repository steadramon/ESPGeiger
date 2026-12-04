/*
  CrashDump32.cpp - crash snapshot, the esp32's from the IDF coredump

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
#ifdef ESP32
#include "CrashDump.h"
#include "DeviceInfo.h"
#include <new>
// IDF coredump partition
#include <esp_core_dump.h>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <string.h>
#if CORIUM_TWDT_STACK && ESP_ARDUINO_VERSION_MAJOR >= 3
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_attr.h>
#include <esp_memory_utils.h>
#include <esp_task_wdt.h>
#define TWDT_STACK 1
extern TaskHandle_t loopTaskHandle;   // Arduino main.cpp
#else
#define TWDT_STACK 0
#endif

namespace corium {
namespace CrashDump {

static Snapshot* s_recovered = nullptr;   // crash boots only

#if TWDT_STACK
// task wdt panic reports the idle task, the loop task is the one held. Its stack's code
// addresses, top first, kept in noinit for the next boot
static constexpr uint32_t LOOP_MAGIC = 0x4C4F4F50;
static constexpr size_t LOOP_SCAN_WORDS = 1024;   // half the 8 KB loop stack
struct LoopStack {
  uint32_t magic;
  uint32_t sp;
  uint32_t count;
  uint32_t pc[STACK_WORDS];
  uint32_t check;
};
static __NOINIT_ATTR LoopStack s_loop;

static uint32_t loop_check(const LoopStack& l) {
  return l.magic ^ l.sp ^ l.count ^ 0x5A5A5A5Au;
}

static void loop_stack(Snapshot& snap) {
  if (s_loop.magic != LOOP_MAGIC || s_loop.check != loop_check(s_loop) || s_loop.count > STACK_WORDS) return;
  snap.sp = s_loop.sp;
  memset(snap.stack, 0, sizeof(snap.stack));
  memcpy(snap.stack, s_loop.pc, s_loop.count * sizeof(uint32_t));
  snap.wordCount = s_loop.count;
}
#endif

}  // namespace CrashDump
}  // namespace corium

#if TWDT_STACK
// From the watchdog's isr, before the panic. Not IRAM: the isr itself is in flash
extern "C" void esp_task_wdt_isr_user_handler(void) {
  using corium::CrashDump::s_loop;
  if (!loopTaskHandle) return;
  // pxTopOfStack is the TCB's first member, the sp saved when the task was switched out
  const uint32_t* sp = *(const uint32_t* const*)loopTaskHandle;
  s_loop.magic = 0;
  s_loop.sp = (uint32_t)sp;
  size_t n = 0;
  for (size_t i = 0; i < corium::CrashDump::LOOP_SCAN_WORDS && n < corium::CrashDump::STACK_WORDS &&
                     esp_ptr_in_dram(sp + i); i++) {
    uint32_t w = sp[i];
#if !CONFIG_IDF_TARGET_ARCH_RISCV
    if (w >> 30) w = (w & 0x3FFFFFFFu) | 0x40000000u;   // a windowed return address carries the call size up top
#endif
    if (esp_ptr_executable((const void*)w)) s_loop.pc[n++] = w;
  }
  s_loop.count = n;
  s_loop.magic = corium::CrashDump::LOOP_MAGIC;
  s_loop.check = corium::CrashDump::loop_check(s_loop);
}
#endif

namespace corium {
namespace CrashDump {

// Resets the panic handler may have written a dump for
static bool panic_reset(uint8_t kind) {
  return kind == K_EXCEPTION || kind == K_INT_WDT || kind == K_TASK_WDT || kind == K_WDT;
}

static void from_summary(Snapshot& snap, const esp_core_dump_summary_t& sum) {
#if CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32C2 || CONFIG_IDF_TARGET_ESP32C6 || CONFIG_IDF_TARGET_ESP32H2
  // RISC-V gives raw stack bytes, not PCs
  snap.epc1     = sum.exc_pc;
  snap.exccause = sum.ex_info.mcause;
  snap.excvaddr = sum.ex_info.mtval;
  snap.sp       = sum.ex_info.sp;
  size_t bytes  = sum.exc_bt_info.dump_size;
  if (bytes > sizeof(snap.stack)) bytes = sizeof(snap.stack);
  memcpy(snap.stack, sum.exc_bt_info.stackdump, bytes);
  snap.wordCount = (uint32_t)(bytes / sizeof(uint32_t));
#else
  snap.exccause = sum.ex_info.exc_cause;
  snap.epc1     = sum.exc_pc;
  // epcx[n] is only valid when its bit is set
  snap.epc2     = (sum.ex_info.epcx_reg_bits & (1u << 1)) ? sum.ex_info.epcx[1] : 0;
  snap.epc3     = (sum.ex_info.epcx_reg_bits & (1u << 2)) ? sum.ex_info.epcx[2] : 0;
  snap.excvaddr = sum.ex_info.exc_vaddr;
  snap.depc     = 0;
  snap.sp       = sum.ex_info.exc_a[1];
  size_t depth = sum.exc_bt_info.depth;
  if (depth > STACK_WORDS) depth = STACK_WORDS;
  for (size_t i = 0; i < depth; i++) snap.stack[i] = sum.exc_bt_info.bt[i];
  snap.wordCount = (uint32_t)depth;
#endif
}

static void read(Reset& r) {
  if (esp_core_dump_image_check() != ESP_OK) {
    r.damaged = true;
    return;
  }
  esp_core_dump_summary_t sum{};
  if (esp_core_dump_get_summary(&sum) != ESP_OK) return;
  // Dump from old firmware, wrong ELF
  char sha[APP_ELF_SHA256_SZ];
  esp_ota_get_app_elf_sha256(sha, sizeof(sha));
  if (strncmp((const char*)sum.app_elf_sha256, sha, sizeof(sha)) != 0) return;
  Snapshot snap{};
  snap.reason = (uint32_t)esp_reset_reason();
  from_summary(snap, sum);
#if TWDT_STACK
  if (r.kind == K_TASK_WDT) loop_stack(snap);
#endif
  if (!s_recovered) s_recovered = new (std::nothrow) Snapshot(snap);
  r.pc = snap.epc1;
}

void begin() {
  Reset& r = fresh(DeviceInfo::resetKind());
  size_t at, size;
  if (esp_core_dump_image_get(&at, &size) == ESP_OK) {
    if (panic_reset(r.kind)) read(r);
    // Erase it, if left a later crash would show it as its own
    esp_core_dump_image_erase();
  }
#if TWDT_STACK
  s_loop.magic = 0;   // a later watchdog writes its own
#endif
  settle();
}

const Snapshot* lastCrash() { return s_recovered; }

} // namespace CrashDump
}  // namespace corium

#endif
