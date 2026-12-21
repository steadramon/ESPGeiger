/*
  LinuxMain.cpp - the app as a Linux process: real setup() and loop() on the OS clock, files, sockets and a tty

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
#ifdef CORIUM_LINUX

#include <Arduino.h>
#include <Ticker.h>
#include <LittleFS.h>
#include <SoftwareSerial.h>
#include <WiFi.h>
#include "Corium/Module/Registry.h"
#ifdef CORIUM_LINUX_STATION
#include "Corium/Prefs/SystemPrefs.h"
#endif
#include "Corium/Net/Wifi.h"
#include "Corium/System/Clock.h"
#include "Corium/System/FastMillis.h"
#include "Corium/System/Lifecycle.h"
#include "Corium/System/Uptime.h"
#include "LinuxClock.h"
#include "LinuxGpio.h"
#include "LinuxMain.h"
#include "LinuxNet.h"
#include "LinuxSerial.h"
#include "LinuxTcp.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#ifdef __linux__
#include <sys/random.h>
#endif

void setup();
void loop();

namespace {

// ---- Clock ----

int64_t mono_us() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

LinuxHooks g_hooks;

int64_t wall_ms() {
  if (g_hooks.wall_ms) return g_hooks.wall_ms();
  timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

LinuxClock g_clock;
LinuxNet g_net;

std::string g_data = "/var/lib/espgeiger";
#ifdef CORIUM_LINUX_STATION
std::string g_bind = "0.0.0.0";   // LAN only until a web password is set
#else
std::string g_bind = "127.0.0.1";
#endif
uint16_t g_port = 8080;
const char* g_tty = nullptr;
LinuxGpioCfg g_gpio;            // --geiger-gpio and options
uint32_t g_baud = 0;            // 0 = the type's own
bool g_quiet = false;

// ---- Geiger tty ----

LinuxSerial g_ser;
static const unsigned RX = 256;
uint8_t g_rx[RX];
volatile unsigned g_head = 0, g_tail = 0;
bool g_gon = true;

size_t room_cb(void*) { return (g_tail + RX - g_head - 1) % RX; }
void push_cb(void*, const uint8_t* b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    const unsigned next = (g_head + 1) % RX;
    if (next == g_tail) return;
    g_rx[g_head] = b[i];
    g_head = next;
  }
}

void log_cb(void*, const char* m) {
  printf("linux: %s\n", m);
  fflush(stdout);
}

// ---- Loop ----

uint64_t g_t0 = 0, g_clk0 = 1000000ULL, g_ms_done = 0, g_s_done = 0;
volatile sig_atomic_t g_stop = 0;

void on_signal(int sig) { g_stop = sig; }


void clock_tick() {
  static bool was = false;
  static unsigned s = 0;
  const bool ok = g_clock.synced();
  const int64_t step = g_clock.step();
  // first sync, a step, then every 60 s
  if (ok && (!was || step || ++s >= 60)) {
    s = 0;
    corium::Clock::onSync(corium::Clock::NTP);
  }
  was = ok;
}

bool g_pump_hot = false;   // service() saw events, keep the next wait short

void service() {
  static bool in = false;
  if (in) return;
  in = true;
  const uint64_t want = g_clk0 + (uint64_t)(mono_us() - (int64_t)g_t0);
  if (want > eg_clock_ref()) eg_clock_ref() = want;   // a test may have run it ahead
  const uint64_t ms_now = eg_clock_ref() / 1000;
  while (g_ms_done < ms_now) {
    g_ms_done++;
    if (Ticker::ms_cb) Ticker::ms_cb();
    if (g_ms_done % 1000 == 0) {
      g_s_done++;
      if (Ticker::s_cb) Ticker::s_cb();
      if (g_hooks.second) g_hooks.second();
      clock_tick();
      if (!g_quiet && g_s_done % 60 == 0) {
        char counts[48];
        lx_app_counts(counts, sizeof(counts));
        printf("linux: up %lus  %s\n", (unsigned long)corium::Uptime::seconds(), counts);
      }
    }
  }
  g_ser.service();
  // reopened tty is a new fd
  static int watched = -1;
  if (g_ser.fd() != watched) {
    watched = g_ser.fd();
    LinuxTcp::get().watch(watched);
  }
  // once a ms, so a send waiting for room sees acks and resets
  static uint32_t last_pump = 0;
  if ((uint32_t)ms_now != last_pump) {
    last_pump = (uint32_t)ms_now;
    if (LinuxTcp::get().pump(0)) g_pump_hot = true;
  }
  in = false;
}

// event wakes at once, then 2 ms waits for HOT_MS
// idle cap: the registry can't see every timeout
constexpr uint32_t HOT_MS = 100, IDLE_MAX_MS = 50;
void idle() {
  static uint32_t hot_until = 0;
  const uint32_t now = corium::fastMillis();
  int wait = 2;
  if (corium::reached(now, hot_until)) {
    uint32_t due = corium::Registry::msUntilDue(now);
    const uint32_t in = lx_app_due(now);   // input's deadline
    if (in < due) due = in;
    wait = due >= IDLE_MAX_MS ? (int)IDLE_MAX_MS : due ? (int)due : 1;
  }
  const bool events = LinuxTcp::get().pump(wait);
  if (events || g_pump_hot) hot_until = now + HOT_MS;
  g_pump_hot = false;
  if (LinuxTcp::get().takeWatch()) lx_app_wake();   // input pass now, not at its poll time
}

bool arg_u(const char* s, uint32_t max, uint32_t* out) {
  char* e = nullptr;
  const unsigned long v = strtoul(s, &e, 10);
  if (!*s || *e || v > max) return false;
  *out = (uint32_t)v;
  return true;
}

}  // namespace

const char* lx_data_dir() { return g_data.c_str(); }
LinuxGpioCfg& lx_gpio_cfg() { return g_gpio; }
#ifdef CORIUM_LINUX_STATION
const char* lx_opt_tty() { return g_tty; }
uint32_t lx_opt_baud() { return g_baud; }
void lx_gser_set(const char* tty, uint32_t baud) {
  g_ser.path(tty);
  g_baud = baud;
}
void lx_gser_find(bool (*find)(char* path, size_t cap), const char* where) { g_ser.find(find, where); }
bool lx_gser_held() { return g_ser.held(); }
#endif

// ---- what the shims call ----

void lx_watch(int fd) { LinuxTcp::get().watch(fd); }

void lx_exit(int code) {
  fflush(stdout);
  LittleFS.end();
  _exit(code);
}

void __attribute__((weak)) lx_hooks(LinuxHooks&) {}
uint32_t __attribute__((weak)) lx_app_due(uint32_t) { return UINT32_MAX; }
void __attribute__((weak)) lx_app_wake() {}
void __attribute__((weak)) lx_app_woke() {}
void __attribute__((weak)) lx_app_counts(char* b, size_t) { b[0] = 0; }
LinuxClock& lx_clock() { return g_clock; }
LinuxNet& lx_net() { return g_net; }

#undef time
time_t lx_time(time_t* t) {
  const time_t r = (time_t)(wall_ms() / 1000);
  if (t) *t = r;
  return r;
}

// tickers catch up in service()
uint64_t lx_clock_sync() {
  if (g_t0) {
    const uint64_t want = g_clk0 + (uint64_t)(mono_us() - (int64_t)g_t0);
    if (want > eg_clock_ref()) eg_clock_ref() = want;
  }
  return eg_clock_ref();
}

void lx_delay(uint32_t ms) {
  const int64_t end = mono_us() + (int64_t)ms * 1000;
  for (;;) {
    yield();
    lx_clock_sync();
    const int64_t left = end - mono_us();
    if (left <= 0) return;
    usleep(left < 1000 ? (useconds_t)left : 1000);
  }
}

// no source means exit, never a zero
uint32_t lx_random32() {
  uint32_t v = 0;
#ifdef __linux__
  if (getrandom(&v, sizeof(v), 0) == (ssize_t)sizeof(v)) return v;
  const int fd = open("/dev/urandom", O_RDONLY);
  const bool got = fd >= 0 && read(fd, &v, sizeof(v)) == (ssize_t)sizeof(v);
  if (fd >= 0) close(fd);
  if (!got) {
    printf("linux: no random source, stopping\n");
    lx_exit(1);
  }
#else
  arc4random_buf(&v, sizeof(v));
#endif
  return v;
}

// budget = free at start, 8 to 256 MB
uint32_t lx_heap_budget() {
#ifdef __linux__
  static uint32_t budget = 0;
  if (!budget) {
    unsigned long long kb = 0;
    if (FILE* f = fopen("/proc/meminfo", "r")) {
      char l[96];
      while (fgets(l, sizeof(l), f)) if (sscanf(l, "MemAvailable: %llu kB", &kb) == 1) break;
      fclose(f);
    }
    const unsigned long long cap = 256ULL * 1024, floor = 8ULL * 1024;   // KB
    budget = (uint32_t)((kb > cap ? cap : kb < floor ? floor : kb) * 1024);
  }
  return budget;
#else
  return 4096u * 1024u;
#endif
}

uint32_t lx_free_heap() {
#ifdef __linux__
  static uint32_t cached = 0;
  static uint64_t at = 0;
  const uint64_t now = (uint64_t)mono_us();
  if (now - at > 1000000 || !cached) {
    at = now;
    const uint32_t budget = lx_heap_budget();
    unsigned long long pages = 0, res = 0;
    if (FILE* f = fopen("/proc/self/statm", "r")) {
      if (fscanf(f, "%llu %llu", &pages, &res) != 2) res = 0;
      fclose(f);
    }
    const unsigned long long used = res * (unsigned long long)sysconf(_SC_PAGESIZE);
    cached = used >= budget ? 1 : (uint32_t)(budget - used);   // 1, not 0 (unread)
  }
  return cached;
#else
  return 4096u * 1024u;
#endif
}

static bool first_line(const char* path, char* b, size_t n) {
  FILE* f = fopen(path, "r");
  if (!f) return false;
  const bool ok = fgets(b, (int)n, f) != nullptr;
  fclose(f);
  b[strcspn(b, "\r\n")] = '\0';
  return ok && b[0];
}

static bool name_ok(const char* n) {
  if (strlen(n) != 6) return false;
  for (int i = 0; i < 6; i++) if (!isxdigit((unsigned char)n[i])) return false;
  return true;
}

// MAC, else machine id, else random. 24 bits, kept in /chipid
uint32_t lx_chip_id() {
  static uint32_t id = 0;
  static bool have = false;
  if (have) return id;
  have = true;
  if (!LittleFS.begin()) {   // fs said why
    printf("linux: can't use the data dir %s, exit 5\n", g_data.c_str());
    lx_exit(5);
  }
  char b[64] = "";
  File f = LittleFS.open("/chipid", "r");
  if (f) {
    const size_t n = f.readBytes(b, sizeof(b) - 1);
    b[n] = '\0';
    b[strcspn(b, "\r\n")] = '\0';
    f.close();
    if (name_ok(b)) {
      id = (uint32_t)strtoul(b, nullptr, 16);
      return id;
    }
  }
  const uint8_t* m = g_net.link().mac;
  if (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) {
    id = (uint32_t)m[3] << 16 | (uint32_t)m[4] << 8 | m[5];
  } else if (first_line("/etc/machine-id", b, sizeof(b)) || first_line("/var/lib/dbus/machine-id", b, sizeof(b))) {
    uint32_t h = 2166136261u;   // fnv1a, so the id isn't shown raw
    for (const char* q = b; *q; q++) { h ^= (uint8_t)*q; h *= 16777619u; }
    id = h & 0xFFFFFFu;
  } else {
    id = lx_random32() & 0xFFFFFFu;
  }
  char line[16];
  snprintf(line, sizeof(line), "%06x\n", (unsigned)id);
  const bool saved = LittleFS.fs.writeFile("/chipid", line, strlen(line));
  if (!saved) printf("linux: the chip id %06x can't be kept in %s: it holds for this run only\n", (unsigned)id, g_data.c_str());
  return id;
}

void lx_restart() {
  printf("linux: restart, exit 3\n");
  lx_exit(3);
}

int lx_console_available() { return 0; }
int lx_console_read() { return -1; }

const char* lx_bind_addr() { return g_bind.c_str(); }

int lx_gser_available() { return (int)((g_head + RX - g_tail) % RX); }
int lx_gser_read() {
  if (g_head == g_tail) return -1;
  const uint8_t c = g_rx[g_tail];
  g_tail = (g_tail + 1) % RX;
  return c;
}
void lx_gser_out(uint8_t c) { g_ser.out(c); }
void lx_gser_enable(bool on) { g_gon = on; g_ser.enable(on); }
bool lx_gser_begin(uint32_t baud, int config) {
  g_gon = true;
  return g_ser.begin(g_baud ? g_baud : baud, config);
}
void lx_gser_end() { g_ser.end(); }

namespace {

bool take_edge(const char* v) {
  if (!strcmp(v, "fall")) g_gpio.edge = LinuxGpio::FALL;
  else if (!strcmp(v, "rise")) g_gpio.edge = LinuxGpio::RISE;
  else if (!strcmp(v, "both")) g_gpio.edge = LinuxGpio::BOTH;
  else return false;
  return true;
}

bool take_pull(const char* v) {
  if (!strcmp(v, "up")) g_gpio.bias = LinuxGpio::UP;
  else if (!strcmp(v, "down")) g_gpio.bias = LinuxGpio::DOWN;
  else if (!strcmp(v, "none")) g_gpio.bias = LinuxGpio::AS_IS;
  else return false;
  return true;
}

// gpio options
bool take_gpio(const char* o, const char* v) {
  uint32_t n;
  if (!strcmp(o, "--geiger-gpio")) {
    if (!arg_u(v, 1023, &n)) return false;
    g_gpio.line = (int)n;
  } else if (!strcmp(o, "--gpio-chip")) {
    if (strlen(v) >= sizeof(g_gpio.chip)) return false;
    snprintf(g_gpio.chip, sizeof(g_gpio.chip), "%s", v);
  } else if (!strcmp(o, "--gpio-edge")) {
    return take_edge(v);
  } else if (!strcmp(o, "--gpio-pull")) {
    return take_pull(v);
  } else {
    return false;
  }
  return true;
}

// false: unknown option or bad value
bool take_value(const char* o, const char* v) {
  uint32_t n;
  if (!strcmp(o, "--data-dir")) g_data = v;
  else if (!strcmp(o, "--bind")) g_bind = v;
  else if (!strcmp(o, "--geiger-tty")) g_tty = v;
  else if (!strcmp(o, "--port")) {
    if (!arg_u(v, 65535, &n)) return false;
    g_port = (uint16_t)n;
  } else if (!strcmp(o, "--geiger-baud")) {
    if (!arg_u(v, 4000000, &n)) return false;
    g_baud = n;
  } else {
#ifdef CORIUM_LINUX_STATION
    return lx_app_opt(o, v) || take_gpio(o, v);
#else
    return take_gpio(o, v);
#endif
  }
  return true;
}

bool usage(const char* me) {
#ifdef CORIUM_LINUX_STATION
  printf("usage: %s [--data-dir DIR] [--bind ADDR] [--port N] [--geiger-input serial|udp|gpio] [--geiger-tty PATH] [--geiger-baud N] [--geiger-serial-type gc10|gc10nx|mightyohm|espgeiger|template|gmc] [--geiger-gpio LINE [--gpio-chip CHIP] [--gpio-edge fall|rise|both] [--gpio-pull up|down|none]] [--quiet]\n", me);
#else
  printf("usage: %s --data-dir DIR [--bind ADDR] [--port N] [--geiger-tty PATH] [--geiger-baud N] [--geiger-gpio LINE [--gpio-chip CHIP] [--gpio-edge fall|rise|both] [--gpio-pull up|down|none]] [--quiet]\n", me);
#endif
  return false;
}

bool read_args(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    if (i + 1 < argc && take_value(argv[i], argv[i + 1])) i++;
    else if (!strcmp(argv[i], "--quiet")) g_quiet = true;
    else if (!g_hooks.option || !g_hooks.option(argc, argv, &i)) return usage(argv[0]);
  }
  return true;
}

#ifdef CORIUM_LINUX_STATION
bool no_web_pass() {
  char kept[WEB_PASS_MAX + 1];
  return !*corium::SystemPrefs::webPass(kept);
}
#endif

// backends: paths, bind, log
void set_backends() {
  LinuxTcp::get().hooks(nullptr, log_cb);
  LinuxTcp::Cfg tc;
  tc.bind = g_bind.c_str();
  tc.web_port = g_port;   // app's port 80
#ifdef CORIUM_LINUX_STATION
  tc.lan_only = no_web_pass;
#endif
  // server wants the headers in its first read: 8266 segment size
  tc.rx_seg = 536;
  LinuxTcp::get().cfg(tc);
  LittleFS.fs.hooks(nullptr, log_cb);
  LittleFS.root = g_data.c_str();
  g_clock.hooks(nullptr, log_cb);
  g_ser.hooks(nullptr, log_cb, room_cb, push_cb);
  if (g_tty) g_ser.path(g_tty);
}

// network state is the OS's
void read_link() {
  g_net.hooks(nullptr, log_cb);
  g_net.bind(g_bind.c_str());
  const LinuxNet::Link& nl = g_net.link();
  corium::Wifi::connected = nl.up;
  corium::Wifi::local_ip = IPAddress(nl.ip[0], nl.ip[1], nl.ip[2], nl.ip[3]);
  strlcpy(corium::Wifi::ssid, nl.name, sizeof(corium::Wifi::ssid));
  const uint32_t id = lx_chip_id();
  WiFi.mac_[3] = (uint8_t)(id >> 16);
  WiFi.mac_[4] = (uint8_t)(id >> 8);
  WiFi.mac_[5] = (uint8_t)id;
}

// port taken is a failed start, the supervisor must see it
bool listening() {
  if (g_s_done <= g_clk0 / 1000000 + 3) return false;
  if (LinuxTcp::get().stats().listeners == 0) {
    printf("linux: nothing is listening on %s:%u, exit 4\n", g_bind.c_str(), g_port);
    lx_exit(4);
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  lx_hooks(g_hooks);
  if (!read_args(argc, argv)) return 2;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  signal(SIGPIPE, SIG_IGN);
  set_backends();

  if (g_hooks.start) g_hooks.start();   // test builds
  g_t0 = (uint64_t)mono_us();
  eg_clock_ref() = g_clk0;   // like the tests, not zero
  g_ms_done = eg_clock_ref() / 1000;
  g_s_done = eg_clock_ref() / 1000000;
  eg_yield_hook() = service;   // one thread, service() runs on yield
  eg_set_hw_word(lx_random32);

  struct sigaction sa = {};
  sa.sa_handler = on_signal;
  sigaction(SIGTERM, &sa, nullptr);
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGHUP, &sa, nullptr);   // restart

  read_link();
  setup();
  if (corium::Wifi::connected) corium::Wifi::connectedAtMs = corium::fastMillis() ? corium::fastMillis() : 1;

  bool listened = false;
  while (!g_stop) {
    service();
    loop();
    lx_app_woke();
    idle();
    if (!listened) listened = listening();
  }
  corium::Lifecycle::send(corium::Lifecycle::SHUTDOWN);   // files finish
  if (g_stop == SIGHUP) lx_restart();
  printf("linux: stopping\n");
  lx_exit(0);
}

#endif
