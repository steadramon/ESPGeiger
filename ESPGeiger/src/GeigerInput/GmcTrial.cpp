/*
  GeigerInput/GmcTrial.cpp - the Linux station asks the one counter port udev tagged, once, if a GMC answers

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
#include "Corium/Logger/Logger.h"
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

size_t lx_ports(const char* dir, char* path, size_t cap) {
  path[0] = 0;
  DIR* d = opendir(dir);
  if (!d) return 0;
  size_t n = 0;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    if (!n++) {
      const int w = snprintf(path, cap, "%s/%s", dir, e->d_name);
      if (w < 0 || (size_t)w >= cap) path[0] = 0;
    }
  }
  closedir(d);
  return n;
}

bool lx_byid(const char* dir, const char* port, char* out, size_t cap) {
  char want[PATH_MAX];
  if (!realpath(port, want)) return false;
  DIR* d = opendir(dir);
  if (!d) return false;
  char best[NAME_MAX + 1] = {};
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    char full[PATH_MAX], real[PATH_MAX];
    if (snprintf(full, sizeof(full), "%s/%s", dir, e->d_name) >= (int)sizeof(full)) continue;
    if (!realpath(full, real) || strcmp(real, want)) continue;
    if (!best[0] || strcmp(e->d_name, best) < 0) snprintf(best, sizeof(best), "%s", e->d_name);   // the same one every boot
  }
  closedir(d);
  if (!best[0]) return false;
  const int w = snprintf(out, cap, "%s/%s", dir, best);
  return w > 0 && (size_t)w < cap;
}

void GmcTrial::start(const TrialOps& ops, const char* path, uint32_t now) {
  _ops = &ops;
  _path = path;
  _at = 0;
  _restart = false;
  _st = DONE;
  if (!path || !path[0]) return;
  // the mark first: a crash in the open must not run it again
  if (!ops.mark()) {
    corium::Log::console(PSTR("GeigerGmc: the port was not tried, the mark was not kept"));
    return;
  }
  corium::Log::console(PSTR("GeigerGmc: asking %s for its version"), path);
  _st = RUN;
  ops.open(path, LX_TRIAL_BAUDS[0], now);
}

void GmcTrial::next(uint32_t now) {
  _ops->close();
  if (++_at < sizeof(LX_TRIAL_BAUDS) / sizeof(LX_TRIAL_BAUDS[0])) {
    _ops->open(_path, LX_TRIAL_BAUDS[_at], now);
    return;
  }
  corium::Log::console(PSTR("GeigerGmc: no GMC answered on %s, choose the input on the Config page"), _path);
  _st = DONE;
}

void GmcTrial::loop(uint32_t now) {
  if (_st != RUN) return;
  const int r = _ops->poll(now);
  if (r == 0) return;
  if (r == 1) {
    const uint32_t baud = LX_TRIAL_BAUDS[_at];
    _ops->close();
    _st = DONE;
    _restart = _ops->found(_path, baud);
    return;
  }
  if (r == -2) {
    _ops->close();
    corium::Log::console(PSTR("GeigerGmc: %s is in use by another program, not asked"), _path);
    _st = DONE;
    return;
  }
  next(now);
}

#endif
