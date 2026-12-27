/*
  WifiRoam.cpp - a lossy AP: judged on the sends the board makes, then it moves to another of the same ssid.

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
#ifndef CORIUM_LINUX   // no radio there

#include "WifiRoam.h"
#include "Wifi.h"
#include "WifiInfo.h"
#include "WifiLink.h"
#include "Corium/Logger/Logger.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/Lifecycle.h"

struct Ap {
  uint8_t bssid[6];
  uint8_t sent;
  uint8_t lost;
  uint16_t secs;
  uint8_t ch;     // where it was seen
  uint8_t dead;   // never joined when pinned, not again
};

static struct {
  Ap tab[ROAM_TABLE];
  Ap* cur;   // on this one, null = none
  Ap* tgt;   // pinned to this one
  uint32_t seen;   // connectedAtMs at the last read
  corium::Stamp warm, last, win, wait, down;   // wait: scanning
  uint8_t n;
  uint8_t moves;
  bool joined;   // up on the pinned one
} r;

// null = not there, and no room if add
static Ap* slot(const uint8_t* b, bool add) {
  for (uint8_t i = 0; i < r.n; i++) {
    if (!memcmp(r.tab[i].bssid, b, 6)) return &r.tab[i];
  }
  if (!add || r.n == ROAM_TABLE) return nullptr;
  memcpy(r.tab[r.n].bssid, b, 6);
  return &r.tab[r.n++];
}

static bool known(const uint8_t* b) {
  for (uint8_t i = 0; i < 6; i++) {
    if (b[i]) return true;
  }
  return false;
}

__attribute__((noinline)) static uint8_t loss(const Ap& a) { return a.sent ? a.lost * 100 / a.sent : 0; }
static bool judged(const Ap& a) { return a.sent >= ROAM_MIN_SENDS && a.secs >= ROAM_MIN_S; }
static bool bad(const Ap& a) { return judged(a) && a.lost * 100 >= ROAM_BAD_PCT * a.sent; }

void corium::Wifi::sendResult(bool ok) {
  Ap* a = r.cur;
  if (!connected || !a || r.warm.fresh(fastMillis(), ROAM_WARMUP_S * 1000UL)) return;
  if (a->sent == 255) {
    a->sent >>= 1;
    a->lost >>= 1;
  }
  a->sent++;
  if (!ok) a->lost++;
}

int corium::Wifi::roamLoss() { return r.cur && r.cur->sent ? loss(*r.cur) : -1; }

// A new join or another AP starts the warm-up
static void see(uint32_t now) {
  uint8_t b[6];
  corium::Wifi::BSSID(b);
  if (!known(b)) return;
  Ap* a = slot(b, true);
  bool up = corium::Wifi::connectedAtMs != r.seen;
  if (a == r.cur && !up) return;
  r.cur = a;
  r.seen = corium::Wifi::connectedAtMs;
  r.warm.mark(now);
}

static void count_secs(uint32_t now) {
  if (!r.cur || r.warm.fresh(now, ROAM_WARMUP_S * 1000UL)) return;
  if (r.cur->secs < 0xFFFF) r.cur->secs++;   // once a second
}

// not mid update, the join test is checked in roam()
static bool quiet() {
  return corium::Wifi::state() == corium::Wifi::ONLINE && !corium::Wifi::ap && !corium::otaInProgress;
}

// not up on it in time, the sdk picks
static void pin_watch(uint32_t now) {
  if (!r.tgt) return;
  if (corium::Wifi::connected && r.cur == r.tgt) {
    r.down.clear();
    r.joined = true;
  } else if (!r.down.at) r.down.mark(now);
  else if (!r.down.fresh(now, ROAM_PIN_WAIT_S * 1000UL)) {
    if (!corium::Wifi::pinBssid(nullptr)) return;   // kept, another wait
    r.tgt->dead = !r.joined;   // a wrong key, or not there
    r.tgt->sent = r.tgt->lost = ROAM_MIN_SENDS;
    r.tgt->secs = ROAM_MIN_S;
    r.tgt = nullptr;
  }
}

// the grade of the AP in use, from the same scan. -1 = it isn't in it
static int cur_grade(int n) {
  for (int i = 0; i < n; i++) {
    uint8_t b[6];
    corium::Wifi::scanBssid(i, b);
    if (!memcmp(b, r.cur->bssid, 6)) return corium::Wifi::scanGrade(i);
  }
  return -1;
}

// same network, strong enough, not weaker than this one (open twin), not never-joined, room to keep
static bool fit(int i, int rssi, int grade, int min, const uint8_t* b, const Ap* a) {
  if (rssi < ROAM_RSSI_MIN || grade < min || !known(b) || !corium::Wifi::scanIs(i, corium::Wifi::ssid)) return false;
  return a ? a != r.cur && !a->dead : r.n < ROAM_TABLE;
}

// null = stay. Unjudged first (strongest), else least lossy by the margin
static Ap* pick(int n) {
  uint8_t to[6], ch = 0;
  int min = cur_grade(n);   // not seen, a hidden network: stay
  const int none = 100 - loss(*r.cur) + ROAM_MARGIN_PCT - 1;
  int best = none;
  for (int i = 0; min >= 0 && i < n; i++) {
    uint8_t b[6];
    corium::Wifi::scanBssid(i, b);
    int rssi = corium::Wifi::scanRssi(i);
    Ap* a = slot(b, false);
    if (!fit(i, rssi, corium::Wifi::scanGrade(i), min, b, a)) continue;
    int key = a && judged(*a) ? 100 - loss(*a) : 1000 + rssi;
    if (key > best) {
      best = key;
      ch = corium::Wifi::scanChannel(i);
      memcpy(to, b, 6);
    }
  }
  Ap* a = best > none ? slot(to, true) : nullptr;
  if (a) a->ch = ch;
  return a;
}

static void move(Ap* to, uint32_t now) {
  if (!corium::Wifi::pinBssid(to->bssid, to->ch)) return;
  corium::Log::console(PSTR("WiFi: Loss %u%%, moving"), (unsigned)loss(*r.cur));
  for (Ap& a : r.tab) {
    a.sent >>= ROAM_AGE_SHIFT;
    a.lost >>= ROAM_AGE_SHIFT;
  }
  if (!r.win.fresh(now, ROAM_CAP_WINDOW_S * 1000UL)) {
    r.moves = 0;
    r.win.mark(now);
  }
  r.moves++;
  r.tgt = to;
  r.joined = false;
  r.down.mark(now);
}

// done or not coming. Running scan never deleted, one past the wait read and dropped
static void read_scan(uint32_t now) {
  if (corium::Wifi::pageScan().fresh(now, corium::Wifi::SCAN_KEEP_MS)) {   // the page took the slot
    r.wait.clear();
    r.last.clear();
    return;
  }
  int n = corium::Wifi::scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  bool late = !r.wait.fresh(now, ROAM_SCAN_WAIT_S * 1000UL);
  r.wait.clear();
  if (!late && n >= 0 && r.cur && quiet()) {
    Ap* to = pick(n);
    if (to) move(to, now);
  }
  if (n != WIFI_SCAN_FAILED) corium::Wifi::scanDelete();   // never left in the slot
}

static void start_scan(uint32_t now) {
  if (!r.cur || !bad(*r.cur) || !quiet()) return;
  if (r.last.fresh(now, ROAM_GAP_S * 1000UL)) return;
  if (r.moves >= ROAM_CAP && r.win.fresh(now, ROAM_CAP_WINDOW_S * 1000UL)) return;
  if (!corium::Prefs::getBool("wifi", corium::K_ROAM)) return;
  int n = corium::Wifi::scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;   // theirs
  if (n >= 0) {
    if (corium::Wifi::pageScan().fresh(now, corium::Wifi::SCAN_KEEP_MS)) return;   // the page's, unread
    corium::Wifi::scanDelete();
  }
  r.last.mark(now);
  corium::Wifi::pageScan().clear();
  if (corium::Wifi::scanSsid(corium::Wifi::ssid)) r.wait.mark(now);
}

void corium::Wifi::roam(uint32_t now) {
  if (testing()) return;
  if (connected) {
    see(now);
    count_secs(now);
  }
  pin_watch(now);
  if (!connected) return;
  if (r.wait.at) read_scan(now);
  else start_scan(now);
}

#endif
