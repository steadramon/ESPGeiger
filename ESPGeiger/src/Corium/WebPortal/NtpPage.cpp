/*
  NtpPage.cpp - the Time / NTP block on /network, its JS and save.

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
#include <EGHttpServer.h>
#include <EGTimeZone.h>
#include <EGEscape.h>
#include "NtpPage.h"
#include "WebPortal.h"
#include "Corium/NTP/NTP.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/Tz.h"
#include "NTP_PAGE_JS.gz.h"

// No comments in here, it ships to the browser
#if !EG_GZ_NTP_PAGE_JS
extern const char NTP_PAGE_JS[] PROGMEM = R"HTML(
{
const x = byID("tz"), l = mk('datalist'), b = mk('button');
let z = ['Etc/UTC'];
for (let i = -14; i <= 12; i++) z.push('Etc/GMT' + (i > 0 ? '+' : '') + i);
try { z = Intl.supportedValuesOf('timeZone').concat(z); } catch (e) {}
z.forEach(t => l.append(new Option(t)));
l.id = 'zones';
x.oninput = () => { if (x.value.includes(' ')) x.value = x.value.replace(/ /g, '_'); };
b.type = 'button';
b.className = 'btn-sm btn-o r';
b.textContent = 'Detect';
b.onclick = () => { x.value = Intl.DateTimeFormat().resolvedOptions().timeZone || x.value; };
x.after(l, b);
}
)HTML";
#endif

void corium::NtpPage::form(EGHttpResponse& res) {
  // One buffer, used for the tz then the server
  static_assert(NTP_TZ_MAX <= CORIUM_HOST_MAX, "esc too small for tz");
  char esc[6 * CORIUM_HOST_MAX + 1];
  res.sendChunk(F("<form method=POST action=/ntpset><label for=tz>Timezone"));
  if (!EGTimeZone::rule(ntpclient.getTz())) res.sendChunk(F(" (not recognised)"));
  egesc_html(esc, sizeof(esc), ntpclient.getTz());
  res.sendKV(F("</label><input id=tz name=t list=zones required onfocus=this.select() maxlength=" STR(NTP_TZ_MAX) " value='"),
             esc,
             F("'>"));
#ifdef DISABLE_NTP
  res.sendChunk(F("<button type=submit>Save</button></form>"));
#else
  res.sendChunk(F("<label for=ntps>NTP server</label>"
                  "<input id=ntps name=s maxlength=" STR(CORIUM_HOST_MAX) " value='"));
  egesc_html(esc, sizeof(esc), ntpclient.getServer());
  res.sendKV(nullptr, esc, F("'><button type=submit>Save</button></form>"));
#endif
}

static void hNtpJs(EGHttpRequest& req, EGHttpResponse& res, void*) {
#if EG_GZ_NTP_PAGE_JS
  corium::WebPortal::sendGz(res, FPSTR(HTTP_CT_JS), NTP_PAGE_JS_GZ, NTP_PAGE_JS_GZ_LEN);
#else
  res.addHeader(FPSTR(HTTP_H_CACHE), FPSTR(HTTP_CACHE_FOREVER));
  res.send(200, FPSTR(HTTP_CT_JS), FPSTR(NTP_PAGE_JS));
#endif
}

static const char NTP_SAVED_BODY[] PROGMEM =
  "<p>NTP settings saved. The new timezone and server are in effect now.</p>";
static const char NTP_REFUSED_BODY[] PROGMEM =
  "<div class='a ae'>Not all saved: the server name or timezone was not valid.</div>";

static void hNtpSet(EGHttpRequest& req, EGHttpResponse& res, void*) {
  bool ok = true;
  // arg() reuses its buffer so each one is used straight away, absent = not saved
#ifndef DISABLE_NTP
  const char* s = req.arg(F("s"));
  if (!s || !corium::Prefs::put("ntp", corium::K_SERVER, s)) ok = false;
#endif
  const char* t = req.arg(F("t"));
  const char* rule = t ? EGTimeZone::rule(t) : nullptr;
  if (!rule || !corium::Tz::set(rule) || !corium::Prefs::put("ntp", corium::K_TZ,  t)) {
    ok = false;
    ntpclient.onPrefsLoaded();   // back to the saved one
  }
  bool wrote = corium::Prefs::commit();

  corium::WebPortal::beginPage(res, ok && wrote ? F("NTP Saved") : F("NTP"));
  if (!wrote) corium::WebPortal::sendNotSaved(res);
  else res.sendChunk(ok ? FPSTR(NTP_SAVED_BODY) : FPSTR(NTP_REFUSED_BODY));
  corium::WebPortal::endPage(res);
}

void corium::NtpPage::routes(EGHttpServer& http) {
  http.on(F("/ntpjs"),  EGHttpRequest::GET,  hNtpJs);
  http.on(F("/ntpset"), EGHttpRequest::POST, hNtpSet);
}
