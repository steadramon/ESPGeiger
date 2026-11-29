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
#ifdef ESPG_GATEWAY
#include <string.h>
#include "App/Health.h"
#include "Corium/Console/Console.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Prefs/SystemPrefs.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/Uptime.h"
#include "Corium/Util/Wipe.h"

namespace gw {

static Table s_table;

Table& table() {
  return s_table;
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

private:
  bool _up = false;
};

static GwModule gwmodule;
CORIUM_REGISTER_MODULE(gwmodule)

static void on_lifecycle(corium::Lifecycle::Event e) {
  if (e == corium::Lifecycle::SHUTDOWN) s_table.shutdown();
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
}

void GwModule::begin() {
  if (_up) return;
  _up = true;
  s_table.begin(now());
  if (!corium::Lifecycle::on(on_lifecycle)) corium::Log::console(PSTR("Gateway: No shutdown hook, anchors reach flash on the timer only"));
  corium::Registry::every(this, 1000);
  if (!s_table.blocks_open()) corium::Log::console(PSTR("Gateway: Block list missing or unreadable, every frame is refused"));
}

void GwModule::loop(unsigned long) {
  Now n = now();
  s_table.tick(n);
  health().set(H_NO_INPUT, s_table.quiet(n.s));
}

#ifdef CORIUM_LINUX
// gwrx HEX [udp|lora|433]: a frame as it would arrive, for a test run. Says only what became of it
static void cmd_gwrx() {
  const char* hex_s = corium::Console::next();
  const char* med = corium::Console::next();
  uint8_t medium = !med || !strcmp(med, "udp") ? MED_UDP : (!strcmp(med, "lora") ? MED_LORA : MED_433);
  uint8_t b[radio::FRAME_MAX];
  size_t n = 0;
  for (size_t i = 0; hex_s && hex_s[i] && hex_s[i + 1] && n < sizeof(b); i += 2, n++) {
    char two[3] = {hex_s[i], hex_s[i + 1], 0};
    b[n] = (uint8_t)strtoul(two, nullptr, 16);
  }
  if (!n) {
    corium::Log::console(PSTR("gwrx HEX [udp|lora|433]"));
    return;
  }
  Count c = s_table.ingest(b, n, medium, -70, now());
  corium::Log::console(PSTR("gwrx: %s"), count_name(c));
}
CORIUM_REGISTER_CMD(gwrx, cmd_gwrx)
#endif

}

uint32_t gw_nodes() { return gw::nodes_live(gw::table(), gw::now()); }
uint32_t gw_frames() { return gw::frames_taken(gw::table()); }
uint32_t gw_refused() { return gw::frames_refused(gw::table()); }
#endif
