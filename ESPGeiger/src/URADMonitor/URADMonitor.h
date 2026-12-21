/*
  URADMonitor.h - uRADMonitor upload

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
#ifndef URADMONITOR_H
#define URADMONITOR_H
#ifdef URADMONITOROUT
#include <stdint.h>
#include <stddef.h>
#include "Corium/Platform/Flash.h"
#include "Corium/Net/HttpPoster.h"
#include "Corium/Prefs/Prefs.h"

// s between uploads, pref settable
#ifndef URADMON_INTERVAL
#define URADMON_INTERVAL 60
#endif

#define URADMON_INTERVAL_MIN 60
#define URADMON_INTERVAL_MAX 1800

#ifndef URADMON_URL
#define URADMON_URL "http://data.uradmonitor.com/api/v1/upload/exp/"
#endif

// 0C, the HV volts, on HV builds. 0 = never
#ifndef URADMON_SEND_HV
#define URADMON_SEND_HV 1
#endif

#define URADMON_ID_LEN 8   // hex
#define URADMON_REPLY_MAX 128   // reply bytes kept

// counter.tube to uRADMonitor's tube id, 0 = not on their list
uint8_t uradmon_tube(uint8_t tube);
// 8 hex digits of "setid" in the reply, out gets them and a 0
bool uradmon_setid(const char* reply, char* out);

class URADMonitor : public corium::HttpPoster {
  public:
    URADMonitor();
    const char* name() override { return PSTR("uradmon"); }
    void onPrefsLoaded() override;
    const corium::PrefGroup* prefsGroup() override;
    uint8_t displayOrder() override { return 35; }
  protected:
    bool prepare(char* url, size_t cap, const char** body) override;
    bool interpret(const char* reply) override;
    const char* logTag() override { return PSTR("uRADMonitor"); }
    const char* method() const override { return "POST"; }
    PGM_P contentType() const override;
    uint8_t headers(const corium::HttpHeader** h) override;
    size_t replyCap() const override { return URADMON_REPLY_MAX; }
  private:
    uint16_t _interval_s = URADMON_INTERVAL;
    char _id[URADMON_ID_LEN + 1] = {};
    corium::HttpHeader _hdr[3] = {};
};

extern URADMonitor uradmon;

#endif
#endif
