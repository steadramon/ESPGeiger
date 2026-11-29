/*
  GwModule.cpp - The gateway module: prefs, the table's clock, pages, a way in for a test.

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

#include "GwApp.h"
#include "GwPrefs.h"
#include "Feed.h"
#ifdef ESPG_GATEWAY
#include <string.h>
#include "App/Health.h"
#include "Corium/Console/Console.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/Net/Wifi.h"
#include "Corium/Net/WifiStable.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Prefs/SystemPrefs.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/Uptime.h"
#include "Corium/Util/Wipe.h"

namespace gw {

static Table s_table;
static Feed s_feed(s_table);

Table& table() {
  return s_table;
}

Feed& feed() {
  return s_feed;
}

Now now() {
  return Now{(uint32_t)millis(), (uint32_t)corium::Uptime::seconds()};
}

uint32_t random_word() {
  return corium::DeviceInfo::hwRandom();
}

bool web_pass_ok() {
  char kept[WEB_PASS_MAX + 1];
  const char* p = corium::SystemPrefs::webPass(kept);
  bool ok = p && strlen(p) >= WEB_PASS_MIN;
  wipe(kept, sizeof(kept));
  return ok;
}

// ---- the module

static const corium::MenuEntry GW_MENU[] PROGMEM = {
  {"/nodes", "Nodes"},
  {"/keys", "Keys"},
  {"", ""},
};

class GwModule : public corium::Module {
public:
  const char* name() override { return PSTR("gw"); }
  const corium::PrefGroup* prefsGroup() override { return prefs_group(); }
  const corium::MenuEntry* menuEntries() override { return GW_MENU; }
  uint8_t displayOrder() override { return 12; }
  void onPrefsLoaded() override;
  void registerRoutes(EGHttpServer& http) override { routes(http, s_table); }
  void begin() override;
  void loop(unsigned long now) override;
  size_t statusJson(char* buf, size_t cap) override;
  void pace();

private:
  bool _up = false;
};

static GwModule gwmodule;
CORIUM_REGISTER_MODULE(gwmodule)

static void on_lifecycle(corium::Lifecycle::Event e) {
  if (e != corium::Lifecycle::SHUTDOWN) return;
  s_feed.stop();   // nothing more comes in while the lists are written
  s_table.shutdown();
}

// Saved or loaded: the switch, and a master the Keys page did not change
void GwModule::onPrefsLoaded() {
  s_table.show_nokey = corium::Prefs::getBool("gw", K_NOKEY);
  s_table.persist = persist_masters;
  Masters m = read_masters();
  Masters had = s_table.keys.save();
  if (!_up) s_table.keys.load(m);
  else if (memcmp(&m, &had, sizeof(m)) != 0) s_table.reload_keys(m);
  wipe(&m, sizeof(m));
  wipe(&had, sizeof(had));
  uint32_t port = corium::Prefs::getUInt("gw", K_UDP_PORT);
  s_feed.configure(corium::Prefs::getBool("gw", K_UDP), (port > 0 && port < 65536) ? (uint16_t)port : GW_UDP_PORT);
  if (!_up) return;
  pace();
  corium::Registry::post(this);   // binds next pass, not next period
}

// as often as a datagram can wait, 1 s with no feed
void GwModule::pace() {
  corium::Registry::every(this, s_feed.on() ? GW_UDP_POLL_MS : 1000);
}

void GwModule::begin() {
  if (_up) return;
  _up = true;
  s_table.begin(now());
  if (!corium::Lifecycle::on(on_lifecycle)) corium::Log::console(PSTR("Gateway: No shutdown hook, anchors reach flash on the timer only"));
  pace();
  if (!s_table.blocks_open()) corium::Log::console(PSTR("Gateway: Block list missing or unreadable, every frame is refused"));
}

void GwModule::loop(unsigned long) {
  Now n = now();
  bool link = corium::Wifi::connected;
  bool more = s_feed.loop(n, link, corium::Wifi::connectedAtMs);
  s_table.tick(n);
  health().set(H_NO_INPUT, s_table.quiet(n.s));
  health().set(H_FEED, s_feed.state() == Feed::F_FAILED);
  health().set(H_NOGROUP, s_feed.state() == Feed::F_BOUND && !s_feed.group_ok());
  if (more) corium::Registry::post(this);   // cap reached, rest isn't left to the period
}

size_t GwModule::statusJson(char* buf, size_t cap) {
  static const char* const STATE[] = {"off", "wait", "bound", "failed"};
  static const char* const ERR[] = {"", "memory", "bind"};
  const char* why = s_feed.group_why();   // bound with no group: the reason is the err
  return snprintf_P(buf, cap, PSTR("\"gw\":{\"feed\":\"%s\",\"port\":%u,\"group\":%u,\"err\":\"%s\",\"read\":%lu,\"rebinds\":%lu}"),
                    STATE[s_feed.state()], (unsigned)s_feed.port(), s_feed.group_ok() ? 1u : 0u, *why ? why : ERR[s_feed.err()],
                    (unsigned long)s_feed.datagrams(), (unsigned long)s_feed.rebinds());
}


}

#ifdef CORIUM_LINUX
#include "Corium/Platform/linux/LinuxMain.h"
// a datagram ends the loop's wait, pass runs now
void lx_app_wake() { corium::Registry::post(&gw::gwmodule); }
void lx_app_woke() {}
#endif

uint32_t gw_nodes() { return gw::nodes_live(gw::table(), gw::now()); }
uint32_t gw_frames() { return gw::frames_taken(gw::table()); }
uint32_t gw_refused() { return gw::frames_refused(gw::table()); }
#endif
