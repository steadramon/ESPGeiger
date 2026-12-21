/*
  LinuxInfo.cpp - what the Info and About pages say about the host a Linux station runs on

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
#if defined(CORIUM_LINUX) && !defined(ESP8266) && !defined(ESP32)

#include "LinuxInfo.h"
#include "LinuxMain.h"
#include "Corium/WebPortal/WebPortal.h"
#include <EGEscape.h>
#include <EGJson.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

namespace {

bool first_line(const char* path, char* out, size_t cap) {
  FILE* f = fopen(path, "r");
  if (!f) return false;
  const bool ok = fgets(out, (int)cap, f) != nullptr;
  fclose(f);
  if (!ok) return false;
  out[strcspn(out, "\r\n")] = 0;
  return true;
}

// "key : value" as in /proc/cpuinfo, sep '=' for os-release
bool find_key(const char* path, const char* key, char* out, size_t cap, char sep = ':') {
  FILE* f = fopen(path, "r");
  if (!f) return false;
  char l[256];
  bool got = false;
  const size_t kn = strlen(key);
  while (!got && fgets(l, sizeof(l), f)) {
    if (strncmp(l, key, kn) != 0) continue;
    const char* v = l + kn;
    while (*v == ' ' || *v == '\t') v++;
    if (*v != sep) continue;
    v++;
    while (*v == ' ' || *v == '\t') v++;
    snprintf(out, cap, "%s", v);
    out[strcspn(out, "\r\n")] = 0;
    got = out[0] != 0;
  }
  fclose(f);
  return got;
}

bool to_long(const char* s, long* out) {
  char* e = nullptr;
  errno = 0;
  const long v = strtol(s, &e, 10);
  if (e == s || errno) return false;
  while (*e == ' ' || *e == '\t') e++;
  if (*e) return false;
  *out = v;
  return true;
}

bool to_double(const char* s, double* out) {
  char* e = nullptr;
  errno = 0;
  const double v = strtod(s, &e);
  if (e == s || errno) return false;
  while (*e == ' ' || *e == '\t') e++;
  if (*e) return false;
  *out = v;
  return true;
}

struct Facts {
  char os[96] = {};
  char board[64] = {};      // Pi model
  char cpu[64] = {};
  unsigned cores = 0;
  char load[32] = {};
  unsigned pid = 0, threads = 0, fds = 0;
  char data_dir[128] = {};
  unsigned long up_s = 0;   // host's
  bool have_up = false;
  bool container = false;
  int temp_c10 = -1000;     // tenths of a degree, -1000 = unread
};

void gather_os(Facts& f) {
  utsname u;
  const bool have_u = uname(&u) == 0;
  char pretty[64] = {};
  if (!find_key("/etc/os-release", "PRETTY_NAME", pretty, sizeof(pretty), '=') || pretty[0] != '"') pretty[0] = 0;
  else {   // drop the quotes
    memmove(pretty, pretty + 1, strlen(pretty));
    if (char* q = strrchr(pretty, '"')) *q = 0;
  }
  if (have_u) snprintf(f.os, sizeof(f.os), "%s, kernel %s %s", pretty[0] ? pretty : u.sysname, u.release, u.machine);
  if (FILE* d = fopen("/proc/device-tree/model", "r")) {   // has a NUL
    size_t n = fread(f.board, 1, sizeof(f.board) - 1, d);
    f.board[n] = 0;
    fclose(d);
  }
  if (!find_key("/proc/cpuinfo", "model name", f.cpu, sizeof(f.cpu))) find_key("/proc/cpuinfo", "Hardware", f.cpu, sizeof(f.cpu));
  const long c = sysconf(_SC_NPROCESSORS_ONLN);
  f.cores = c > 0 ? (unsigned)c : 0;
}

void gather_proc(Facts& f) {
  char l[96];
  if (first_line("/proc/loadavg", l, sizeof(l))) {
    float a, b, c3;
    if (sscanf(l, "%f %f %f", &a, &b, &c3) == 3) snprintf(f.load, sizeof(f.load), "%.2f %.2f %.2f", a, b, c3);
  }
  f.pid = (unsigned)getpid();
  char t[32];
  long threads;
  if (find_key("/proc/self/status", "Threads", t, sizeof(t)) && to_long(t, &threads) && threads > 0) f.threads = (unsigned)threads;
  if (DIR* d = opendir("/proc/self/fd")) {
    unsigned n = 0;
    while (readdir(d)) n++;
    closedir(d);
    f.fds = n > 3 ? n - 3 : 0;   // ".", ".." and opendir's own
  }
}

void gather_host(Facts& f) {
  char l[96];
  snprintf(f.data_dir, sizeof(f.data_dir), "%s", lx_data_dir());
  double up;
  if (first_line("/proc/uptime", l, sizeof(l)) && sscanf(l, "%lf", &up) == 1) {
    f.up_s = (unsigned long)up;
    f.have_up = true;
  }
  struct stat st;
  f.container = stat("/.dockerenv", &st) == 0 || stat("/run/.containerenv", &st) == 0 || stat("/run/systemd/container", &st) == 0;
  long milli;
  if (first_line("/sys/class/thermal/thermal_zone0/temp", l, sizeof(l)) && to_long(l, &milli) && milli > -100000 && milli < 1000000) f.temp_c10 = (int)(milli / 100);   // millidegrees in
}

void gather(Facts& f) {
  gather_os(f);
  gather_proc(f);
  gather_host(f);
}

}  // namespace

uint32_t lx_cpu_mhz() {
  char l[32];
  long khz;
  double mhz;
  if (first_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", l, sizeof(l)) && to_long(l, &khz) && khz > 0) return (uint32_t)(khz / 1000);   // kHz
  if (find_key("/proc/cpuinfo", "cpu MHz", l, sizeof(l)) && to_double(l, &mhz) && mhz > 0 && mhz < 1000000) return (uint32_t)mhz;
  return 0;
}

uint32_t lx_resident_bytes() {
  unsigned long long pages = 0, res = 0;
  if (FILE* f = fopen("/proc/self/statm", "r")) {
    if (fscanf(f, "%llu %llu", &pages, &res) != 2) res = 0;
    fclose(f);
  }
  return (uint32_t)(res * (unsigned long long)sysconf(_SC_PAGESIZE));
}

static uint64_t cpu_wall_us(uint64_t* cpu) {
  rusage u = {};
  getrusage(RUSAGE_SELF, &u);
  *cpu = ((uint64_t)u.ru_utime.tv_sec + (uint64_t)u.ru_stime.tv_sec) * 1000000 + (uint64_t)u.ru_utime.tv_usec + (uint64_t)u.ru_stime.tv_usec;
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000;
}

static uint64_t s_cpu0;
static uint64_t s_wall0 = cpu_wall_us(&s_cpu0);   // start

uint32_t lx_cpu_permille() {
  uint64_t cpu, wall = cpu_wall_us(&cpu);
  const uint64_t dw = wall - s_wall0;
  const uint32_t m = dw ? (uint32_t)((cpu - s_cpu0) * 1000 / dw) : 0;
  s_cpu0 = cpu;
  s_wall0 = wall;
  return m;
}

bool lx_disk(uint64_t* used, uint64_t* total) {
  struct statvfs v;
  if (statvfs(lx_data_dir(), &v) != 0 || !v.f_blocks) return false;
  *total = (uint64_t)v.f_blocks * v.f_frsize;
  *used = (uint64_t)(v.f_blocks - v.f_bfree) * v.f_frsize;
  return true;
}

namespace {

void cpu_text(char* b, size_t cap, const Facts& f) {
  const uint32_t mhz = lx_cpu_mhz();
  snprintf(b, cap, "%s%s%u core%s", f.cpu, f.cpu[0] ? ", " : "", f.cores, f.cores == 1 ? "" : "s");
  if (mhz) snprintf(b + strlen(b), cap - strlen(b), ", %u MHz", (unsigned)mhz);
}

void proc_text(char* b, size_t cap, const Facts& f) {
  snprintf(b, cap, "pid %u", f.pid);
  if (f.threads) snprintf(b + strlen(b), cap - strlen(b), ", %u thread%s", f.threads, f.threads == 1 ? "" : "s");
  if (f.fds) snprintf(b + strlen(b), cap - strlen(b), ", %u open files", f.fds);
}

}  // namespace

void lx_info_rows(EGHttpResponse& res) {
  Facts f;
  gather(f);
  char e[3 * 128 + 1];
  auto row = [&](PGM_P key, const char* val) {
    egesc_html(e, sizeof(e), val);
    corium::WebPortal::infoRow(res, key, PSTR("%s"), e);
  };
  if (f.os[0]) row(PSTR("OS"), f.os);
  if (f.board[0]) row(PSTR("Board"), f.board);
  char b[160];
  if (f.cpu[0] || f.cores) {
    cpu_text(b, sizeof(b), f);
    row(PSTR("CPU"), b);
  }
  if (f.temp_c10 > -1000) {
    snprintf(b, sizeof(b), "%d.%d C", f.temp_c10 / 10, abs(f.temp_c10 % 10));
    row(PSTR("CPU temperature"), b);
  }
  if (f.load[0]) row(PSTR("Load"), f.load);
  proc_text(b, sizeof(b), f);
  row(PSTR("Process"), b);
  row(PSTR("Data dir"), f.data_dir);
  if (f.have_up) {
    snprintf(b, sizeof(b), "%lu d %lu h %lu m", f.up_s / 86400, f.up_s / 3600 % 24, f.up_s / 60 % 60);
    row(PSTR("Host uptime"), b);
  }
  if (f.container) row(PSTR("Container"), "yes");
}

void lx_about_json(EGJson& j) {
  Facts f;
  gather(f);
  j.str("os", f.os);
  j.str("arch", LX_ARCH);
  j.str("board", f.board);
  j.str("cpu", f.cpu);
  j.str("load", f.load);
  j.str("data", f.data_dir);
  j.uint("cores", f.cores);
  j.uint("pid", f.pid);
  j.uint("rss", lx_resident_bytes());
  j.uint("threads", f.threads);
  j.uint("fds", f.fds);
  j.uint("hostup", f.have_up ? f.up_s : 0UL);
  j.boolean("cont", f.container);
  if (f.temp_c10 > -1000) j.fixed("temp", f.temp_c10 / 10.0f, 1);
  else j.null("temp");
}

#endif
