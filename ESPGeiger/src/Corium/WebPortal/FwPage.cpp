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
#include "Corium/System/BootGuard.h"
#include "Corium/System/Clock.h"
#include "Corium/System/Uptime.h"
#include "Corium/WebPortal/WebPortal.h"

using namespace corium;

static PGM_P state_word(uint8_t s) {
  switch (s) {
    case fwu::LIVE:  return PSTR("live");
    case fwu::PAUSE: return PSTR("paused");
    case fwu::PULL:  return PSTR("withdrawn");
    default:         return PSTR("recalled");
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

static void latest_line(EGHttpResponse& res, const FwUpdater& f) {
  const fwu::Manifest* m = f.latest();
  if (m) {
    char v[6 * fwu::VER_MAX + 1];
    egesc_html(v, sizeof(v), m->ver);
    WebPortal::sendf(res, PSTR("<p>Latest <b>%s</b>, %s. <a href='" FWU_RELEASE_URL "%s'>Release</a></p>"), v, state_word(m->state), v);
  } else if (f.result() == FwUpdater::NO_MANIFEST) {
    res.sendChunk(F("<p>No manifest on the server for this build.</p>"));
  } else if (f.result() == FwUpdater::OLDER) {
    res.sendChunk(F("<p>The manifest is older than this build.</p>"));
  } else if (f.result() == FwUpdater::NO_HOST) {
    res.sendChunk(F("<p>Channel alpha needs an update host, nothing is checked.</p>"));
  }
}

static void offer_line(EGHttpResponse& res, const FwUpdater& f) {
  uint32_t at = 0;
  char t[20];
  switch (f.offer(&at)) {
    case FwUpdater::OFFER_NOW:
      res.sendChunk(F("<div class='a aw'>A new version is available.</div>"));
      break;
    case FwUpdater::OFFER_LATER:
      local(t, sizeof(t), at);
      WebPortal::sendf(res, PSTR("<p>A new version opens for this board at %s.</p>"), t);
      break;
    case FwUpdater::OFFER_NO_CLOCK:
      res.sendChunk(F("<div class='a aw'>A new version is available, the clock isn't set so when it opens for this board isn't known.</div>"));
      break;
    default:
      break;
  }
}

static void button(EGHttpResponse& res, const __FlashStringHelper* path, PGM_P label, const char* ver) {
  res.sendChunk(F("<form method=post action="));
  res.sendChunk(path);
  res.sendChunk(F("><button>"));
  WebPortal::sendf(res, label, ver);
  res.sendChunk(F("</button></form>"));
}

// The newer version, or the way back
static void act_line(EGHttpResponse& res, const FwUpdater& f) {
  const fwu::Manifest* m = f.latest();
  if (!m || f.installing() || f.sent()) return;
  char v[6 * fwu::VER_MAX + 1];
  char p[6 * fwu::VER_MAX + 1];
  egesc_html(v, sizeof(v), m->ver);
  egesc_html(p, sizeof(p), m->prev);
  uint32_t at;
  switch (f.plan()) {
    case fwu::PLAN_NEW: {
      FwUpdater::Offer o = f.offer(&at);
      if (o == FwUpdater::OFFER_NOW) button(res, F("/fwinstall"), PSTR("Install %s"), v);
      else if (o != FwUpdater::OFFER_NONE) button(res, F("/fwanyway"), PSTR("Install %s now anyway"), v);
      break;
    }
    case fwu::PLAN_PULL:
      WebPortal::sendf(res, PSTR("<p>Version %s was withdrawn.</p>"), v);
      button(res, F("/fwback"), PSTR("Go back to %s"), p);
      break;
    case fwu::PLAN_RECALL:
      WebPortal::sendf(res, PSTR("<p>Version %s was recalled. This board goes back to %s by itself%s.</p>"), v, p,
                       f.recallAtOnce() ? "" : " in the install hours");
      button(res, F("/fwback"), PSTR("Go back now to %s"), p);
      break;
    default:
      break;
  }
}

// What an install is doing, or how the last one ended
static void install_line(EGHttpResponse& res, const FwUpdater& f) {
  uint32_t done, total;
  if (f.progress(&done, &total)) {
    WebPortal::sendf(res, PSTR("<p>Installing, %u of %u bytes. The board restarts by itself.</p><progress value=%u max=%u></progress>"),
                     (unsigned)done, (unsigned)total, (unsigned)done, (unsigned)total);
  } else if (f.installing()) {
    res.sendChunk(F("<p>Asking the server again.</p>"));
  } else if (f.sent()) {
    res.sendChunk(F("<p>Installed, the board restarts by itself.</p>"));
  } else if (f.refused() != fwu::REF_OK) {
    WebPortal::sendf(res, PSTR("<p>Not installed: %s.</p>"), fwu::refWord(f.refused()));
    return;
  } else {
    return;
  }
  if (f.installing()) res.sendChunk(F("<script>setTimeout(function(){location.reload()},3000)</script>"));
}

static void auto_line(EGHttpResponse& res, const FwUpdater& f) {
  if (BootGuard::safeMode()) return;
  if (!Prefs::getBool("fw", "auto")) {
    res.sendChunk(F("<p>Automatic install is off. A recalled version still goes back by itself.</p>"));
    return;
  }
  uint8_t s = f.winStart();
  uint8_t e = f.winEnd();
  if (!fwu::winSpan(s, e)) {
    res.sendChunk(F("<p>Automatic install is on, but its hours start and end together, so it never runs.</p>"));
    return;
  }
  uint32_t at = (s * 60u + f.autoAt()) % 1440u;
  WebPortal::sendf(res, PSTR("<p>Automatic install is on, between %02u:00 and %02u:00 board time, this board at %02u:%02u.</p>"),
                   (unsigned)s, (unsigned)e, (unsigned)(at / 60), (unsigned)(at % 60));
}

static void check_line(EGHttpResponse& res, const FwUpdater& f) {
  char t[12];
  if (f.checking()) {
    res.sendChunk(F("<p>Checking now, reload in a few seconds.</p>"));
    return;
  }
  if (f.result() == FwUpdater::FAILED) WebPortal::sendf(res, PSTR("<p>The last check failed: %s.</p>"), failWord(f.lastFail()));
  if (!f.checkedS()) {
    res.sendChunk(F("<p>No good check yet.</p>"));
    return;
  }
  age(t, sizeof(t), Uptime::since(f.checkedS()));
  WebPortal::sendf(res, PSTR("<p>Last good check %s ago.</p>"), t);
}

void corium::sendFwPage(EGHttpResponse& res) {
  const FwUpdater& f = fwupdater;
  WebPortal::sendf(res, PSTR("<div class=card><h2>Firmware</h2><p>This build <b>" RELEASE_VERSION "</b>, channel %s.</p>"), fwu::chanName(f.chan()));
  latest_line(res, f);
  offer_line(res, f);
  act_line(res, f);
  install_line(res, f);
  auto_line(res, f);
  check_line(res, f);
  res.sendChunk(F("<form method=post action=/fwcheck><button>Check now</button></form></div>"));
}

#endif
