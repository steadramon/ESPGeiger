/*
  FwPage.cpp - the firmware offer on the Update page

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
#include "Corium/WebPortal/FwPage.h"

#if CORIUM_FW_UPDATE

#include <time.h>
#include <EGEscape.h>
#include <EGHttpServer.h>
#include "App/Version.h"
#include "Corium/Net/FwUpdater.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Util/Words.h"
#include "Corium/System/BootGuard.h"
#include "Corium/System/Clock.h"
#include "Corium/System/Uptime.h"
#include "Corium/System/UpdateTrial.h"
#include "Corium/WebPortal/WebPortal.h"

using namespace corium;

static PGM_P state_word(uint8_t s) {
  switch (s) {
    case fwu::PAUSE: return PSTR("is paused");
    case fwu::PULL:  return PSTR("was withdrawn");
    default:         return PSTR("was recalled");
  }
}

static void age(char* out, size_t cap, uint32_t s) {
  if (s < 120) snprintf_P(out, cap, PSTR("%u s"), (unsigned)s);
  else if (s < 7200) snprintf_P(out, cap, PSTR("%u min"), (unsigned)(s / 60));
  else if (s < 172800) snprintf_P(out, cap, PSTR("%u h"), (unsigned)(s / 3600));
  else snprintf_P(out, cap, PSTR("%u d"), (unsigned)(s / 86400));
}

// the board's own time of day
static void local(char* out, size_t cap, uint32_t epoch) {
  time_t t = (time_t)epoch + (time_t)Clock::tzOffsetMin * 60;
  struct tm tm;
  gmtime_r(&t, &tm);
  snprintf_P(out, cap, PSTR("%04d-%02d-%02d %02d:%02d"), tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

static const char NIL[] PROGMEM = "";

// asks every 2 s and reloads once the board answers, so a check shows by itself
static const char RELOAD_JS[] PROGMEM = "<script>!function p(){setTimeout(()=>fetch('/ping',{cache:'no-store',"
  "signal:AbortSignal.timeout(1500)}).then(()=>location.reload(),p),2000)}()</script>";

// install watched like an upload: bar, then countdown once it is in (or gone, all written)
// nothing written or refused: the page says how it goes
static const char INSTALL_JS[] PROGMEM = "<script>!function(){var P=byID('fw_p'),S=byID('fw_s'),n=0,T=setTimeout,"
  "up=()=>{P.value=P.max;S.textContent='Installed.';waitBack(%u,'Keep it powered, reloading in ',t=>byID('ct').textContent=t)},"
  "w=()=>fetch('/update/progress',{cache:'no-store',signal:AbortSignal.timeout(1500)}).then(r=>r.json()).then(j=>{"
  "if(j.end)return up();if(j.err||!j.total)return ++n>4?location.reload():T(w,1000);"
  "n=0;P.max=j.total;P.value=j.done;S.textContent='Installing, '+Math.floor(j.done*100/j.total)+'%%.';T(w,1000)},"
  "()=>P.value>=P.max?up():T(w,1000));w()}()</script>";

// The newer version, when to have it
static void offer_line(EGHttpResponse& res, const FwUpdater& f, const char* v) {
  uint32_t at = 0;
  char t[20];
  FwUpdater::Offer o = f.offer(&at);
  if (o == FwUpdater::OFFER_LATER) {
    local(t, sizeof(t), at);
    WebPortal::sendf(res, PSTR("<p><b>%s</b> opens for this board at %s.</p>"), v, t);
    return;
  }
  if (o == FwUpdater::OFFER_NONE) {   // safe mode
    WebPortal::sendf(res, PSTR("<p>Latest: <b>%s</b>.</p>"), v);
    return;
  }
  WebPortal::sendf(res, PSTR("<div class='a aw'><b>%s</b> is available%s. <a href='" FWU_RELEASE_URL "%s'>Release notes</a></div>"),
                   v, o == FwUpdater::OFFER_NO_CLOCK ? PSTR(", the clock isn't set") : NIL, v);
}

// Up to date or why not, then the check
static void status_line(EGHttpResponse& res, const FwUpdater& f) {
  char t[12];
  const fwu::Manifest* m = f.latest();
  char v[6 * fwu::VER_MAX + 1];
  if (m) egesc_html(v, sizeof(v), m->ver);
  if (m && f.plan() == fwu::PLAN_NEW) offer_line(res, f, v);
  res.sendChunk(F("<p>"));
  if (m && f.plan() == fwu::PLAN_NONE) {
    if (m->state == fwu::LIVE) res.sendChunk(F("Up to date. "));
    else WebPortal::sendf(res, PSTR("<b>%s</b> %s. "), v, state_word(m->state));
  } else if (f.result() == FwUpdater::NO_MANIFEST) {
    res.sendChunk(F("No release found for this build. "));
  } else if (f.result() == FwUpdater::OLDER) {
    res.sendChunk(F("The server's release is older than this build. "));
  } else if (f.result() == FwUpdater::NO_HOST) {
    res.sendChunk(F("Channel alpha needs an update host. "));
  }
  if (f.result() == FwUpdater::FAILED) {
    WebPortal::sendf(res, PSTR("The last check failed: %s.</p>"), failWord(f.lastFail()));
  } else if (f.checkedS()) {
    age(t, sizeof(t), Uptime::since(f.checkedS()));
    WebPortal::sendf(res, PSTR("Checked %s ago.</p>"), t);
  } else {
    res.sendChunk(F("Not checked yet.</p>"));
  }
}

// The label is pre, ver, post. Side by side
static void button(EGHttpResponse& res, PGM_P path, PGM_P pre, const char* ver, PGM_P post, PGM_P attr = NIL) {
  WebPortal::sendf(res, PSTR("<form class=il method=post action=%s><button%s>%s%s%s</button></form>"), path, attr, pre, ver, post);
}

// The newer version or the way back, then the check, in one row
static void act_line(EGHttpResponse& res, const FwUpdater& f) {
  const fwu::Manifest* m = f.latest();
  char v[6 * fwu::VER_MAX + 1];
  char p[6 * fwu::VER_MAX + 1];
  fwu::Plan plan = m ? f.plan() : fwu::PLAN_NONE;
  if (m) {
    egesc_html(v, sizeof(v), m->ver);
    egesc_html(p, sizeof(p), m->prev);
  }
  if (plan == fwu::PLAN_PULL) {
    WebPortal::sendf(res, PSTR("<div class='a aw'>Version %s was withdrawn.</div>"), v);
  } else if (plan == fwu::PLAN_RECALL) {
    WebPortal::sendf(res, PSTR("<div class='a ae'>Version %s was recalled. This board returns to %s%s.</div>"), v, p,
                     f.recallAtOnce() ? " by itself" : " in the install hours");
  }
  uint32_t at;
  switch (plan) {
    case fwu::PLAN_NEW: {
      FwUpdater::Offer o = f.offer(&at);
      if (o == FwUpdater::OFFER_NOW) button(res, W_FW_INSTALL, PSTR("Install "), v, NIL);
      else if (o != FwUpdater::OFFER_NONE) button(res, W_FW_ANYWAY, PSTR("Install "), v, PSTR(" now anyway"));
      break;
    }
    case fwu::PLAN_PULL:
      button(res, W_FW_BACK, PSTR("Go back to "), p, NIL);
      break;
    case fwu::PLAN_RECALL:
      button(res, W_FW_BACK, PSTR("Go back now to "), p, NIL);
      break;
    default:
      break;
  }
  button(res, W_FW_CHECK, PSTR("Check now"), NIL, NIL, PSTR(" class=btn-o"));
}

// What an install is doing, shown as an upload is. False = none running
static bool install_line(EGHttpResponse& res, const FwUpdater& f) {
  uint32_t done, total;
  if (f.progress(&done, &total) && total) {
    WebPortal::sendf(res, PSTR("<p id=fw_s>Installing, %u%%.</p>"), (unsigned)(done * 100u / total));   // a 2 MB image * 100 fits
  } else if (f.installing()) {
    res.sendChunk(F("<p id=fw_s>Starting the install.</p>"));
    done = 0;
    total = 1;
  } else if (f.sent()) {
    res.sendChunk(F("<p id=fw_s>Installed.</p>"));   // the restart is asked, the script counts it down
    done = total = 1;
  } else {
    return false;
  }
  WebPortal::sendf(res, PSTR("<progress id=fw_p value=%u max=%u></progress>"
                             "<p class=muted id=ct>Keep it powered, it restarts when done.</p>"), (unsigned)done, (unsigned)total);
  WebPortal::sendf(res, INSTALL_JS, (unsigned)WebPortal::FLASH_SECS);
  return true;
}

// This image on test: nothing to offer till it passes. False = not on test
static bool trial_line(EGHttpResponse& res) {
#if CORIUM_UPDATE_TRIAL
  if (UpdateTrial::armed()) {
    res.sendChunk(F("<p>Update recently applied, confirming stability. Please keep it powered.</p>"));
    return true;
  }
#endif
  return false;
}

// The last image was sent back
static void rolled_line(EGHttpResponse& res) {
#if CORIUM_UPDATE_TRIAL
  if (UpdateTrial::rolledFrom()) res.sendChunk(F("<p>The last update didn't run properly, so this board went back.</p>"));
#endif
}

static void auto_line(EGHttpResponse& res, const FwUpdater& f) {
  if (BootGuard::safeMode()) return;
  res.sendChunk(F("<p class=muted>Automatic install is "));
  if (!Prefs::getBool("fw", "auto")) {
    res.sendChunk(F("off, so the board checks only when this page opens.</p>"));
    return;
  }
  uint8_t s = f.winStart();
  uint8_t e = f.winEnd();
  if (!fwu::winSpan(s, e)) {
    res.sendChunk(F("on, but the start and end hours match, so it never runs.</p>"));
    return;
  }
  uint32_t at = (s * 60u + f.autoAt()) % 1440u;
  WebPortal::sendf(res, PSTR("on, %02u:00 to %02u:00 board time, this board at %02u:%02u.</p>"),
                   (unsigned)s, (unsigned)e, (unsigned)(at / 60), (unsigned)(at % 60));
}

void corium::fwPageOpened() { fwupdater.pageOpened(); }

void corium::sendFwPage(EGHttpResponse& res) {
  const FwUpdater& f = fwupdater;
  WebPortal::sendf(res, PSTR("<div class=card><h2>Firmware</h2><p><b>" RELEASE_VERSION "</b> <span class=muted>%s channel</span></p>"),
                   fwu::chanName(f.chan()));
  if (!install_line(res, f) && !trial_line(res)) {
    if (f.checking() || f.wanted()) {
      res.sendChunk(F("<p>Checking now.</p>"));
      res.sendChunk(FPSTR(RELOAD_JS));
    } else {
      status_line(res, f);
      if (f.refused() != fwu::REF_OK) WebPortal::sendf(res, PSTR("<p>Not installed: %s.</p>"), fwu::refWord(f.refused()));
      act_line(res, f);
    }
    rolled_line(res);
    auto_line(res, f);
  }
  res.sendChunk(F("</div>"));
}

#endif
