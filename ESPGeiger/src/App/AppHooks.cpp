/*
  AppHooks.cpp - ESPGeiger's side of the Corium hooks.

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
#include <Arduino.h>
#include <EGHttpServer.h>
#include <EGEscape.h>
#include <EGJson.h>
#include "Corium/System/AppHooks.h"
#include "App/AppConfig.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Words.h"
#include "Corium/Module/Module.h"
#include "Corium/WebPortal/WebPortal.h"
#include "App/MeasureIds.h"
#if M_HAS_COUNTER
#include "Counter/Counter.h"
#include "Counter/Tube.h"
#ifdef CORIUM_LINUX_STATION
#include "GeigerInput/GmcTrial.h"
#endif
#endif
#include "GRNG/GRNG.h"
#include "WebAPI/Features.h"
#include "App/Board.h"
#include "App/Health.h"
#include "Corium/Output/Buzzer.h"
#include "Corium/System/BootGuard.h"
#ifdef APP_SETUP_CODE
#include "Display/Display.h"
#endif

#if M_HAS_COUNTER
namespace CounterRoutes { void registerRoutes(EGHttpServer& http); }
#endif
namespace AppWeb { void routes(EGHttpServer& http); }

static const corium::MenuEntry APP_MENU[] PROGMEM = {
#if M_HAS_COUNTER
  {"/status",  "Status"},
  {"/hist",    "History"},
#endif
  {"", ""}
};

const corium::MenuEntry* corium::AppHooks::menu() { return APP_MENU; }

void corium::AppHooks::routes(EGHttpServer& http) {
  GRNGRoutes::registerRoutes(http);
#if M_HAS_COUNTER
  CounterRoutes::registerRoutes(http);
#endif
  AppWeb::routes(http);
}

static const char HEALTH[] PROGMEM = "Health";

void corium::AppHooks::infoRows(EGHttpResponse& res) {
#if M_HAS_COUNTER
  char model[6 * CORIUM_NAME_MAX + 1];
  egesc_html(model, sizeof(model), Tube::model());
  corium::WebPortal::infoRow(res, PSTR("Geiger"), W_FMT_S, model);
#ifdef CORIUM_LINUX_STATION
  char in[96];
  lx_input_text(in, sizeof(in));
  corium::WebPortal::infoRow(res, PSTR("Input"), W_FMT_S, in);
#endif
#endif
  if (const char* b = corium::DeviceInfo::boardName()) corium::WebPortal::infoRow(res, PSTR("Board"), W_FMT_S, b);
#ifdef ESPGEIGER_HW32
  BoardId::Rec id;
  if (BoardId::read(&id)) {
    char s[BoardId::TEXT_MAX], esc[6 * BoardId::TEXT_MAX];
    BoardId::text(id, s);
    egesc_html(esc, sizeof(esc), s);
    corium::WebPortal::infoRow(res, PSTR("Serial"), W_FMT_S, esc);
  }
#endif
#if BUZZER_BUILT
  if (corium::Buzzer::faulted()) corium::WebPortal::infoRow(res, corium::Buzzer::NAME, W_FMT_S, PSTR("pin held high, off until restart"));
#endif
}

// the location finder fills the Location box
void corium::AppHooks::rowTail(const char* mid, const char* id, EGHttpResponse& res) {
  if (strcmp_P(mid, PSTR("loc")) || strcmp_P(id, corium::K_LON)) return;
  res.sendChunk(F(
    "<p style=margin-top:.5em><button type=button onclick=\"window.open('" APP_LOC_URL "/','" APP_LOC_WIN "')\">Find location</button></p>"
    "<script>window.addEventListener('message',function(e){if(e.origin!=='" APP_LOC_URL "')return;var d=e.data;if(!d||d.type!=='" APP_LOC_MSG "')return;var la=document.getElementById('loc.lat');var lo=document.getElementById('loc.lon');if(la&&typeof d.lat==='number')la.value=d.lat;if(lo&&typeof d.lon==='number')lo.value=d.lon;});</script>"));
}

// now only, /about has since boot
void corium::AppHooks::statusRows(EGHttpResponse& res) {
  char now[HEALTH_TEXT];
  health_text(now, sizeof(now), health().live());
  corium::WebPortal::infoRow(res, HEALTH, W_FMT_S, now);
}

#if M_HAS_COUNTER
static const char* geiger_type_name() {
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() == GEIGER_IN_SERIAL) return PSTR("serial");
  if (gcounter.chosen() == GEIGER_IN_GPIO) return PSTR("gpio");
  return PSTR("none");
#elif GEIGER_IS_GPIO(GEIGER_TYPE)
  return PSTR("gpio");
#else
  if (GEIGER_IS_PULSE(GEIGER_TYPE))  return PSTR("pulse");
  if (GEIGER_IS_SERIAL(GEIGER_TYPE)) return PSTR("serial");
  return PSTR("none");
#endif
}
#endif

void corium::AppHooks::aboutJson(EGJson& j) {
#if M_HAS_COUNTER
  j.str(PSTR("g_mod"), Tube::model());
  j.str(PSTR("g_type"), geiger_type_name());
  j.boolean(PSTR("g_test"), GEIGER_IS_TEST(GEIGER_TYPE));
  j.boolean(PSTR("g_pcnt"), gcounter.has_pcnt());
#endif
  j.uint(PSTR("fl"), Features::flags());
  if (const char* b = corium::DeviceInfo::boardName()) j.str(PSTR("board"), b);
  char t[HEALTH_TEXT];
  health_text(t, sizeof(t), health().live());
  j.str(PSTR("health"), t);
  health_text(t, sizeof(t), health().ever());
  j.str(PSTR("health_boot"), t);
}

#if M_HAS_COUNTER
void corium::AppHooks::metrics(EGHttpResponse& res, const char* cid) {
  if (corium::BootGuard::safeMode()) return;   // not counting, no histogram
  res.sendChunk(F("# HELP geiger_pulse_interval_seconds Inter-pulse intervals in seconds, log2 buckets\n"
                  "# TYPE geiger_pulse_interval_seconds histogram\n"));
  const uint8_t nb = Counter::pulse_histogram_buckets();
  uint32_t hist[nb];
  gcounter.pulse_histogram(hist);
  // cumulative, bucket b tops out at 64 us << b, last is +Inf
  uint32_t cumul = 0;
  for (uint8_t b = 0; b < nb; b++) {
    cumul += hist[b];
    if (b < nb - 1) {
      uint32_t ub_us = 64UL << b;
      corium::WebPortal::sendf(res,
        PSTR("geiger_pulse_interval_seconds_bucket{chipid=\"%s\",le=\"%lu.%06lu\"} %lu\n"),
        cid,
        (unsigned long)(ub_us / 1000000UL),
        (unsigned long)(ub_us % 1000000UL),
        (unsigned long)cumul);
    } else {
      corium::WebPortal::sendf(res,
        PSTR("geiger_pulse_interval_seconds_bucket{chipid=\"%s\",le=\"+Inf\"} %lu\n"),
        cid, (unsigned long)cumul);
    }
  }
  corium::WebPortal::sendf(res,
    PSTR("geiger_pulse_interval_seconds_count{chipid=\"%s\"} %lu\n"),
    cid, (unsigned long)cumul);
}
#endif

#if !M_HAS_COUNTER
#include "Gateway/GwApp.h"

void corium::AppHooks::metrics(EGHttpResponse& res, const char* cid) {
  if (corium::BootGuard::safeMode()) return;
  gw::metrics(gw::table(), res, cid, gw::now());
}
#endif

#if defined(CORIUM_LINUX) && M_HAS_COUNTER
#include "Corium/Platform/linux/LinuxMain.h"

// the Linux program's loop asks the geiger input
uint32_t lx_app_due(uint32_t now) { return gcounter.msUntilLoop(now); }
void lx_app_wake() { GeigerInput::post(); }
void lx_app_woke() { GeigerInput::take(); }
void lx_app_counts(char* b, size_t n) { snprintf(b, n, "cpm %d  usv/h %.3f", gcounter.get_cpm(), gcounter.get_usv()); }
#endif

#ifdef APP_SETUP_CODE
bool corium::AppHooks::setupCode(SetupScreen op, const char* host, const char* code) {
  return display.setup_code(op, host, code);
}
#endif
