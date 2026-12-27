/*
  FwUpdate - Signed firmware update: the manifest and key certificate text, the trust rules, the kept state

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

#ifndef CORIUM_FWUPDATE_H
#define CORIUM_FWUPDATE_H

#include <stddef.h>
#include <stdint.h>
#include <pgmspace.h>
#include "App/AppConfig.h"

#if CORIUM_FW_UPDATE

#include "Corium/Util/Attr.h"

// every number here is a switch, -D to set
#ifndef FWU_HOST
#define FWU_HOST "fw.espgeiger.com"   // plain http, the signatures carry the trust
#endif
#ifndef FWU_CHECK_H
#define FWU_CHECK_H 12   // hours between checks
#endif
#ifndef FWU_MANIFEST_MAX
#define FWU_MANIFEST_MAX 768   // bytes of /m/<env>
#endif
#ifndef FWU_CERT_MAX
#define FWU_CERT_MAX 256   // bytes of /m/key
#endif
#ifndef FWU_DAYS_MAX
#define FWU_DAYS_MAX 60   // phase window
#endif
// whole image download. Biggest 8266 image ~1 MB, 900 s = 1.2 KB/s floor
#ifndef FWU_DL_S
#define FWU_DL_S 900
#endif
#ifndef FWU_FETCH_S
#define FWU_FETCH_S 20   // quiet seconds in a check's fetch, whole fetch gets twice
#endif
#ifndef FWU_FIRST_MIN
#define FWU_FIRST_MIN 30   // first check at this board's own minute in this span after boot
#endif
#ifndef FWU_POLL_MS
#define FWU_POLL_MS 20   // fetch reply read from the loop this often
#endif
#ifndef FWU_STALL_MS
#define FWU_STALL_MS 100   // a loop over this is a stall, one verify unit is up to 44 ms on the 8266
#endif
#ifndef FWU_FIRST_SAFE_MIN
#define FWU_FIRST_SAFE_MIN 3   // safe mode or after a crash, recall can't wait half an hour
#endif
#ifndef FWU_PASS_B
#define FWU_PASS_B 1024   // image bytes per loop pass
#endif
#ifndef FWU_AUTO_TICK_S
#define FWU_AUTO_TICK_S 600   // auto install looks again this often while it waits
#endif
#ifndef FWU_AUTO_SEC
#define FWU_AUTO_SEC 50       // starts 1 to this many s into its minute
#endif
#ifndef FWU_RELEASE_URL
#define FWU_RELEASE_URL "https://github.com/steadramon/ESPGeiger/releases/tag/v"   // then the version
#endif
#ifndef FWU_AUTO_DEFAULT
#define FWU_AUTO_DEFAULT 1   // 1 = auto on for a new install, 0 = off. Pref default stays off, rc excepted
#endif
#ifndef FWU_AUTO_RC
#define FWU_AUTO_RC 1   // 1 = an rc build's pref default is on, 0 = off like a release
#endif
// StationsAPI can ask for a check, the signed manifest still says what happens
#ifndef FWU_PROMPT
#define FWU_PROMPT 1   // 0 = it is ignored
#endif
#ifndef FWP_JITTER_S
#define FWP_JITTER_S 900   // the check comes 0 to this long after the ask
#endif
#ifndef FWP_MIN_GAP_S
#define FWP_MIN_GAP_S 3600   // asks closer than this to the last one are ignored
#endif
#ifndef FWU_AUTO_START
#define FWU_AUTO_START 2   // local hour, window opens
#endif
#ifndef FWU_AUTO_END
#define FWU_AUTO_END 5   // local hour, window closes
#endif
#ifndef FWU_RECALL_IN_WINDOW
#define FWU_RECALL_IN_WINDOW 1   // 0 = a recall goes at once
#endif
// higher key serial restarts seq, a stolen key can't park it at the top. Per key slot
#ifndef FWU_SEQ_RESET_ON_KID
#define FWU_SEQ_RESET_ON_KID 1
#endif
#ifndef FWU_SEQ_AHEAD_D
#define FWU_SEQ_AHEAD_D 2   // days seq may be ahead of the clock
#endif
// rc build follows preview, alpha build alpha. 0 = pref only
#ifndef FWU_CHAN_RC_PREVIEW
#define FWU_CHAN_RC_PREVIEW 1
#endif
#ifndef FWU_CHAN_ALPHA_BUILD
#define FWU_CHAN_ALPHA_BUILD 1
#endif
// Where each channel's manifests are, <path><env> and <path><env>.sig
#ifndef FWU_PATH_STABLE
#define FWU_PATH_STABLE "/m/"
#endif
#ifndef FWU_PATH_PREVIEW
#define FWU_PATH_PREVIEW "/m/p/"
#endif
#ifndef FWU_PATH_ALPHA
#define FWU_PATH_ALPHA "/m/a/"
#endif
#ifndef FWU_PATH_BIN
#define FWU_PATH_BIN "/b/"   // <sha in hex>.bin, every channel
#endif
static_assert(sizeof(FWU_PATH_STABLE) <= 8 && sizeof(FWU_PATH_PREVIEW) <= 8 && sizeof(FWU_PATH_ALPHA) <= 8 && sizeof(FWU_PATH_BIN) <= 8, "a path fits FwUpdater's buffer");
// root public key, 32 bytes. Test build names its own header, pio splits -D on commas
#ifdef FWU_ROOT_PUB_FILE
#include FWU_ROOT_PUB_FILE
#endif
#ifndef FWU_ROOT_PUB
#define FWU_ROOT_PUB \
  {0x3d, 0x57, 0x75, 0x2e, 0x84, 0xc2, 0xed, 0x2a, 0x42, 0x44, 0xad, 0xca, 0xd0, 0x29, 0x9b, 0x4a, \
   0x17, 0xd7, 0xf0, 0xe8, 0xbf, 0xda, 0x09, 0xd7, 0x74, 0x21, 0x76, 0x9a, 0xc8, 0xb0, 0x8a, 0x76}
#endif

namespace corium {
namespace fwu {

static const uint8_t HASH_LEN = 32;
static const uint8_t PUB_LEN = 32;
static const uint8_t VER_DIGITS = 4;   // a part of a version
static const uint8_t VER_MAX = 3 * VER_DIGITS + 2 + 3 + VER_DIGITS;   // 9999.9999.9999-rc9999
static const uint8_t KEY_MAX = 16;   // a key name
static const uint8_t VAL_MAX = 255;

// FIPS 205 contexts, in ram: the verifier reads them
extern const uint8_t CTX_MAN[];   // "EGFW-MAN1"
extern const uint8_t CTX_KEY[];   // "EGFW-KEY1"
static const uint8_t CTX_LEN = 9;

enum Err : uint8_t {
  E_OK,
  E_SIZE,    // empty or over the cap
  E_NUL,
  E_LINE,    // CR, a control or high byte, a blank or half line, a bad key, no last LF
  E_DUP,
  E_MISSING,
  E_NUM,     // not strictly decimal, or out of range
  E_HEX,
  E_FWM,     // a format this build doesn't know
  E_ENV,
  E_CHAN,    // the manifest is for another channel
  E_KID,
  E_SCOPE,   // a key scope this build doesn't know, or not the channel's
  E_VER,
  E_STATE,
  E_PREV,    // prev, prevsize, prevsha come together, prev is older than ver
  E_SEQ,     // seq below the kept one
  E_OLD,     // seq below this build's day
  E_AHEAD    // seq past the clock
};

enum State : uint8_t { LIVE, PAUSE, PULL, RECALL };
enum Chan : uint8_t { CH_STABLE, CH_PREVIEW, CH_ALPHA };   // place in the names, pref value is the name
enum Scope : uint8_t { SCOPE_NONE, SCOPE_ALPHA };   // what a key may sign

struct Manifest {
  uint32_t seq;
  uint32_t pub;
  uint32_t size;
  uint32_t kid;
  uint32_t prevSize;
  uint16_t days;
  uint8_t state;   // PULL and RECALL with no prev are PAUSE
  uint8_t chan;    // the board's own, it was checked
  bool hasPrev;
  char ver[VER_MAX + 1];
  char prev[VER_MAX + 1];
  uint8_t sha[HASH_LEN];
  uint8_t prevSha[HASH_LEN];
};

struct Cert {
  uint32_t kid;
  uint8_t kpub[PUB_LEN];
  uint8_t scope;
};

// kept over restarts, all zero = nothing yet
// two key slots: server (stable, preview) and alpha, each own serial and seq
struct Kept {
  static const uint8_t HAS_KEY = 1;
  static const uint8_t HAS_TRIED = 2;
  static const uint8_t HAS_FAILED = 4;
  static const uint8_t HAS_AKEY = 8;
  uint32_t seq;
  uint32_t kid;
  uint32_t aseq;
  uint32_t akid;
  uint8_t kpub[PUB_LEN];
  uint8_t akpub[PUB_LEN];
  uint8_t tried[HASH_LEN];    // the install that is on trial
  uint8_t failed[HASH_LEN];   // the last one that failed its trial
  uint32_t fseq;              // the seq it failed at, a higher manifest forgives it
  uint8_t has;
};

// MAJOR.MINOR.PATCH, then nothing, -rcN or -aN
enum Kind : uint8_t { V_ALPHA, V_RC, V_FINAL };   // the order of the tails
struct Ver {
  uint16_t a, b, c;
  uint16_t n;     // the N of the tail
  uint8_t kind;
};

enum Cmp : uint8_t { OLDER, SAME, NEWER, UNKNOWN };   // UNKNOWN = own version isn't a number
enum KeyAct : uint8_t { KEY_USE, KEY_FETCH, KEY_REFUSE };
enum CertAct : uint8_t { CERT_REFUSE, CERT_SAME, CERT_VERIFY };
enum Load : uint8_t { LOAD_OK, LOAD_NONE, LOAD_BAD };   // BAD = damaged, Kept is empty

PGM_P why(Err e);
PGM_P chanName(Chan c);   // stable, preview, alpha
PGM_P chanPath(Chan c);

// channel followed: pref name ("" = by build), else own version. Unknown = stable
Chan chanFor(const char* pref, const char* ownVer);

// before verify, only picks the key
CORIUM_NODISCARD bool peekKid(const char* t, size_t n, uint32_t* kid);
CORIUM_NODISCARD Err peekCert(const char* t, size_t n, Cert* out);   // untrusted until the root's signature is good

// after a good verify of these bytes. usedKid = serial of the verifying key
CORIUM_NODISCARD Err parseManifest(const char* t, size_t n, const char* env, Chan chan, uint32_t usedKid, Manifest* out);

CORIUM_NODISCARD bool parseVer(const char* s, Ver* v);
int cmpVer(const Ver& a, const Ver& b);   // 0.15.1-a2 < 0.15.1-rc1 < 0.15.1
Cmp cmpOwn(const char* ver, const char* own);

CORIUM_NODISCARD Err accept(const Manifest& m, const Kept& k, uint32_t builtEpoch, uint32_t now);   // seq vs kept, build and clock (0 = none)
bool keepSeq(Kept& k, const Manifest& m);   // true = changed. A seq past the failed one's forgets it

// key a channel's manifests need, alpha has its own slot
uint32_t keyKid(const Kept& k, Chan c);          // 0 = none
const uint8_t* keyPub(const Kept& k, Chan c);    // nullptr = none
KeyAct keyFor(const Kept& k, uint32_t kid, Chan c);
CertAct certAction(const Cert& c, const Kept& k, Chan chan);   // REFUSE when scope isn't the channel's
bool adoptCert(Kept& k, const Cert& c, Chan chan);   // after root's signature, true = changed
bool rootSet();   // FWU_ROOT_PUB is not the zero placeholder
const uint8_t* rootPub();

uint32_t slot(const Manifest& m);   // seconds after pub, this board's own
bool slotOpen(const Manifest& m, uint32_t now);

void setTried(Kept& k, const uint8_t* sha);
void clearTried(Kept& k);
bool failTried(Kept& k);   // tried -> failed, false = none tried
void clearFailed(Kept& k);
bool isFailed(const Kept& k, const uint8_t* sha);

// what a manifest asks of own: newer, or back off the version it says
enum Plan : uint8_t { PLAN_NONE, PLAN_NEW, PLAN_PULL, PLAN_RECALL };
// Who starts an install
enum How : uint8_t { HOW_CLICK, HOW_ANYWAY, HOW_AUTO, HOW_RECALL };   // ANYWAY ignores the slot
// Why not. The first ones are may()'s
enum Refuse : uint8_t {
  REF_OK, REF_NOTHING, REF_SAFE, REF_CLOCK, REF_LATER, REF_FAILED, REF_UNKNOWN,
  REF_BUSY, REF_CHECK, REF_TRIAL, REF_COPY, REF_OTA,   // install or check runs, trial, last-good copy, other update
  REF_RECHECK, REF_CHANGED, REF_SAVE, REF_MEM, REF_NET, REF_DL, REF_LEN, REF_SHA, REF_WRITE,
  REF_HAVE   // auto and recall: the image this board runs
};
struct Target {
  const uint8_t* sha;
  uint32_t size;
};

Plan planFor(const Manifest& m, const char* own);
Target target(const Manifest& m, Plan p);   // the image: the new one, or prev
// may() input: now = epoch, 0 = no clock. failed = target sha failed its trial here
// known = own version is a number, have = target is the image running
struct Ctx {
  bool safe;
  bool failed;
  bool known;
  uint32_t now;
  bool have;
};
Refuse may(const Manifest& m, Plan p, How how, const Ctx& c);
PGM_P refWord(Refuse r);

// auto install window, local seconds. Hours wrap midnight, start == end = closed
uint32_t winSpan(uint8_t start, uint8_t end);   // minutes
uint32_t winId(uint32_t local, uint8_t start);   // the local day its window began
static const uint32_t WIN_NEVER = 0xFFFFFFFF;
// seconds until minute `at` (0 to winSpan - 1) in the window, 0 = now. done = tried this window
uint32_t winWait(uint32_t local, uint8_t start, uint8_t end, uint32_t at, bool done);

Load keptLoad(Kept* k);
CORIUM_NODISCARD bool keptSave(const Kept& k);   // writes only when it differs from the file
// The image confirmed here and the build it is, fp = DeviceInfo::fwFingerprint()
CORIUM_NODISCARD bool haveSave(const uint8_t* sha, uint32_t fp);
bool isHave(const uint8_t* sha, uint32_t fp);

}  // namespace fwu
}  // namespace corium

#endif
#endif
