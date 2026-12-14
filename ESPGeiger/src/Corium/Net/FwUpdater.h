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
    bool coreModule() override { return true; }   // safe mode still goes back
    bool runsDuringOta() override { return true; }   // its own download
    uint16_t stallMs() override { return FWU_STALL_MS; }
    void preWifi() override;
    void begin() override;
    void loop(unsigned long now) override;
    void onPrefsLoaded() override;
    const PrefGroup* prefsGroup() override;
    void registerRoutes(EGHttpServer& http) override;

    void checkNow();   // not while one runs
    void pageOpened();   // no auto install: the page checks, 12 h after the last
    bool wanted() const { return _want; }   // Check now, not started yet
#if FWU_PROMPT
    static void prompt();   // StationsAPI says check: 0 to FWP_JITTER_S later, not twice in FWP_MIN_GAP_S
#endif
    bool checking() const { return _job != nullptr; }
    Result result() const { return _result; }
    Fail lastFail() const { return _why; }
    fwu::Chan chan() const { return _chan; }
    // what the last good check said, nullptr = nothing yet or the channel changed since
    const fwu::Manifest* latest() const { return _has ? &_man : nullptr; }
    uint32_t checkedS() const { return _okS; }   // uptime second of the last good check, 0 = none
    Offer offer(uint32_t* opensAt) const;   // opensAt = epoch, only for OFFER_LATER

    // install: manifest fetched and judged again, image comes down through the Update page's writer
    // REF_OK = started
    // back = PULL, RECALL, else the newer one. A stale page can't start the other
    fwu::Refuse install(fwu::How how, bool back = false);
    bool installing() const { return _inst || _dl; }
    bool progress(uint32_t* done, uint32_t* total) const;   // false = no download yet
    fwu::Refuse refused() const { return _ref; }
    bool sent() const { return _sent; }   // the image is in, the restart is asked
    fwu::Plan plan() const;   // of the last good check, for this build
    uint32_t autoAt() const;   // this board's minute in the window, from its start
    uint8_t winStart() const;   // the auto install window, local hours
    uint8_t winEnd() const;
    bool recallAtOnce() const;   // a recall does not wait for the hours

    HttpDriver request{this};

    struct Job;   // one check
    struct Dl;    // one download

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
    void dropJob();
    void fail(Fail f, PGM_P detail = nullptr);
    const char* host();
    HttpDriver::Sent open(PGM_P path, const char* name, const char* ext, HttpMeta& m, PGM_P* why);
    fwu::Refuse busy() const;
    fwu::Refuse judge(const fwu::Manifest& m, const fwu::Kept& k, fwu::How how, fwu::Target* t) const;
    void launch();
    void load();
    void loadFail(fwu::Refuse r);
    void endInst(fwu::Refuse r);
    void autoStep();
    uint32_t autoWait(fwu::How how, uint32_t sha4, uint32_t* id) const;

    Job* _job = nullptr;
    Result _result = NEVER;
    Fail _why = F_NET;
    fwu::Chan _chan = fwu::CH_STABLE;
    bool _has = false;
    bool _want = false;    // Check now
    bool _ran = false;     // a check has started
    bool _began = false;
    bool _inst = false;    // an install's manifest is being fetched
    bool _sent = false;
    fwu::Refuse _ref = fwu::REF_OK;   // how the last install ended
    uint32_t _autoWin = fwu::WIN_NEVER;            // last auto attempt: window and image
    uint32_t _autoSha = 0;
    Dl* _dl = nullptr;
    uint32_t _first = 0;   // the first check is due
#if FWU_PROMPT
    uint32_t _ask = 0;     // a prompted check is due, 0 = none
    uint32_t _askS = 0;    // uptime second of the last prompt taken, 0 = none
#endif
    uint32_t _lastMs = 0;  // when the last check started
    uint32_t _okS = 0;
    fwu::Manifest _man;
};

PGM_P failWord(uint8_t f);   // a Fail in words

}  // namespace corium

extern corium::FwUpdater fwupdater;

#endif
#endif
