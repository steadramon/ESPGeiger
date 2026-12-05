/*
  LinuxGpio.cpp - one GPIO line of a gpiochip as an edge source (LinuxGpio.h)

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

#include "LinuxGpio.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <errno.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#endif

uint64_t LinuxGpio::nowNs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

#ifdef __linux__

namespace {

struct ChipInfo {
  std::string path, name, label;
  unsigned lines = 0;
};

bool chip_info(const std::string& path, ChipInfo* out) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  gpiochip_info i = {};
  const bool ok = ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &i) == 0;
  ::close(fd);
  if (!ok) return false;
  out->path = path;
  out->name = i.name;
  out->label = i.label;
  out->lines = i.lines;
  return true;
}

// natural order, 2 before 10
size_t list_chips(ChipInfo* c, size_t max) {
  size_t n = 0;
  for (unsigned k = 0; k < 64 && n < max; k++) {
    char p[32];
    snprintf(p, sizeof(p), "/dev/gpiochip%u", k);
    if (chip_info(p, &c[n])) n++;
  }
  return n;
}

bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

// rp1 on a Pi 5, bcm on the others, else the first
const ChipInfo* pick_default(const ChipInfo* all, size_t n) {
  const ChipInfo* use = nullptr;
  for (size_t i = 0; i < n && !use; i++) if (has(all[i].label, "rp1")) use = &all[i];
  for (size_t i = 0; i < n && !use; i++) if (has(all[i].label, "bcm2")) use = &all[i];
  return use ? use : &all[0];
}

bool all_digits(const std::string& s) { return s.find_first_not_of("0123456789") == std::string::npos; }

// "4", "gpiochip4", a /dev path or the chip's name
const ChipInfo* by_name(const ChipInfo* all, size_t n, const std::string& spec) {
  char want[32] = {};
  const bool digits = all_digits(spec);
  if (digits) snprintf(want, sizeof(want), "/dev/gpiochip%s", spec.c_str());
  for (size_t i = 0; i < n; i++) {
    if (all[i].path == spec || all[i].name == spec || (digits && all[i].path == want)) return &all[i];
  }
  return nullptr;
}

const ChipInfo* pick_named(const ChipInfo* all, size_t n, const std::string& spec) {
  if (const ChipInfo* c = by_name(all, n, spec)) return c;
  if (all_digits(spec)) return nullptr;
  for (size_t i = 0; i < n; i++) if (has(all[i].label, spec.c_str())) return &all[i];
  return nullptr;
}

const ChipInfo* pick_chip(const ChipInfo* all, size_t n, const std::string& spec) {
  return spec.empty() ? pick_default(all, n) : pick_named(all, n, spec);
}

uint64_t line_flags(LinuxGpio::Edge edge, LinuxGpio::Bias bias) {
  uint64_t f = GPIO_V2_LINE_FLAG_INPUT;
  if (edge != LinuxGpio::RISE) f |= GPIO_V2_LINE_FLAG_EDGE_FALLING;
  if (edge != LinuxGpio::FALL) f |= GPIO_V2_LINE_FLAG_EDGE_RISING;
  if (bias == LinuxGpio::UP) f |= GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
  if (bias == LinuxGpio::DOWN) f |= GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
  return f;
}

// the line's fd, or -1 and why
int request_line(const ChipInfo& c, unsigned line, uint64_t flags, unsigned buffer, std::string* why) {
  const int cfd = ::open(c.path.c_str(), O_RDONLY | O_CLOEXEC);
  if (cfd < 0) {
    *why = std::string("can't open ") + c.path + ": " + strerror(errno);
    return -1;
  }
  gpio_v2_line_request req = {};
  req.offsets[0] = line;
  req.num_lines = 1;
  snprintf(req.consumer, sizeof(req.consumer), "espgeiger");
  req.event_buffer_size = buffer;
  req.config.flags = flags;
  const int rc = ioctl(cfd, GPIO_V2_GET_LINE_IOCTL, &req);
  const int err = errno;
  ::close(cfd);
  if (rc < 0) {
    *why = std::string("line ") + std::to_string(line) + " of " + c.name + ": " + strerror(err) + (err == EBUSY ? " (another program holds it)" : "");
    return -1;
  }
  return req.fd;
}

}  // namespace

bool LinuxGpio::open(const char* chip, unsigned line, Edge edge, Bias bias, std::string* why, unsigned buffer) {
  return request(chip, line, line_flags(edge, bias), buffer, why);
}

// starts low
bool LinuxGpio::openOut(const char* chip, unsigned line, std::string* why) {
  return request(chip, line, GPIO_V2_LINE_FLAG_OUTPUT, 0, why);
}

bool LinuxGpio::set(bool high) {
  if (_fd < 0) return false;
  gpio_v2_line_values v = {};
  v.bits = high ? 1 : 0;
  v.mask = 1;
  return ioctl(_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v) == 0;
}

bool LinuxGpio::request(const char* chip, unsigned line, uint64_t flags, unsigned buffer, std::string* why) {
  close();
  auto fail = [&](const std::string& m) {
    if (why) *why = m;
    return false;
  };
  ChipInfo all[64];
  const size_t n = list_chips(all, 64);
  if (!n) return fail("no GPIO chip on this host (/dev/gpiochip*)");
  const std::string spec = chip ? chip : "";
  const ChipInfo* use = pick_chip(all, n, spec);
  if (!use) return fail("no GPIO chip matches \"" + spec + "\"");
  if (line >= use->lines) return fail(use->name + " has " + std::to_string(use->lines) + " lines, no line " + std::to_string(line));
  std::string m;
  _fd = request_line(*use, line, flags, buffer, &m);
  if (_fd < 0) return fail(m);
  fcntl(_fd, F_SETFL, fcntl(_fd, F_GETFL) | O_NONBLOCK);
  _lost = 0;
  _seq = 0;
  _chip = use->name + " (" + use->label + ")";
  return true;
}

void LinuxGpio::close() {
  if (_fd >= 0) ::close(_fd);
  _fd = -1;
}

size_t LinuxGpio::read(Event* out, size_t max) {
  if (_fd < 0 || !max) return 0;
  size_t got = 0;
  gpio_v2_line_event ev[32];
  while (got < max) {
    const size_t want = max - got < 32 ? max - got : 32;
    const ssize_t r = ::read(_fd, ev, want * sizeof(ev[0]));
    if (r <= 0) break;   // EAGAIN: drained
    const size_t k = (size_t)r / sizeof(ev[0]);
    for (size_t i = 0; i < k; i++) {
      if (ev[i].line_seqno > _seq + 1) _lost += ev[i].line_seqno - _seq - 1;   // kernel buffer was full, seqno starts at 1
      _seq = ev[i].line_seqno;
      out[got].ns = ev[i].timestamp_ns;
      out[got].rising = ev[i].id == GPIO_V2_LINE_EVENT_RISING_EDGE;
      got++;
    }
    if (k < want) break;
  }
  return got;
}

#else   // not Linux: a development host with no GPIO

bool LinuxGpio::open(const char*, unsigned, Edge, Bias, std::string* why, unsigned) {
  if (why) *why = "GPIO needs Linux";
  return false;
}
bool LinuxGpio::openOut(const char*, unsigned, std::string* why) {
  if (why) *why = "GPIO needs Linux";
  return false;
}
bool LinuxGpio::set(bool) { return false; }
void LinuxGpio::close() {}
size_t LinuxGpio::read(Event*, size_t) { return 0; }

#endif

#endif
