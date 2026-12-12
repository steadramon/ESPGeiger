/*
  GeigerInput/GmcTrialMod.cpp - runs the GMC trial once the program is up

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
#include "GmcTrial.h"

#ifdef CORIUM_LINUX_STATION
#include "Gmc.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/Platform/linux/LinuxMain.h"
#include "Corium/System/FastMillis.h"
#include "Corium/WebPortal/WebPortal.h"

namespace {

GmcLink s_link;
GeigerPort<64> s_port;

void t_open(const char* path, uint32_t baud, uint32_t now) {
  lx_gser_set(path, 0);   // the baud is the trial's
  s_link.begin(baud, -1, -1, now);
}

int t_poll(uint32_t now) {
  s_link.loop(s_port, now);
  if (s_link.found()) return 1;
  if (lx_gser_held()) return -2;
  return s_link.fails() ? -1 : 0;
}

void t_close() {
  s_port.end();   // the line as it was, the port free
  lx_gser_set(nullptr, 0);
}

const TrialOps OPS = {lx_trial_mark, t_open, t_poll, t_close, lx_trial_found};

// after the web server is up
class GmcTrialMod : public corium::Module {
  public:
    const char* name() override { return PSTR("gmctrial"); }
    void loop(unsigned long now) override {
      if (!_started) {
        _started = true;
        const char* port = lx_trial_port();
        if (port) _trial.start(OPS, port, (uint32_t)now);
      }
      _trial.loop((uint32_t)now);
      if (_trial.restart() && !_asked) {
        _asked = true;
        corium::WebPortal::requestRestart();
      }
    }
  private:
    GmcTrial _trial;
    bool _started = false;
    bool _asked = false;
};

GmcTrialMod gmctrial;
CORIUM_REGISTER_MODULE(gmctrial)

}  // namespace

#endif
