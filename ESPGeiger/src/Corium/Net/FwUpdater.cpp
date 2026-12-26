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
#include "Corium/Net/WifiStable.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/Clock.h"
#include "Corium/System/BootGuard.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/SilentUpdate.h"
#include "Corium/System/Spread.h"
#include "Corium/System/UpdateTrial.h"
#include "Corium/System/Uptime.h"
#include "Corium/Util/Sha256.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/SlhVerify.h"
#include "Corium/Util/Words.h"
#include "Corium/WebPortal/UpdateWriter.h"

corium::FwUpdater fwupdater;
CORIUM_REGISTER_MODULE(fwupdater)

using namespace corium;
using namespace corium::fwu;

CORIUM_PSTR(K_CHAN, "chan");
CORIUM_PSTR(K_HOST, "host");
CORIUM_PSTR(K_AUTO, "auto");
CORIUM_PSTR(K_START, "start");
CORIUM_PSTR(K_END, "end");
CORIUM_PSTR(K_TRIAL, "trial");
CORIUM_PSTR(FW_L_AUTO, "Install updates automatically");
CORIUM_PSTR(FW_H_AUTO, "Only between the hours set below. Off: it checks only when the Update page opens.");
CORIUM_PSTR(FW_L_START, "Install window opens (hour)");
CORIUM_PSTR(FW_L_END, "Install window closes (hour)");
CORIUM_PSTR(FW_P_CHAN, "[a-z]+");
CORIUM_PSTR(FW_P_HOST, "[A-Za-z0-9._:\\-]+");

static constexpr bool is_rc(const char* v) {
  return *v && ((v[0] == '-' && v[1] == 'r' && v[2] == 'c') || is_rc(v + 1));
}
static constexpr bool AUTO_ON = FWU_AUTO_RC && is_rc(RELEASE_VERSION);

static const Pref FW_PREF_ITEMS[] PROGMEM = {
  {K_CHAN,  nullptr,    nullptr,   "",                    FW_P_CHAN, 0, 0,  7,                   P_STRING, P_HIDDEN | P_LOCAL},
  {K_HOST,  nullptr,    nullptr,   "",                    FW_P_HOST, 0, 0,  CORIUM_HOST_MAX + 6, P_STRING, P_HIDDEN | P_LOCAL},
  {K_AUTO,  FW_L_AUTO,  FW_H_AUTO, AUTO_ON ? "1" : "0",   nullptr,   0, 0,  0,                   P_BOOL,   0},
  {K_START, FW_L_START, nullptr,   STR(FWU_AUTO_START),   nullptr,   0, 23, 0,                   P_UINT,   0},
  {K_END,   FW_L_END,   nullptr,   STR(FWU_AUTO_END),     nullptr,   0, 23, 0,                   P_UINT,   0},
  {K_TRIAL, nullptr,    nullptr,   STR(CORIUM_TRIAL_MIN), nullptr,   2, 60, 0,                   P_UINT,   P_HIDDEN},   // minutes a new image runs before it's kept
};

static const PrefGroup FW_PREF_GROUP PROGMEM = {
  "fw", "Firmware update", 1,
  FW_PREF_ITEMS,
  sizeof(FW_PREF_ITEMS) / sizeof(FW_PREF_ITEMS[0]),
};

const PrefGroup* FwUpdater::prefsGroup() { return &FW_PREF_GROUP; }

static const char OWN_VER[] PROGMEM = RELEASE_VERSION;
static const char ENV_NAME[] PROGMEM = BUILD_ENV;
static const char BIN_PATH[] PROGMEM = FWU_PATH_BIN;

// What a fetch is for. The sink and the handlers read it
enum Step : uint8_t { S_MAN, S_KEY, S_KSIG, S_SIG };

// One check, it lives from the first fetch to the verdict
struct FwUpdater::Job {   // small fields first, byte load reach 255
  HttpDriver* drv;
  Chan chan;
  uint8_t step;
  bool over;      // a reply came past its buffer
  bool moved;     // the sink took bytes since the last look
  How how;        // an install's, and its image as it was asked for
  uint8_t tsha[HASH_LEN];
  uint32_t kid;   // of the manifest
  uint16_t n;     // manifest bytes
  uint16_t cn;    // certificate bytes
  char env[sizeof(BUILD_ENV)];
  Kept kept;
  Manifest man;
  Cert cert;
  SlhVerify slh;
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

// One download, it lives from the first request to the verdict
struct FwUpdater::Dl {   // new Dl() starts every member at zero
  HttpDriver* drv;
  PGM_P wwhy;       // the writer's reason
  uint32_t size;
  uint32_t got;
  uint16_t pass;    // bytes this loop pass may still take
  uint8_t want[HASH_LEN];
  Refuse why;       // the sink's reason to stop, REF_OK = none
  bool begun;       // the writer is open
  Sha256Class sha;
};

static_assert(REF_OK == 0, "Dl starts at zero, Dl::why = REF_OK");

// The status and the length are in by now: the writer opens on the first byte
static bool dl_open(FwUpdater::Dl* d) {
  int32_t len = d->drv->length();
  if (len < 0 || (uint32_t)len != d->size) {
    d->why = REF_LEN;
    return false;
  }
  d->wwhy = UpdateWriter::begin(d->size);
  if (d->wwhy) {
    d->why = REF_WRITE;
    return false;
  }
  d->begun = true;
  return true;
}

// The image goes through the sha and the writer, a pass takes FWU_PASS_B of it
static int dl_sink(void* arg, const uint8_t* b, size_t n) {
  FwUpdater::Dl* d = (FwUpdater::Dl*)arg;
  if (d->drv->status() != 200) return (int)n;
  if (!d->begun && !dl_open(d)) return -1;
  if (n > d->pass) n = d->pass;
  d->sha.write(b, n);
  if (!UpdateWriter::put(b, n)) {
    d->wwhy = UpdateWriter::why();
    d->why = REF_WRITE;
    return -1;
  }
  d->got += n;
  d->pass -= n;
  return (int)n;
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

static Chan pick() {
  char own[sizeof(OWN_VER)];
  flashToRam(OWN_VER, own, sizeof(own));
  return chanFor(Prefs::getString("fw", K_CHAN), own);
}

void FwUpdater::onPrefsLoaded() {
#if FWU_AUTO_DEFAULT
  // no file at all is a new install, an updated board has files and keeps its off
  // "0" first: an rc's default is already on, and only a change is saved
  if (Prefs::blank() && Prefs::put("fw", K_AUTO, "0") && Prefs::put("fw", K_AUTO, "1")) (void)Prefs::commit(false);
#endif
  Chan c = pick();
  if (c != _chan) {
    _chan = c;
    _has = false;   // that was another channel's
    _result = NEVER;
  }
  if (_began) Registry::post(this);   // the auto install looks again
}

// trial image lived, nothing more to tell. Not while an install runs
// kept = confirmed, so it is the running one
static void tried_clear(bool kept) {
  if (fwupdater.installing() || fwupdater.sent()) return;
  Kept k;
  if (keptLoad(&k) != LOAD_OK) return;
  if (kept && (k.has & Kept::HAS_TRIED) && !haveSave(k.tried, DeviceInfo::fwFingerprint())) Log::console(PSTR("fw: have not saved"));
  clearTried(k);
  if (!keptSave(k)) Log::console(PSTR("fw: tried not cleared"));
}

static void confirmed() { tried_clear(true); }

// The image is right and goes in next: it is on trial from here
static bool tried_set(const uint8_t* sha) {
  Kept k;
  (void)keptLoad(&k);
  setTried(k, sha);
  return keptSave(k);
}

// An install that is kept and not on trial now failed, whatever undid it
// rolled back only when the chip says so
static void tried_failed() {
  Kept k;
  if (keptLoad(&k) != LOAD_OK || !failTried(k)) return;
  Log::console(UpdateTrial::rolledFrom() ? PSTR("fw: the install was rolled back") : PSTR("fw: the last install did not stick"));
  if (!keptSave(k)) Log::console(PSTR("fw: failed not saved"));
}

// with or without WiFi. Failed mark first, then confirm clears tried
void FwUpdater::preWifi() {
  if (!UpdateTrial::armed()) tried_failed();
  UpdateTrial::onConfirmed(confirmed);
}

void FwUpdater::begin() {
  if (_began) return;
  _began = true;
  _first = fastMillis() + spread(PSTR("fw"), (BootGuard::safeMode() || BootGuard::crashed() ? FWU_FIRST_SAFE_MIN : FWU_FIRST_MIN) * 60) * 1000UL;
  Registry::every(this, FWU_CHECK_H * 3600000UL);
  Registry::dueAt(this, _first);
}

void FwUpdater::checkNow() {
  if (_job || _dl) return;
  _want = true;
  Registry::post(this);
}

// auto install or safe mode (recall): checks itself, else the page asks
static bool timed() { return Prefs::getBool("fw", K_AUTO) || BootGuard::safeMode(); }

void FwUpdater::pageOpened() {
  if (timed() || !Wifi::stableFor(WIFI_SETTLE_MS)) return;
  if (!_ran || (uint32_t)(fastMillis() - _lastMs) >= FWU_CHECK_H * 3600000UL) checkNow();
}

#if FWU_PROMPT
// Only asks for a check, the manifest decides
void FwUpdater::prompt() {
  if (fwupdater._job || fwupdater._dl || !timed()) return;   // a fetch runs, the next prompt will do
  uint32_t up = (uint32_t)Uptime::seconds();
  if (fwupdater._askS && up - fwupdater._askS < FWP_MIN_GAP_S) return;
  fwupdater._askS = up;
  uint32_t at = fastMillis() + scatter(FWP_JITTER_S + 1) * 1000UL;
  fwupdater._ask = at ? at : 1;
  Registry::dueAt(&fwupdater, at);
}
#endif

// runs on period, post, while a fetch runs, when auto is due
// only period, post and a prompt's time start a check
void FwUpdater::loop(unsigned long now) {
#if FWU_PROMPT
  if (_ask && reached(now, _ask)) {
    _ask = 0;
    if (!_job && !_dl && !otaInProgress) _want = true;   // busy, the next prompt will do
  }
#endif
  if (_dl) {
    load();
    return;
  }
  if (_job) {
    step();
    return;
  }
  if (otaInProgress) return;   // somebody else's update
  if (_want) {
    start(now);
  } else if (!timed()) {
    autoStep();   // a recall the page found
  } else if (!_ran) {
    // auto can be ticked weeks in
    if (reachedMax(now, _first, FWU_FIRST_MIN * 60000UL)) start(now);
    else Registry::dueAt(this, _first);   // a post came before the board's minute
  } else if ((uint32_t)(now - _lastMs) >= FWU_CHECK_H * 3600000UL) {
    start(now);
  } else {
    autoStep();
  }
}

// The update host if one is set, else the public one. Alpha never uses the public one
const char* FwUpdater::host() {
  const char* set = Prefs::getString("fw", K_HOST);
  if (set[0]) return set;
  return _chan == CH_ALPHA ? nullptr : FWU_HOST;
}

void FwUpdater::dropJob() {
  delete _job;
  _job = nullptr;
}

void FwUpdater::done(Result r) {
  dropJob();
  _result = r;
  if (r == NO_MANIFEST || r == OLDER) {
    _has = false;
    _okS = (uint32_t)Uptime::seconds();
  }
  if (_inst) endInst(REF_RECHECK);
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
  flashToRam(ENV_NAME, _job->env, sizeof(_job->env));
  if (keptLoad(&_job->kept) == LOAD_BAD) Log::console(PSTR("fw: kept state damaged, starting empty"));
  (void)get(S_MAN, _job->env, false);
}

// A GET of http://<host><path><name><ext>, m has the sink and the times
HttpDriver::Sent FwUpdater::open(PGM_P path, const char* name, const char* ext, HttpMeta& m, PGM_P* why) {
  char p[8];
  char url[7 + CORIUM_HOST_MAX + 6 + sizeof(p) + 2 * HASH_LEN + 5];
  static_assert(sizeof(BUILD_ENV) <= 2 * HASH_LEN + 1, "a manifest name fits the url");
  flashToRam(path, p, sizeof(p));
  *why = nullptr;
  int n = snprintf_P(url, sizeof(url), PSTR("http://%s%s%s%s"), host(), p, name, ext);
  if (n < 0 || (size_t)n >= sizeof(url)) {
    *why = PSTR("URL too long");
    return HttpDriver::BAD_URL;
  }
  m.method = "GET";
  m.url = url;
  HttpDriver::Sent s = request.send(m, nullptr, 0);
  if (s == HttpDriver::BAD_URL) *why = (PGM_P)EGHttpClient::urlWhy(url);
  return s;
}

// one fetch of <path><name>, .sig after it for a signature. false = failed, job gone
bool FwUpdater::get(uint8_t which, const char* name, bool sig) {
  bool key = which == S_KEY || which == S_KSIG;
  PGM_P why;
  HttpMeta m;
  m.timeoutS = FWU_FETCH_S;
  m.sink = sink;
  m.sinkArg = _job;
  _job->step = which;
  // preview has the server's key too
  HttpDriver::Sent s = open(chanPath(key && _job->chan == CH_PREVIEW ? CH_STABLE : _job->chan), name, sig ? ".sig" : "", m, &why);
  // a failed seal still answers, step() takes it
  if (s == HttpDriver::SENT || s == HttpDriver::NOT_SEALED) {
    Registry::dueIn(this, FWU_POLL_MS);
    return true;
  }
  fail(s == HttpDriver::NO_MEMORY ? F_MEM : F_NET, why);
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
  if (e == E_OK) e = accept(j.man, j.kept, (uint32_t)Clock::BUILT_EPOCH, Clock::synced ? Clock::epoch() : 0);
  if (e == E_OLD) {
    Log::console(PSTR("fw: no update, this build is newer than the release"));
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
  if (_inst) launch();
  else done(OK);
}

FwUpdater::Offer FwUpdater::offer(uint32_t* opensAt) const {
  char own[sizeof(OWN_VER)];
  flashToRam(OWN_VER, own, sizeof(own));
  if (!_has || _man.state != LIVE || BootGuard::safeMode()) return OFFER_NONE;
  Cmp c = cmpOwn(_man.ver, own);
  if (c != NEWER && c != UNKNOWN) return OFFER_NONE;
  if (!Clock::synced) return OFFER_NO_CLOCK;
  uint32_t now = Clock::epoch();
  if (slotOpen(_man, now)) return OFFER_NOW;
  *opensAt = _man.pub + slot(_man);
  return OFFER_LATER;
}


fwu::Plan FwUpdater::plan() const {
  char own[sizeof(OWN_VER)];
  flashToRam(OWN_VER, own, sizeof(own));
  return _has ? planFor(_man, own) : PLAN_NONE;
}

uint8_t FwUpdater::winStart() const { return (uint8_t)Prefs::getUInt("fw", K_START); }
uint8_t FwUpdater::winEnd() const { return (uint8_t)Prefs::getUInt("fw", K_END); }

// minutes into the window
uint32_t FwUpdater::autoAt() const {
  return spread(PSTR("fwi"), winSpan(winStart(), winEnd()));
}

bool FwUpdater::progress(uint32_t* done, uint32_t* total) const {
  if (!_dl) return false;
  *done = _dl->got;
  *total = _dl->size;
  return true;
}

// A trial or another update has the flash
Refuse FwUpdater::busy() const {
  if (UpdateTrial::busy()) return UpdateTrial::armed() ? REF_TRIAL : REF_COPY;
  return otaInProgress ? REF_OTA : REF_OK;
}

Refuse FwUpdater::judge(const Manifest& m, const Kept& k, How how, Target* t) const {
  char own[sizeof(OWN_VER)];
  flashToRam(OWN_VER, own, sizeof(own));
  Plan p = planFor(m, own);
  *t = target(m, p);
  Ctx c = {BootGuard::safeMode(), isFailed(k, t->sha), cmpOwn(m.ver, own) != UNKNOWN, Clock::synced ? Clock::epoch() : 0,
           isHave(t->sha, DeviceInfo::fwFingerprint())};
  return may(m, p, how, c);
}

void FwUpdater::endInst(Refuse r) {
  _inst = false;
  _ref = r;
  if (r != REF_OK) Log::console(PSTR("fw: not installed, %s"), refWord(r));
}

Refuse FwUpdater::install(How how, bool back) {
  Refuse r = _inst || _dl ? REF_BUSY : _job ? REF_CHECK : busy();
  if (r == REF_OK && !_has) r = REF_NOTHING;
  Plan p = plan();
  if (r == REF_OK && p != PLAN_NONE && (p != PLAN_NEW) != back) r = REF_CHANGED;   // the page is out of date
  Kept k;
  Target t;
  if (r == REF_OK) {
    (void)keptLoad(&k);
    r = judge(_man, k, how, &t);
  }
  if (r != REF_OK) {
    if (r != REF_BUSY && r != REF_CHECK) _ref = r;   // an install that runs keeps its own word
    return r;
  }
  SilentUpdate::mark(how == HOW_AUTO || how == HOW_RECALL);
  _inst = true;
  _ref = REF_OK;
  start(fastMillis());
  if (_job) {   // the check that fetches the manifest again
    memcpy(_job->tsha, t.sha, HASH_LEN);
    _job->how = how;
  }
  return _ref;   // a start that failed at once has said why
}

// manifest fresh, same image, still allowed. Then download
void FwUpdater::launch() {
  Job& j = *_job;
  _result = OK;
  Target t;
  Refuse r = judge(j.man, j.kept, j.how, &t);
  if (r == REF_OK && memcmp(t.sha, j.tsha, HASH_LEN) != 0) r = REF_CHANGED;
  if (r == REF_OK) r = busy();
  if (r == REF_OK) {
    _dl = new (std::nothrow) Dl();
    if (!_dl) r = REF_MEM;
  }
  if (r != REF_OK) {
    dropJob();
    endInst(r);
    return;
  }
  _dl->drv = &request;   // the rest starts at zero
  _dl->size = t.size;
  memcpy(_dl->want, t.sha, HASH_LEN);
  _dl->sha.init();
  char name[2 * HASH_LEN + 1];
  for (uint8_t i = 0; i < HASH_LEN; i++) {
    name[2 * i] = "0123456789abcdef"[t.sha[i] >> 4];
    name[2 * i + 1] = "0123456789abcdef"[t.sha[i] & 15];
  }
  name[2 * HASH_LEN] = '\0';
  dropJob();   // its 1.4 KB first, the client and the writer need heap
  _inst = false;
  PGM_P why;
  HttpMeta m;
  m.timeoutS = FWU_FETCH_S;
  m.deadlineS = FWU_DL_S;
  m.sink = dl_sink;
  m.sinkArg = _dl;
  HttpDriver::Sent s = open(BIN_PATH, name, ".bin", m, &why);
  Log::console(PSTR("fw: installing %u bytes"), (unsigned)t.size);
  if (s == HttpDriver::SENT || s == HttpDriver::NOT_SEALED) {
    Registry::dueIn(this, FWU_POLL_MS);
    return;
  }
  _dl->wwhy = why;
  loadFail(s == HttpDriver::NO_MEMORY ? REF_MEM : REF_NET);
}

// The download is running: a reply comes in passes
void FwUpdater::load() {
  Dl& d = *_dl;
  d.pass = FWU_PASS_B;
  int code;
  size_t got;
  uint8_t none;
  if (!request.take(&code, &none, 0, &got)) {
    Registry::dueIn(this, FWU_POLL_MS);   // writer open: registry runs this every pass
    return;
  }
  Refuse r = d.why;
  if (r == REF_OK && code != 200) r = code == HTTPCODE_TIMEOUT ? REF_DL : REF_NET;
  if (r == REF_OK && !d.begun) r = REF_LEN;   // 200 and no body
  if (r == REF_OK && memcmp(d.sha.result(), d.want, HASH_LEN) != 0) r = REF_SHA;
  if (r == REF_OK && !tried_set(d.want)) r = REF_SAVE;
  if (r == REF_OK && !UpdateWriter::done()) {
    d.begun = false;
    d.wwhy = UpdateWriter::why();
    r = REF_WRITE;
  }
  if (r != REF_OK) {
    loadFail(r);
    return;
  }
  Log::console(PSTR("fw: installed, restarting"));
  delete _dl;
  _dl = nullptr;
  _sent = true;
}

// Nothing commits, and the image is not on trial
void FwUpdater::loadFail(Refuse r) {
  Dl& d = *_dl;
  if (d.begun) UpdateWriter::drop();
  Log::console(PSTR("fw: install failed, %s%s%s"), refWord(r), d.wwhy ? ": " : "", d.wwhy ? d.wwhy : "");
  delete _dl;
  _dl = nullptr;
  _ref = r;
  tried_clear(false);
}

// recall goes in the window, else at once: safe mode, no clock, no hours
bool FwUpdater::recallAtOnce() const {
  return !FWU_RECALL_IN_WINDOW || BootGuard::safeMode() || !Clock::synced || !winSpan(winStart(), winEnd());
}

// seconds to the board's moment in the window, 0 = open. At-once recall goes once
uint32_t FwUpdater::autoWait(How how, uint32_t sha4, uint32_t* id) const {
  *id = 0;
  bool again = _autoSha == sha4;
  if (how != HOW_AUTO && recallAtOnce()) return _autoWin == 0 && again ? WIN_NEVER : 0;
  if (!Clock::synced) return FWU_AUTO_TICK_S;
  uint32_t local = Clock::epoch() + (int32_t)Clock::tzOffsetMin * 60;
  *id = winId(local, winStart());
  return winWait(local, winStart(), winEnd(), autoAt(), *id == _autoWin && again);
}

// Not now, the next tick asks again
static bool ref_later(Refuse r) {
  return r == REF_LATER || r == REF_CLOCK || r == REF_TRIAL || r == REF_COPY || r == REF_OTA;
}

// Once a window an image gets one go. A recall runs with no auto install set
void FwUpdater::autoStep() {
  Plan p = plan();
  bool recall = p == PLAN_RECALL;
  if (!recall && !(p == PLAN_NEW && Prefs::getBool("fw", K_AUTO))) return;
  How how = recall ? HOW_RECALL : HOW_AUTO;
  uint32_t sha4, id;
  memcpy(&sha4, target(_man, p).sha, sizeof(sha4));
  uint32_t wait = autoWait(how, sha4, &id);
  if (wait == WIN_NEVER) return;
  if (wait) {
    // the last wait ends on the board's own second
    uint32_t s = wait <= FWU_AUTO_TICK_S ? wait + 1 + spread(PSTR("fws"), FWU_AUTO_SEC) : FWU_AUTO_TICK_S;
    Registry::dueIn(this, s * 1000UL);
    return;
  }
  Kept k;
  Target t;
  (void)keptLoad(&k);
  Refuse r = judge(_man, k, how, &t);
  if (r == REF_OK) r = busy();
  if (r == REF_OK) {
    _autoWin = id;
    _autoSha = sha4;
    (void)install(how, recall);
  } else if (ref_later(r)) {
    Registry::dueIn(this, FWU_AUTO_TICK_S * 1000UL);
  } else if (r == REF_FAILED || r == REF_HAVE) {
    _ref = r;   // held back for good: the page says why
  }
}

static void to_page(EGHttpResponse& res) { res.redirect(F("/update")); }

static void hCheck(EGHttpRequest&, EGHttpResponse& res, void*) {
  fwupdater.checkNow();
  to_page(res);
}

// the ctx is a How, and 16 for going back
static void hInstall(EGHttpRequest&, EGHttpResponse& res, void* ctx) {
  uintptr_t c = (uintptr_t)ctx;
  (void)fwupdater.install((How)(c & 15), c >= 16);   // the page says what it did
  to_page(res);
}

void FwUpdater::registerRoutes(EGHttpServer& http) {
  (void)http.on(FPSTR(W_FW_CHECK), EGHttpRequest::POST, hCheck, nullptr);
  (void)http.on(FPSTR(W_FW_INSTALL), EGHttpRequest::POST, hInstall, (void*)(uintptr_t)HOW_CLICK);
  (void)http.on(FPSTR(W_FW_ANYWAY), EGHttpRequest::POST, hInstall, (void*)(uintptr_t)HOW_ANYWAY);
  (void)http.on(FPSTR(W_FW_BACK), EGHttpRequest::POST, hInstall, (void*)(uintptr_t)(16 + HOW_CLICK));
}

#endif
