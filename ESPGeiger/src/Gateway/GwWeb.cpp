/*
  GwWeb.cpp - The gateway's pages: the node list, a node, the Keys page and what it posts.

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
#ifdef ESPG_GATEWAY
#include <EGEscape.h>
#include <EGHttpServer.h>
#include <EGHttpStrings.h>
#include <EGJson.h>
#include "Corium/Measure/Measure.h"
#include <stdlib.h>
#include "Corium/Logger/Logger.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/Util/Wipe.h"
#include "Corium/WebPortal/WebPortal.h"

namespace gw {

// ---- small things

// ids of 6 digits and a space fit one form field this many times
static constexpr size_t IDS_PER_PASTE = EGHTTP_ARG_MAX / 7;

static Table& tab(void* user) {
  return *static_cast<Table*>(user);
}

// one line for each, none echoes anything
static const char OT_OK[] PROGMEM = "Done.";
static const char OT_HAVE[] PROGMEM = "There is a master already. Rotate it, or tick the box on Set master.";
static const char OT_NONE[] PROGMEM = "There is no master, or no previous one to clear.";
static const char OT_PREV[] PROGMEM = "Clear previous first.";
static const char OT_SAME[] PROGMEM = "Both strings say the same generation, nothing changed.";
static const char OT_CONFIRM[] PROGMEM = "Tick the box: this orphans every node on the current master.";
static const char OT_STATE[] PROGMEM = "Not now: the block list is missing or unreadable and needs Start a new block list, or it is good and a new one would throw it away.";
static const char OT_WRITE[] PROGMEM = "A file could not be written.";
static const char OT_SAVE[] PROGMEM = "The master could not be saved, nothing changed.";
static const char OT_FULL[] PROGMEM = "No room: the list is full. Remove one, or rotate the master.";
static const char OT_NOROW[] PROGMEM = "No such node.";
static const char OT_PINS[] PROGMEM = "Done, but some pins did not fit the known list and are gone.";
static const char OT_RAND[] PROGMEM = "The random source gave nothing usable. No master was made.";
static const char OT_NOROOM[] PROGMEM = "Not now: there was no memory to read a list. Nothing was changed. Restart the gateway.";
static const char OT_QUEUE[] PROGMEM = "Too many at once, try again.";
static const char OT_MWRITE[] PROGMEM = "Master saved, but the block list could not be written.";
static const char OT_MFULL[] PROGMEM = "Master saved, but there is no room for the ids.";

static const char* const OP_TEXT[] PROGMEM = {
  OT_OK, OT_HAVE, OT_NONE, OT_PREV, OT_SAME, OT_CONFIRM,
  OT_STATE, OT_WRITE, OT_SAVE, OT_FULL, OT_NOROW, OT_PINS,
  OT_RAND, OT_NOROOM, OT_QUEUE, OT_MWRITE, OT_MFULL,
};
static_assert(sizeof(OP_TEXT) / sizeof(OP_TEXT[0]) == OP_MFULL + 1, "a text per op");

static const char* op_text(Op op) {
  if (op > OP_MFULL) op = OP_NOROW;
  return (const char*)pgm_read_ptr(&OP_TEXT[op]);
}

// exactly 6 hex digits, a node's id: no sign, no 0x, no space
static bool parse_id(const char* s, uint32_t* id) {
  if (!s || strlen(s) != 6) return false;
  uint32_t v = 0;
  for (int i = 0; i < 6; i++) {
    int d = hexVal(s[i]);
    if (d < 0) return false;
    v = (v << 4) | (uint32_t)d;
  }
  *id = v;
  return radio::id_ok(v);
}

// ids split by spaces, commas or lines, all of them or none
static bool parse_ids(const char* s, uint32_t* out, size_t cap, size_t* n) {
  *n = 0;
  char tok[7];
  size_t t = 0;
  for (const char* p = s ? s : ""; ; p++) {
    bool sep = *p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '\0';
    if (!sep) {
      if (t >= 6) return false;
      tok[t++] = *p;
      continue;
    }
    if (t) {
      tok[t] = '\0';
      if (*n >= cap || !parse_id(tok, &out[*n])) return false;
      (*n)++;
      t = 0;
    }
    if (!*p) return true;
  }
}

// text in flash
static void page(EGHttpResponse& res, const __FlashStringHelper* title, const char* text) {
  corium::WebPortal::beginPage(res, title);
  res.sendChunk(F("<p>"));
  res.sendChunk(FPSTR(text));
  res.sendChunk(F("</p><p><a href=/keys>Keys</a> &middot; <a href=/nodes>Nodes</a></p>"));
  corium::WebPortal::endPage(res);
}

static void say(EGHttpResponse& res, const __FlashStringHelper* title, Op op) {
  corium::WebPortal::beginPage(res, title);
  res.sendChunk(F("<p>"));
  res.sendChunk(FPSTR(op_text(op)));
  res.sendChunk(F("</p><p><a href=/keys>Keys</a> &middot; <a href=/nodes>Nodes</a></p>"));
  corium::WebPortal::endPage(res);
}

static void refuse_pass(EGHttpResponse& res) {
  res.send(403, FPSTR(HTTP_CT_PLAIN), F("Set a web password of 8 or more characters first."));
}

// 4 hex digits to a group, spaces between
static void grouped(const char* s, char* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; s[i] && o + 2 < cap; i++) {
    if (i && i % 4 == 0) out[o++] = ' ';
    out[o++] = s[i];
  }
  out[o] = '\0';
}

// ---- the node list and a node

static const char* auth_text(const Row& r) {
  if (!(r.flags & RF_L1)) return PSTR("unchecked");
  return (r.flags & RF_OLDKEY) ? PSTR("verified, old key") : PSTR("verified");
}

static const char* medium_text(uint8_t m) {
  return m == MED_LORA ? PSTR("lora") : (m == MED_433 ? PSTR("433") : PSTR("udp"));
}

static void node_line(EGHttpResponse& res, const Table& t, const Row& r, const Now& now) {
  char id[7];
  snprintf(id, sizeof(id), "%06X", (unsigned)r.id);
  char alias[6 * ALIAS_LEN + 1];
  egesc_html(alias, sizeof(alias), r.alias);
  char age[16];
  if (r.flags & RF_HEARD) snprintf_P(age, sizeof(age), PSTR("%lu s"), (unsigned long)(now.s - r.last_s));
  else snprintf_P(age, sizeof(age), PSTR("never"));
  char line[360];
  snprintf_P(line, sizeof(line), PSTR("<tr><td><a href='/node?id=%s'>%s</a> %s<td>%s<td>%s<td>%s<td>%s<td>%s"), id, id, alias, age,
             t.live(r, now.s) ? "live" : "stale", medium_text(r.medium), auth_text(r), (r.flags & RF_KNOWN) ? "known" : "");
  res.sendChunk(line);
}

// the block list banner: a list never read for want of memory is not offered a new one
static void block_banner(EGHttpResponse& res, const Table& t, bool link) {
  if (t.blocks_open()) return;
  if (t.blocks.state() == Blocks::B_NOROOM) {
    res.sendChunk(F("<div class='a ae'>The block list could not be read, there was no memory: every frame is refused. Restart the gateway.</div>"));
    return;
  }
  res.sendChunk(F("<div class='a ae'>The block list is missing or unreadable: every frame is refused."));
  if (link) res.sendChunk(F(" <a href=/keys>Start a new block list</a>."));
  res.sendChunk(F("</div>"));
}

// the known list banner, and the way on from a damaged or foreign one
static void known_banner(EGHttpResponse& res, const Table& t) {
  KnownBad why = t.known_why();
  if (why == KB_OK) return;
  const __FlashStringHelper* tail = GW_BADKNOWN_PLAIN ? F(" Frames without a key are still taken.") : F(" Frames without a key are refused until you carry on.");
  if (why == KB_NOROOM) {
    res.sendChunk(F("<div class='a ae'>The known list could not be read, there was no memory. Frames without a key are refused, nothing is saved. Restart the gateway.</div>"));
    return;
  }
  res.sendChunk(F("<div class='a ae'>"));
  res.sendChunk(why == KB_FOREIGN ? F("Known list was made under another master.") : F("Known list was damaged and set aside."));
  res.sendChunk(tail);
  res.sendChunk(F("<form method=POST action=/keys/carryon style=display:inline><button>Carry on without the old list</button></form></div>"));
}

// the UDP feed that is on and could not bind
static void feed_banner(EGHttpResponse& res, const Feed& f) {
  char b[200];
  if (f.state() == Feed::F_BOUND && !f.group_ok()) {
    snprintf_P(b, sizeof(b), PSTR("<div class='a ae'>The UDP feed is on port %u but has not joined its group (%s): frames sent to the group are not heard, those sent to this address are. It tries again.</div>"),
               (unsigned)f.port(), f.group_why());
    res.sendChunk(b);
    return;
  }
  if (f.state() != Feed::F_FAILED) return;
  const char* why = f.err() == Feed::E_MEM ? "no memory" : (GW_FEED_TWO ? "the port is taken or not allowed" : "could not open it");
  snprintf_P(b, sizeof(b), PSTR("<div class='a ae'>The UDP feed could not start on port %u: %s. Frames over UDP are not heard. <a href=/param>Settings</a>.</div>"),
             (unsigned)f.port(), why);
  res.sendChunk(b);
}

static void banners(EGHttpResponse& res, const Table& t) {
  feed_banner(res, feed());
  if (!t.keys.has()) res.sendChunk(F("<div class='a ae'>No master yet. <a href=/keys>Make one</a>, or turn on 'also show nodes without a key'. Make a master to keep pins over a restart.</div>"));
  block_banner(res, t, true);
  if (t.known_unsaved()) res.sendChunk(F("<div class='a ae'>The known list could not be saved.</div>"));
  known_banner(res, t);
  if (t.known_count() >= GW_KNOWN_MAX) res.sendChunk(F("<div class='a ae'>The known list is full: a node with a good key shows here but is not kept.</div>"));
}

static void hNodes(EGHttpRequest&, EGHttpResponse& res, void* user) {
  Table& t = tab(user);
  Now now = gw::now();
  corium::WebPortal::beginPage(res, F("Nodes"));
  banners(res, t);
  res.sendChunk(F("<table><tr><th>Node<th>Heard<th>State<th>Via<th>Auth<th>Known"));
  for (size_t i = 0; i < Table::rows(); i++) {
    if (t.row(i).id) node_line(res, t, t.row(i), now);
  }
  res.sendChunk(F("</table><p><a href=/keys>Keys</a> &middot; <a href=/json?raw=1>json</a></p>"));
  corium::WebPortal::endPage(res);
}

static void post_button(EGHttpResponse& res, const char* path, const char* id, const __FlashStringHelper* label, const char* on = nullptr) {
  char b[200];
  snprintf_P(b, sizeof(b), PSTR("<form method=POST action=%s style=display:inline><input type=hidden name=id value=%s>"), path, id);
  res.sendChunk(b);
  if (on) {
    snprintf_P(b, sizeof(b), PSTR("<input type=hidden name=on value=%s>"), on);
    res.sendChunk(b);
  }
  res.sendChunk(F("<button>"));
  res.sendChunk(label);
  res.sendChunk(F("</button></form> "));
}

static void node_facts(EGHttpResponse& res, const Row& r) {
  char b[300];
  snprintf_P(b, sizeof(b), PSTR("<p>%s, %s. Boot %u, seq %u. Boots seen %lu. Clash %lu.</p>"), auth_text(r),
             (r.flags & RF_KNOWN) ? ((r.flags & RF_PINNED) ? "known, pinned" : "known") : "not known", r.aboot, r.aseq,
             (unsigned long)r.boots, (unsigned long)r.clash);
  res.sendChunk(b);
  for (uint8_t m = 0; m < MED_COUNT; m++) {
    if (!r.tally[m].any) continue;
    snprintf_P(b, sizeof(b), PSTR("<p>%s: %lu frames, %lu duplicates, %lu lost.</p>"), medium_text(m), (unsigned long)r.tally[m].rx,
               (unsigned long)r.tally[m].dups, (unsigned long)r.tally[m].lost);
    res.sendChunk(b);
  }
  if (!(r.flags & RF_STATS)) return;
  char tube[6 * radio::TUBE_LEN + 1];
  egesc_html(tube, sizeof(tube), r.stats.tube);
  snprintf_P(b, sizeof(b), PSTR("<p>Tube %s, up %lu s, heap %u KB, firmware %u."), tube, (unsigned long)r.stats.uptime, r.stats.heap_kb, r.stats.fw);
  res.sendChunk(b);
  if (r.stats.lat_x100 != radio::ABSENT_I16 && r.stats.lon_x100 != radio::ABSENT_I16) {
    snprintf_P(b, sizeof(b), PSTR(" About %.2f, %.2f (rounded to 0.01 degree)."), r.stats.lat_x100 / 100.0f, r.stats.lon_x100 / 100.0f);
    res.sendChunk(b);
  }
  res.sendChunk(F("</p>"));
}

static void node_forms(EGHttpResponse& res, const Row& r) {
  char id[7];
  snprintf(id, sizeof(id), "%06X", (unsigned)r.id);
  if (!(r.flags & RF_KNOWN)) post_button(res, "/node/pin", id, F("Pin"));
#if GW_UPLINK
  if (r.flags & RF_KNOWN) post_button(res, "/node/uplink", id, (r.flags & RF_UPLINK) ? F("Uplink off") : F("Uplink on"), (r.flags & RF_UPLINK) ? "0" : "1");
#endif
  post_button(res, "/node/forget", id, F("Forget"));
  post_button(res, "/keys/block", id, F("Block"));
  post_button(res, "/keys/show", id, F("Show key"));
  if (!(r.flags & RF_KNOWN)) return;
  char a[200];
  snprintf_P(a, sizeof(a), PSTR("<form method=POST action=/node/alias><input type=hidden name=id value=%s><input name=alias maxlength=%u value='"), id,
             (unsigned)(ALIAS_LEN - 1));
  res.sendChunk(a);
  char esc[6 * ALIAS_LEN + 1];
  egesc_html(esc, sizeof(esc), r.alias);
  res.sendChunk(esc);
  res.sendChunk(F("'><button>Name</button></form>"));
}

static void hNode(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  Table& t = tab(user);
  uint32_t id;
  const Row* r = nullptr;
  if (parse_id(req.arg(F("id")), &id)) r = t.find(id);
  if (!r) {
    res.send(404, FPSTR(HTTP_CT_PLAIN), F("No such node"));
    return;
  }
  char title[24];
  snprintf(title, sizeof(title), "Node %06X", (unsigned)r->id);
  corium::WebPortal::beginPage(res, F("Node"), title);
  node_facts(res, *r);
  if (!(r->flags & RF_L1)) res.sendChunk(F("<p>Unchecked: as trustworthy as its radio channel. A forged frame shows a false reading until the node's next report.</p>"));
  node_forms(res, *r);
  res.sendChunk(F("<p><a href=/nodes>Nodes</a></p>"));
  corium::WebPortal::endPage(res);
}

// ---- node actions

static void node_act(EGHttpRequest& req, EGHttpResponse& res, Table& t, Op (*act)(Table&, uint32_t)) {
  uint32_t id;
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  say(res, F("Node"), act(t, id));
}

static void hPin(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  node_act(req, res, tab(user), [](Table& t, uint32_t id) { return t.pin(id); });
}

// goes after this reply: the owner's next tick forgets it
static void hForget(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t id;
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  Op op = tab(user).queue_forget(id);
  if (op == OP_OK) page(res, F("Node"), PSTR("Forgetting it, it is gone in a moment."));
  else say(res, F("Node"), op);
}

#if GW_UPLINK
// on=1 or on=0, never a toggle: pressing it twice is the same as once
static void hUplink(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  const char* on = req.arg(F("on"));
  bool valid = on && (on[0] == '0' || on[0] == '1') && !on[1];
  bool want = valid && on[0] == '1';
  uint32_t id;
  if (!valid) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("on is 0 or 1"));
    return;
  }
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  say(res, F("Node"), tab(user).set_uplink(id, want));
}
#endif

static void hAlias(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t id;
  char text[ALIAS_LEN + 1];
  const char* a = req.arg(F("alias"));
  snprintf(text, sizeof(text), "%s", a ? a : "");
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  say(res, F("Node"), tab(user).set_alias(id, text));
}

// ---- the Keys page

static const char* gen_text(uint8_t g, char (&b)[12]) {
  snprintf(b, sizeof(b), "%u", g);
  return b;
}

static void keys_status(EGHttpResponse& res, const Table& t) {
  char b[200], g1[12], g2[12];
  if (!t.keys.has()) {
    res.sendChunk(F("<p>No master.</p>"));
  } else {
    snprintf_P(b, sizeof(b), PSTR("<p>Master of generation %s%s%s. Known nodes %u of %u.</p>"), gen_text(t.keys.held().cur, g1),
               t.keys.has_prev() ? ", previous held: generation " : "", t.keys.has_prev() ? gen_text(t.keys.held().prev, g2) : "",
               (unsigned)t.known_count(), (unsigned)GW_KNOWN_MAX);
    res.sendChunk(b);
  }
  if (!web_pass_ok()) res.sendChunk(F("<div class='a ae'>Set a web password of 8 or more characters first: a key is shown only behind one. This page is plain http, a key crosses the network as the password does.</div>"));
  block_banner(res, t, false);
  known_banner(res, t);
}

static void keys_forms(EGHttpResponse& res, const Table& t) {
  res.sendChunk(F("<form method=POST action=/keys/show><input name=id maxlength=6 placeholder='node id' size=8> <button>Show key</button></form>"));
  if (!t.keys.has()) {
    res.sendChunk(F("<form method=POST action=/keys/make><button>Make master</button></form>"));
  } else {
    res.sendChunk(F("<form method=POST action=/keys/master><button>Show master</button></form>"));
    if (t.keys.has_prev()) res.sendChunk(F("<form method=POST action=/keys/clearprev><button>Clear previous</button></form>"));
    else res.sendChunk(F("<form method=POST action=/keys/rotate><button>Rotate</button></form>"));
  }
  res.sendChunk(F("<form method=POST action=/keys/set><h3>Set master</h3>"
                  "<input name=cur maxlength=127 placeholder='master string' size=48><br>"
                  "<input name=prev maxlength=127 placeholder='previous master string, if any' size=48><br>"
                  "<input name=ids maxlength=127 placeholder='blocked ids, as the backup shows them' size=48><br>"));
  if (t.keys.has()) res.sendChunk(F("<label><input type=checkbox name=confirm value=1> This orphans every node on the current master</label><br>"));
  res.sendChunk(F("<button>Set master</button></form>"));
}

static void keys_blocks(EGHttpResponse& res, const Table& t) {
  res.sendChunk(F("<h3>Blocked</h3>"));
  char b[200];
  for (uint16_t i = 0; i < t.blocks.count(); i++) {
    char id[7];
    snprintf(id, sizeof(id), "%06X", (unsigned)t.blocks.at(i));
    snprintf_P(b, sizeof(b), PSTR("<form method=POST action=/keys/unblock style=display:inline><input type=hidden name=id value=%s><button>Unblock %s</button></form> "), id, id);
    res.sendChunk(b);
  }
  res.sendChunk(F("<form method=POST action=/keys/block><input name=id maxlength=6 placeholder='node id' size=8> <button>Block</button></form>"));
  snprintf_P(b, sizeof(b), PSTR("<form method=POST action=/keys/blocks><input name=ids maxlength=%u placeholder='ids to block, %u at a time' size=32> <button>Block these</button></form>"),
             (unsigned)EGHTTP_ARG_MAX, (unsigned)IDS_PER_PASTE);
  res.sendChunk(b);
  // a good list is not replaced
  if (!t.blocks_open() && t.blocks.state() != Blocks::B_NOROOM) {
    res.sendChunk(F("<form method=POST action=/keys/newblocks><input name=ids maxlength=127 placeholder='ids to start the list with' size=32> <button>Start a new block list</button></form>"));
  }
}

static const char* why_text(uint8_t why) {
  switch (why) {
    case C_MAC: return "tag fails";
    case C_NOKEY: return "sends no key: refused";
    case C_BADLIST: return "sends no key: refused, the known list is not good";
    case C_LABEL: return "label";
    default: return "old";
  }
}

static void keys_bad(EGHttpResponse& res, const Table& t, const Now& now) {
  bool head = true;
  for (size_t i = 0; i < Table::bad_rows(); i++) {
    const Bad& b = t.bad(i);
    if (!b.id) continue;
    if (head) res.sendChunk(F("<h3>Refused lately</h3><table><tr><th>Node<th>Why<th>Times<th>Ago"));
    head = false;
    char line[200];
    const char* why = b.why == C_OLD ? "old: boot %u, the gateway has %u" : (b.why == C_LABEL ? "key from generation %u, the gateway holds %u" : "");
    char detail[96];
    snprintf(detail, sizeof(detail), why, b.x, b.y);
    snprintf_P(line, sizeof(line), PSTR("<tr><td>%06X<td>%s %s<td>%lu<td>%lu s"), (unsigned)b.id, why_text(b.why), detail,
               (unsigned long)b.n, (unsigned long)(now.s - b.last_s));
    res.sendChunk(line);
  }
  if (!head) res.sendChunk(F("</table>"));
}

static void hKeys(EGHttpRequest&, EGHttpResponse& res, void* user) {
  Table& t = tab(user);
  corium::WebPortal::beginPage(res, F("Keys"));
  keys_status(res, t);
  keys_forms(res, t);
  keys_blocks(res, t);
  keys_bad(res, t, gw::now());
  res.sendChunk(F("<p><a href=/nodes>Nodes</a></p>"));
  corium::WebPortal::endPage(res);
}

// ---- what the Keys page posts

static void hMake(EGHttpRequest&, EGHttpResponse& res, void* user) {
  if (!web_pass_ok()) return refuse_pass(res);
  Op op = tab(user).make_master(random_word);
  say(res, F("Master"), op);
}

static void hRotate(EGHttpRequest&, EGHttpResponse& res, void* user) {
  if (!web_pass_ok()) return refuse_pass(res);
  say(res, F("Master"), tab(user).rotate(random_word));
}

static void hClearPrev(EGHttpRequest&, EGHttpResponse& res, void* user) {
  say(res, F("Master"), tab(user).clear_prev());
}

static const char* paste_text(radio::StrErr e) {
  switch (e) {
    case radio::S_LEN: return PSTR("The master string is not the right length.");
    case radio::S_CHAR: return PSTR("The master string has a character that is not hex.");
    case radio::S_CHECK: return PSTR("The master string fails its check, a typo.");
    case radio::S_FORMAT: return PSTR("The master string is from a newer version.");
    default: return PSTR("The master string has a generation out of range.");
  }
}

// a pasted string into out, text on a refusal. The string is not echoed
static bool paste(const char* s, radio::MasterStr& out, const char** why) {
  radio::StrErr e = radio::mstr_parse(s, s ? strlen(s) : 0, out);
  if (e != radio::S_OK) *why = paste_text(e);
  return e == radio::S_OK;
}

struct SetForm {
  radio::MasterStr cur, prev;
  bool has_prev;
  uint32_t ids[GW_BLOCK_MAX];
  size_t n;
  bool confirm;
};

// the form's strings and ids, false with the text of what is wrong
static bool read_set(EGHttpRequest& req, SetForm& f, const char** why) {
  if (!paste(req.arg(F("cur")), f.cur, why)) return false;
  const char* p = req.arg(F("prev"));
  f.has_prev = p && *p;
  if (f.has_prev && !paste(p, f.prev, why)) return false;
  if (!parse_ids(req.arg(F("ids")), f.ids, GW_BLOCK_MAX, &f.n)) {
    *why = PSTR("The blocked ids are not a list of 6 digit ids.");
    return false;
  }
  const char* c = req.arg(F("confirm"));
  f.confirm = c && *c;
  return true;
}

static void hSet(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  if (!web_pass_ok()) return refuse_pass(res);
  SetForm f = {};
  const char* why = nullptr;
  bool ok = read_set(req, f, &why);
  Op op = ok ? tab(user).set_master(f.cur, f.has_prev ? &f.prev : nullptr, f.confirm, f.ids, f.n) : OP_OK;
  wipe(&f.cur, sizeof(f.cur));
  wipe(&f.prev, sizeof(f.prev));
  if (ok) return say(res, F("Master"), op);
  page(res, F("Master"), why);
}

static void send_secret(EGHttpResponse& res, const __FlashStringHelper* label, const char* raw) {
  char sp[2 * radio::KEYSTR_CHARS];
  grouped(raw, sp, sizeof(sp));
  if (label) res.sendChunk(label);
  res.sendChunk(F("<pre>"));
  res.sendChunk(sp);
  res.sendChunk(F("</pre>"));
  wipe(sp, sizeof(sp));
}

// why there is no key to show
static const char* no_key_text(const Table& t, bool id_ok, uint32_t id) {
  if (!id_ok) return PSTR("That is not a node id.");
  if (!t.keys.has()) return PSTR("There is no master.");
  if (t.blocks.state() == Blocks::B_NOROOM) return PSTR("The block list could not be read, there was no memory. Restart the gateway.");
  if (!t.blocks_open()) return PSTR("The block list is missing or unreadable: start a new one on this page first.");
  if (t.blocks.has(id)) return PSTR("That id is blocked.");
  return PSTR("No key for that id.");
}

static void hShowKey(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  if (!web_pass_ok()) return refuse_pass(res);
  uint32_t id = 0;
  char s[radio::KEYSTR_CHARS + 1];
  Table& t = tab(user);
  bool id_ok = parse_id(req.arg(F("id")), &id);
  if (!id_ok || !t.show_key(id, s)) {
    page(res, F("Key"), no_key_text(t, id_ok, id));
    return;
  }
  res.addHeader(FPSTR(HTTP_H_CACHE), F("no-store"));
  corium::Log::console(PSTR("Gateway: key shown for %06X"), (unsigned)id);
  corium::WebPortal::beginPage(res, F("Key"));
  char h[100];
  snprintf_P(h, sizeof(h), PSTR("<p>Key for node %06X, generation %u. Paste it into that node's radio page.</p>"), (unsigned)id,
             (unsigned)t.keys.held().cur);
  res.sendChunk(h);
  send_secret(res, nullptr, s);
  res.sendChunk(F("<p>It crosses the network in clear, like the web password. Nothing else shows it.</p><p><a href=/keys>Keys</a></p>"));
  corium::WebPortal::endPage(res);
  wipe(s, sizeof(s));
  wipe(h, sizeof(h));
}

static void hShowMaster(EGHttpRequest&, EGHttpResponse& res, void* user) {
  if (!web_pass_ok()) return refuse_pass(res);
  Table& t = tab(user);
  char s[radio::MSTR_CHARS + 1];
  if (!t.keys.show(false, s)) {
    page(res, F("Master"), PSTR("There is no master."));
    return;
  }
  res.addHeader(FPSTR(HTTP_H_CACHE), F("no-store"));
  corium::Log::console(PSTR("Gateway: master shown"));
  corium::WebPortal::beginPage(res, F("Master"));
  send_secret(res, F("<p>Master, to Set master on a replacement gateway.</p>"), s);
  if (t.keys.show(true, s)) send_secret(res, F("<p>Previous master.</p>"), s);
  res.sendChunk(F("<p>Blocked ids:</p><pre>"));
  for (uint16_t i = 0; i < t.blocks.count(); i++) {
    char id[9];
    snprintf(id, sizeof(id), "%06X ", (unsigned)t.blocks.at(i));
    res.sendChunk(id);
  }
  char note[256];
  snprintf_P(note, sizeof(note), PSTR("</pre><p>Keep this page's text safe. It is the way back for every node. Set master takes %u ids in its field, Block these takes %u at a time.</p><p><a href=/keys>Keys</a></p>"),
             (unsigned)IDS_PER_PASTE, (unsigned)IDS_PER_PASTE);
  res.sendChunk(note);
  corium::WebPortal::endPage(res);
  wipe(s, sizeof(s));
}

static void hBlock(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t id;
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  say(res, F("Block"), tab(user).block(id));
}

static void hUnblock(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t id;
  if (!parse_id(req.arg(F("id")), &id)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad id"));
    return;
  }
  say(res, F("Block"), tab(user).unblock(id));
}

static void hBlockMany(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t ids[GW_BLOCK_MAX];
  size_t n;
  if (!parse_ids(req.arg(F("ids")), ids, GW_BLOCK_MAX, &n)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad ids"));
    return;
  }
  say(res, F("Block"), tab(user).merge_blocks(ids, n));
}

static void hCarryOn(EGHttpRequest&, EGHttpResponse& res, void* user) {
  say(res, F("Keys"), tab(user).carry_on());
}

static void hNewBlocks(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  uint32_t ids[GW_BLOCK_MAX];
  size_t n;
  if (!parse_ids(req.arg(F("ids")), ids, GW_BLOCK_MAX, &n)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("Bad ids"));
    return;
  }
  say(res, F("Block"), tab(user).new_blocks(ids, n));
}

static void send_part(void* arg, const char* s, size_t n) {
  static_cast<EGHttpResponse*>(arg)->sendChunk(s, n);
}

// the gateway's own rows, then the nodes
static void hJson(EGHttpRequest& req, EGHttpResponse& res, void* user) {
  bool raw = req.arg(F("raw")) != nullptr;
  res.beginChunked(200, FPSTR(HTTP_CT_JSON));
  char out[256];
  EGJson j(out, sizeof(out), send_part, &res);
  j.map_begin();
  corium::m_json_display(j, raw);
  json_nodes(tab(user), j, raw, gw::now());
  j.map_end();
  j.flush();
  res.endChunked();
}

void routes(EGHttpServer& http, Table& t) {
  http.on(F("/json"), EGHttpRequest::GET, hJson, &t);
  http.on(F("/nodes"), EGHttpRequest::GET, hNodes, &t);
  http.on(F("/node"), EGHttpRequest::GET, hNode, &t);
  http.on(F("/keys"), EGHttpRequest::GET, hKeys, &t);
  http.onSameSite(F("/node/pin"), EGHttpRequest::POST, hPin, &t);
  http.onSameSite(F("/node/forget"), EGHttpRequest::POST, hForget, &t);
#if GW_UPLINK
  http.onSameSite(F("/node/uplink"), EGHttpRequest::POST, hUplink, &t);
#endif
  http.onSameSite(F("/node/alias"), EGHttpRequest::POST, hAlias, &t);
  http.onSameSite(F("/keys/make"), EGHttpRequest::POST, hMake, &t);
  http.onSameSite(F("/keys/set"), EGHttpRequest::POST, hSet, &t);
  http.onSameSite(F("/keys/rotate"), EGHttpRequest::POST, hRotate, &t);
  http.onSameSite(F("/keys/clearprev"), EGHttpRequest::POST, hClearPrev, &t);
  http.onSameSite(F("/keys/show"), EGHttpRequest::POST, hShowKey, &t);
  http.onSameSite(F("/keys/master"), EGHttpRequest::POST, hShowMaster, &t);
  http.onSameSite(F("/keys/block"), EGHttpRequest::POST, hBlock, &t);
  http.onSameSite(F("/keys/unblock"), EGHttpRequest::POST, hUnblock, &t);
  http.onSameSite(F("/keys/blocks"), EGHttpRequest::POST, hBlockMany, &t);
  http.onSameSite(F("/keys/newblocks"), EGHttpRequest::POST, hNewBlocks, &t);
  http.onSameSite(F("/keys/carryon"), EGHttpRequest::POST, hCarryOn, &t);
}

}
#endif
