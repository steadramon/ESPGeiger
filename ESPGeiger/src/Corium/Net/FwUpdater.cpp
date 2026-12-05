/*
  FwUpdater.cpp - Signed firmware update, the check: fetch, verify, parse, remember, show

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
#include "Corium/Net/FwUpdater.h"

#if CORIUM_FW_UPDATE

#include <new>
#include <string.h>
#include <EGHttpServer.h>
#include "App/Version.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/Clock.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/Spread.h"
#include "Corium/System/Uptime.h"
#include "Corium/Util/SlhVerify.h"

corium::FwUpdater fwupdater;
CORIUM_REGISTER_MODULE(fwupdater)

using namespace corium;
using namespace corium::fwu;

CORIUM_PSTR(K_CHAN, "chan");
CORIUM_PSTR(K_HOST, "host");
CORIUM_PSTR(K_AUTO, "auto");
CORIUM_PSTR(K_START, "start");
CORIUM_PSTR(K_END, "end");
CORIUM_PSTR(FW_L_AUTO, "Install updates automatically");
CORIUM_PSTR(FW_H_AUTO, "A new version goes in by itself, only inside the hours below");
CORIUM_PSTR(FW_L_START, "Install window opens (hour)");
CORIUM_PSTR(FW_L_END, "Install window closes (hour)");
CORIUM_PSTR(FW_P_CHAN, "[a-z]+");
CORIUM_PSTR(FW_P_HOST, "[A-Za-z0-9._:\\-]+");

static const Pref FW_PREF_ITEMS[] PROGMEM = {
  {K_CHAN,  nullptr,    nullptr,   "",                    FW_P_CHAN, 0, 0,  7,                   P_STRING, P_HIDDEN | P_LOCAL},
  {K_HOST,  nullptr,    nullptr,   "",                    FW_P_HOST, 0, 0,  CORIUM_HOST_MAX + 6, P_STRING, P_HIDDEN | P_LOCAL},
  {K_AUTO,  FW_L_AUTO,  FW_H_AUTO, STR(FWU_AUTO_DEFAULT), nullptr,   0, 0,  0,                   P_BOOL,   0},
  {K_START, FW_L_START, nullptr,   STR(FWU_AUTO_START),   nullptr,   0, 23, 0,                   P_UINT,   0},
  {K_END,   FW_L_END,   nullptr,   STR(FWU_AUTO_END),     nullptr,   0, 23, 0,                   P_UINT,   0},
};

static const PrefGroup FW_PREF_GROUP PROGMEM = {
  "fw", "Firmware update", 1,
  FW_PREF_ITEMS,
  sizeof(FW_PREF_ITEMS) / sizeof(FW_PREF_ITEMS[0]),
};

const PrefGroup* FwUpdater::prefsGroup() { return &FW_PREF_GROUP; }

static const char OWN_VER[] PROGMEM = RELEASE_VERSION;
static const char ENV_NAME[] PROGMEM = BUILD_ENV;

// What a fetch is for. The sink and the handlers read it
enum Step : uint8_t { S_MAN, S_KEY, S_KSIG, S_SIG };

// One check, it lives from the first fetch to the verdict
struct FwUpdater::Job {
  Kept kept;
  Manifest man;
  Cert cert;
  SlhVerify slh;
  HttpDriver* drv;
  Chan chan;
  uint8_t step;
  bool over;      // a reply came past its buffer
  bool moved;     // the sink took bytes since the last look
  uint32_t kid;   // of the manifest
  uint16_t n;     // manifest bytes
  uint16_t cn;    // certificate bytes
  char env[sizeof(BUILD_ENV)];
  char text[FWU_MANIFEST_MAX];
  char key[FWU_CERT_MAX];
};

static int add(char* to, uint16_t* len, size_t cap, bool* over, const uint8_t* b, size_t n) {
  if (n > cap - *len) {
    *over = true;
    return -1;
  }
  memcpy(to + *len, b, n);
  *len = (uint16_t)(*len + n);
  return (int)n;
}

// A reply that isn't a 200 is dropped here, step() says what it was
static int sink(void* arg, const uint8_t* b, size_t n) {
  FwUpdater::Job* j = (FwUpdater::Job*)arg;
  if (j->drv->status() != 200) return (int)n;
  if (j->step == S_MAN) return add(j->text, &j->n, sizeof(j->text), &j->over, b, n);
  if (j->step == S_KEY) return add(j->key, &j->cn, sizeof(j->key), &j->over, b, n);
  size_t took = j->slh.feed(b, n);
  if (took) j->moved = true;
  return (int)took;
}

PGM_P corium::failWord(uint8_t f) {
  switch (f) {
    case FwUpdater::F_NET:   return PSTR("no answer");
    case FwUpdater::F_MEM:   return PSTR("no memory");
    case FwUpdater::F_ROOT:  return PSTR("no root key");
    case FwUpdater::F_KEY:   return PSTR("key refused");
    case FwUpdater::F_SIZE:  return PSTR("reply too long");
    case FwUpdater::F_SIG:   return PSTR("bad signature");
    case FwUpdater::F_RULES: return PSTR("manifest refused");
    default:                 return PSTR("not saved");
  }
}

static void pgm(char* to, size_t cap, PGM_P from) {
  strncpy_P(to, from, cap - 1);
  to[cap - 1] = '\0';
}

static Chan pick() {
  char own[sizeof(OWN_VER)];
  pgm(own, sizeof(own), OWN_VER);
  return chanFor(Prefs::getString("fw", K_CHAN), own);
}

void FwUpdater::onPrefsLoaded() {
  Chan c = pick();
  if (c == _chan) return;
  _chan = c;
  _has = false;   // that was another channel's
  _result = NEVER;
}

void FwUpdater::begin() {
  if (_began) return;
  _began = true;
  uint32_t now = fastMillis();
  Registry::every(this, FWU_CHECK_H * 3600000UL);
  Registry::dueAt(this, now + spread(PSTR("fw"), FWU_FIRST_MIN * 60) * 1000UL);
}

void FwUpdater::checkNow() {
  if (_job) return;
  _want = true;
  Registry::post(this);
}

// The registry runs this on its period, on a post and while a fetch runs. Only the first two start a check
void FwUpdater::loop(unsigned long now) {
  if (_job) {
    step();
    return;
  }
  if (_want || !_ran || (uint32_t)(now - _lastMs) >= FWU_CHECK_H * 3600000UL) start(now);
}

// The update host if one is set, else the public one. Alpha never uses the public one
const char* FwUpdater::host() {
  const char* set = Prefs::getString("fw", K_HOST);
  if (set[0]) return set;
  return _chan == CH_ALPHA ? nullptr : FWU_HOST;
}

void FwUpdater::done(Result r) {
  delete _job;
  _job = nullptr;
  _result = r;
  if (r == NO_MANIFEST || r == OLDER) _has = false;
}

void FwUpdater::fail(Fail f, PGM_P detail) {
  Log::console(PSTR("fw: %s%s%s"), failWord(f), detail ? ": " : "", detail ? detail : "");
  _why = f;
  done(FAILED);
}

void FwUpdater::start(unsigned long now) {
  _want = false;
  _ran = true;
  _lastMs = now;
  if (!host()) {
    Log::console(PSTR("fw: alpha, no update host set"));
    done(NO_HOST);
    return;
  }
  _job = new (std::nothrow) Job();
  if (!_job) {
    fail(F_MEM);
    return;
  }
  _job->drv = &request;
  _job->chan = _chan;
  pgm(_job->env, sizeof(_job->env), ENV_NAME);
  if (keptLoad(&_job->kept) == LOAD_BAD) Log::console(PSTR("fw: kept state damaged, starting empty"));
  (void)get(S_MAN, _job->env, false);
}

// one fetch of <path><name>, .sig after it for a signature. false = failed, job gone
bool FwUpdater::get(uint8_t which, const char* name, bool sig) {
  char path[8];
  char url[7 + CORIUM_HOST_MAX + 6 + sizeof(path) + sizeof(BUILD_ENV) + 4];
  bool key = which == S_KEY || which == S_KSIG;
  pgm(path, sizeof(path), chanPath(key && _job->chan == CH_PREVIEW ? CH_STABLE : _job->chan));   // preview has the server's key too
  int n = snprintf_P(url, sizeof(url), PSTR("http://%s%s%s%s"), host(), path, name, sig ? ".sig" : "");
  if (n < 0 || (size_t)n >= sizeof(url)) {
    fail(F_NET, PSTR("URL too long"));
    return false;
  }
  HttpMeta m;
  m.method = "GET";
  m.url = url;
  m.timeoutS = FWU_FETCH_S;
  m.sink = sink;
  m.sinkArg = _job;
  _job->step = which;
  HttpDriver::Sent s = request.send(m, nullptr, 0);
  // a failed seal still answers, step() takes it
  if (s == HttpDriver::SENT || s == HttpDriver::NOT_SEALED) {
    Registry::dueIn(this, FWU_POLL_MS);
    return true;
  }
  fail(s == HttpDriver::NO_MEMORY ? F_MEM : F_NET, s == HttpDriver::BAD_URL ? (PGM_P)EGHttpClient::urlWhy(url) : nullptr);
  return false;
}

// The verifier takes its heap here, no heap = no check
bool FwUpdater::begin_sig(uint8_t which) {
  Job& j = *_job;
  bool key = which == S_KSIG;
  const uint8_t* pub = key ? rootPub() : keyPub(j.kept, j.chan);
  const char* msg = key ? j.key : j.text;
  if (!pub || !j.slh.begin(pub, key ? CTX_KEY : CTX_MAN, CTX_LEN, (const uint8_t*)msg, key ? j.cn : j.n, SlhVerify::SIG_LEN)) {
    fail(F_MEM, PSTR("verifier"));
    return false;
  }
  return get(which, key ? "key" : j.env, true);
}

// A reply that came, one step of the check
void FwUpdater::step() {
  Job& j = *_job;
  int code;
  size_t got;
  uint8_t none;
  if (!request.take(&code, &none, 0, &got)) {
    Registry::dueIn(this, j.moved ? 0 : FWU_POLL_MS);
    j.moved = false;
    return;
  }
  if (j.over) {
    fail(F_SIZE);
  } else if (code == 404 && j.step == S_MAN) {
    Log::console(PSTR("fw: no manifest for " BUILD_ENV));
    done(NO_MANIFEST);
  } else if (code != 200) {
    HttpDriver::logError("fw", code);
    _why = F_NET;
    done(FAILED);
  } else if (j.step == S_MAN) {
    got_man();
  } else if (j.step == S_KEY) {
    got_key();
  } else {
    got_sig();
  }
}

// The text is whole. Which key does it say it was signed with
void FwUpdater::got_man() {
  Job& j = *_job;
  if (!peekKid(j.text, j.n, &j.kid)) {
    fail(F_RULES, PSTR("no key serial"));
    return;
  }
  KeyAct a = keyFor(j.kept, j.kid, j.chan);
  if (a == KEY_REFUSE) {
    fail(F_KEY, PSTR("serial below the kept one"));
  } else if (a == KEY_USE) {
    (void)begin_sig(S_SIG);
  } else if (!rootSet()) {
    fail(F_ROOT);
  } else {
    (void)get(S_KEY, "key", false);
  }
}

// The certificate text is in. Its signature is next
void FwUpdater::got_key() {
  Job& j = *_job;
  Err e = peekCert(j.key, j.cn, &j.cert);
  if (e != E_OK) {
    fail(F_KEY, fwu::why(e));
  } else if (certAction(j.cert, j.kept, j.chan) != CERT_VERIFY) {
    fail(F_KEY, PSTR("not for this board"));
  } else {
    (void)begin_sig(S_KSIG);
  }
}

void FwUpdater::got_sig() {
  Job& j = *_job;
  if (!j.slh.final()) {   // all of the signature, and a good one
    fail(F_SIG, j.step == S_KSIG ? PSTR("key certificate") : PSTR("manifest"));
  } else if (j.step == S_KSIG) {
    got_cert_sig();
  } else {
    got_man_sig();
  }
}

// The root signed the certificate: keep the key, then the manifest's signature
void FwUpdater::got_cert_sig() {
  Job& j = *_job;
  if (!adoptCert(j.kept, j.cert, j.chan) || !keptSave(j.kept)) {
    fail(F_SAVE, PSTR("key"));
  } else if (keyFor(j.kept, j.kid, j.chan) != KEY_USE) {
    fail(F_KEY, PSTR("serial is not the manifest's"));
  } else {
    (void)begin_sig(S_SIG);
  }
}

// The key signed the manifest: now its fields can be read
void FwUpdater::got_man_sig() {
  Job& j = *_job;
  Err e = parseManifest(j.text, j.n, j.env, j.chan, keyKid(j.kept, j.chan), &j.man);
  if (e == E_OK) e = accept(j.man, j.kept, (uint32_t)Clock::BUILT_EPOCH);
  if (e == E_OLD) {
    Log::console(PSTR("fw: manifest is older than this build"));
    done(OLDER);
    return;
  }
  if (e != E_OK) {
    fail(F_RULES, fwu::why(e));
    return;
  }
  (void)keepSeq(j.kept, j.man);
  if (!keptSave(j.kept)) {
    fail(F_SAVE, PSTR("seq"));
    return;
  }
  if (j.chan == _chan) {   // not if the pref moved it meanwhile
    _man = j.man;
    _has = true;
    _okS = (uint32_t)Uptime::seconds();
  }
  done(OK);
}

FwUpdater::Offer FwUpdater::offer(uint32_t* opensAt) const {
  char own[sizeof(OWN_VER)];
  pgm(own, sizeof(own), OWN_VER);
  if (!_has || _man.state != LIVE) return OFFER_NONE;
  Cmp c = cmpOwn(_man.ver, own);
  if (c != NEWER && c != UNKNOWN) return OFFER_NONE;
  if (!Clock::synced) return OFFER_NO_CLOCK;
  uint32_t now = Clock::epoch();
  if (slotOpen(_man, now)) return OFFER_NOW;
  *opensAt = _man.pub + slot(_man);
  return OFFER_LATER;
}

static void hCheck(EGHttpRequest&, EGHttpResponse& res, void*) {
  fwupdater.checkNow();
  res.redirect(F("/update"));
}

void FwUpdater::registerRoutes(EGHttpServer& http) {
  (void)http.on(F("/fwcheck"), EGHttpRequest::POST, hCheck, nullptr);
}

#endif
