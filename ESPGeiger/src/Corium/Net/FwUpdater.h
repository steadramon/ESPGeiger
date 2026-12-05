/*
  FwUpdater.h - Signed firmware update, the check: fetch, verify, parse, remember, show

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

#ifndef CORIUM_FWUPDATER_H
#define CORIUM_FWUPDATER_H

#include "App/AppConfig.h"

#if CORIUM_FW_UPDATE

#include "Corium/Module/Module.h"
#include "Corium/Net/FwUpdate.h"
#include "Corium/Net/HttpDriver.h"

namespace corium {

class FwUpdater : public Module {
  public:
    enum Result : uint8_t { NEVER, OK, NO_MANIFEST, OLDER, NO_HOST, FAILED };   // the last check
    enum Fail : uint8_t { F_NET, F_MEM, F_ROOT, F_KEY, F_SIZE, F_SIG, F_RULES, F_SAVE };
    enum Offer : uint8_t { OFFER_NONE, OFFER_NOW, OFFER_LATER, OFFER_NO_CLOCK };

    const char* name() override { return PSTR("fw"); }
    bool requiresWifi() override { return true; }
    uint16_t stallMs() override { return FWU_STALL_MS; }
    void begin() override;
    void loop(unsigned long now) override;
    void onPrefsLoaded() override;
    const PrefGroup* prefsGroup() override;
    void registerRoutes(EGHttpServer& http) override;

    void checkNow();   // not while one runs
    bool checking() const { return _job != nullptr; }
    Result result() const { return _result; }
    Fail lastFail() const { return _why; }
    fwu::Chan chan() const { return _chan; }
    // what the last good check said, nullptr = nothing yet or the channel changed since
    const fwu::Manifest* latest() const { return _has ? &_man : nullptr; }
    uint32_t checkedS() const { return _okS; }   // uptime second of the last good check, 0 = none
    Offer offer(uint32_t* opensAt) const;   // opensAt = epoch, only for OFFER_LATER

    HttpDriver request{this};

    struct Job;   // one check

  private:
    void start(unsigned long now);
    void step();
    bool get(uint8_t which, const char* name, bool sig);
    CORIUM_NODISCARD bool begin_sig(uint8_t which);
    void got_man();
    void got_key();
    void got_sig();
    void got_cert_sig();
    void got_man_sig();
    void done(Result r);
    void fail(Fail f, PGM_P detail = nullptr);
    const char* host();

    Job* _job = nullptr;
    Result _result = NEVER;
    Fail _why = F_NET;
    fwu::Chan _chan = fwu::CH_STABLE;
    bool _has = false;
    bool _want = false;    // Check now
    bool _ran = false;     // a check has started
    bool _began = false;
    uint32_t _lastMs = 0;  // when the last check started
    uint32_t _okS = 0;
    fwu::Manifest _man;
};

PGM_P failWord(uint8_t f);   // a Fail in words

}  // namespace corium

extern corium::FwUpdater fwupdater;

#endif
#endif
