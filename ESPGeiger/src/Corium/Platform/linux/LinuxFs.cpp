/*
  LinuxFs.cpp - the data dir as the filesystem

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
#include "LinuxFs.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#include <vector>

namespace {

const mode_t FILE_MODE = 0600, DIR_MODE = 0700;
const size_t PATH_MAX_LEN = 1024, NAME_MAX_LEN = 200;   // room for the temp's dot and suffix in 255
const int DEPTH_MAX = 16;
const char TMP_SUFFIX[] = ".egtmp";

const int DIR_FLAGS = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;

bool ends_tmp(const char* n) {
  size_t l = strlen(n), s = sizeof(TMP_SUFFIX) - 1;
  return l >= s && !strcmp(n + l - s, TMP_SUFFIX);
}

// one part of a path: no control bytes, not too long
bool name_ok(const char* n, size_t len) {
  if (!len || len > NAME_MAX_LEN) return false;
  for (size_t i = 0; i < len; i++) {
    if ((uint8_t)n[i] < 0x20 || n[i] == 0x7f) return false;
  }
  return true;
}

// one letter
bool mode_ok(const char* mode) { return mode && mode[0] && !mode[1]; }

// splits b in place, -1 for ".." or a bad name or too deep
int split_path(char* b, const char** part, size_t* plen) {
  int n = 0;
  for (char* p = b; *p;) {
    while (*p == '/') p++;
    char* s = p;
    while (*p && *p != '/') p++;
    size_t l = (size_t)(p - s);
    if (!l || (l == 1 && s[0] == '.')) continue;
    if (!name_ok(s, l) || (l == 2 && s[0] == '.' && s[1] == '.') || n > DEPTH_MAX) return -1;
    if (*p) *p++ = 0;
    part[n] = s;
    plen[n++] = l;
  }
  return n;
}

int real_openat(void*, int dir, const char* name, int flags, mode_t mode) { return ::openat(dir, name, flags, mode); }
ssize_t real_write(void*, int fd, const void* buf, size_t n) { return ::write(fd, buf, n); }
int real_fsync(void*, int fd) { return ::fsync(fd); }
int real_renameat(void*, int od, const char* o, int nd, const char* n) { return ::renameat(od, o, nd, n); }
int real_fstatvfs(void*, int fd, struct statvfs* out) { return ::fstatvfs(fd, out); }
int real_flock(void*, int fd, int op) { return ::flock(fd, op); }

// owner must be the running user; an old dir not group or world writable
const char* root_why(const struct stat& st, bool made) {
  if (st.st_uid != geteuid()) return "the data dir is not the program's";
  if (!made && (st.st_mode & 022)) return "others can write to the data dir, use a dir of its own";
  return nullptr;
}

}   // namespace

// ---- one open file

struct LinuxFile::Impl {
  LinuxFs* fs = nullptr;
  int fd = -1;
  int dir = -1;                    // the parent, held for the rename of a "w"
  bool wr = false;                 // "w": a temp, kept at close
  bool isdir = false;
  bool ro = false;                 // "r"
  bool bad = false;
  bool done = false;
  bool res = true;
  int err = 0;
  std::string leaf, tmp;

  ~Impl() { finish(); }

  void failed(int e) {
    if (!bad) { bad = true; err = e; }
  }

  bool finish() {
    if (done) return res;
    done = true;
    // sync file, rename, sync dir
    if (wr && fd >= 0 && !bad && fs->sysSync(fd)) failed(errno);
    if (fd >= 0) ::close(fd);
    fd = -1;
    if (wr) {
      if (!bad && fs->sysRename(dir, tmp.c_str(), dir, leaf.c_str())) failed(errno);
      if (bad) {
        ::unlinkat(dir, tmp.c_str(), 0);
      } else if (fs->sysSync(dir)) {
        failed(errno);             // renamed, not known to be on disk
      }
    }
    if (dir >= 0) ::close(dir);
    dir = -1;
    res = !bad;
    return res;
  }
};

LinuxFile::operator bool() const { return _p && !_p->done && (_p->fd >= 0 || _p->isdir); }
bool LinuxFile::isDirectory() const { return _p && !_p->done && _p->isdir; }
bool LinuxFile::close() { return _p ? _p->finish() : false; }
const char* LinuxFile::name() const { return _p ? _p->leaf.c_str() : ""; }
int LinuxFile::err() const { return _p ? _p->err : 0; }

size_t LinuxFile::size() const {
  struct stat st;
  if (!*this || fstat(_p->fd, &st)) return 0;
  return (size_t)st.st_size;
}

size_t LinuxFile::position() const {
  if (!*this || _p->isdir) return 0;
  off_t o = lseek(_p->fd, 0, SEEK_CUR);
  return o < 0 ? 0 : (size_t)o;
}

int LinuxFile::available() {
  if (!*this || _p->isdir || _p->wr) return 0;
  size_t s = size(), p = position();
  return s > p ? (int)(s - p) : 0;
}

int LinuxFile::read(uint8_t* buf, size_t n) {
  if (!*this || _p->isdir || _p->wr || !n) return -1;
  for (;;) {
    ssize_t r = ::read(_p->fd, buf, n);
    if (r < 0 && errno == EINTR) continue;
    return (int)r;
  }
}

int LinuxFile::read() {
  uint8_t c;
  return read(&c, 1) == 1 ? c : -1;
}

int LinuxFile::peek() {
  uint8_t c;
  if (!*this || _p->isdir || _p->wr) return -1;
  ssize_t r = pread(_p->fd, &c, 1, (off_t)position());
  return r == 1 ? c : -1;
}

size_t LinuxFile::readBytesUntil(char end, char* buf, size_t n) {
  size_t i = 0;
  while (i < n) {
    int c = read();
    if (c < 0 || c == (uint8_t)end) break;
    buf[i++] = (char)c;
  }
  return i;
}

bool LinuxFile::seek(uint32_t pos) {
  return *this && !_p->isdir && lseek(_p->fd, (off_t)pos, SEEK_SET) >= 0;
}

bool LinuxFile::truncate(uint32_t size) {
  if (!*this || !_p->wr) return false;
  if (!ftruncate(_p->fd, (off_t)size)) return true;
  _p->failed(errno);
  return false;
}

void LinuxFile::flush() {
  if (*this && !_p->isdir && (_p->wr || _p->fd >= 0) && _p->fs->sysSync(_p->fd)) _p->failed(errno);
}

size_t LinuxFile::write(const uint8_t* buf, size_t n) {
  if (!*this || _p->isdir || _p->ro || _p->bad) return 0;
  size_t done = 0;
  while (done < n) {
    ssize_t r = _p->fs->sysWrite(_p->fd, buf + done, n - done);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) {
      _p->failed(r < 0 ? errno : EIO);
      break;
    }
    done += (size_t)r;
  }
  return done;
}

// ---- the dir

void LinuxFs::say(const char* fmt, ...) {
  if (!_log) return;
  char m[240];
  va_list a;
  va_start(a, fmt);
  vsnprintf(m, sizeof(m), fmt, a);
  va_end(a);
  _log(_user, m);
}

void LinuxFs::source(const Sys& s) {
  _sys.user = s.user;
  if (s.openat) _sys.openat = s.openat;
  if (s.write) _sys.write = s.write;
  if (s.fsync) _sys.fsync = s.fsync;
  if (s.renameat) _sys.renameat = s.renameat;
  if (s.fstatvfs) _sys.fstatvfs = s.fstatvfs;
  if (s.flock) _sys.flock = s.flock;
}

int LinuxFs::sysOpen(int dir, const char* name, int flags, mode_t mode) {
  return (_sys.openat ? _sys.openat : real_openat)(_sys.user, dir, name, flags, mode);
}

ssize_t LinuxFs::sysWrite(int fd, const void* buf, size_t n) {
  return (_sys.write ? _sys.write : real_write)(_sys.user, fd, buf, n);
}

int LinuxFs::sysSync(int fd) {
  return (_sys.fsync ? _sys.fsync : real_fsync)(_sys.user, fd);
}

int LinuxFs::sysRename(int od, const char* o, int nd, const char* n) {
  return (_sys.renameat ? _sys.renameat : real_renameat)(_sys.user, od, o, nd, n);
}

int LinuxFs::sysLock(int fd) {
  return (_sys.flock ? _sys.flock : real_flock)(_sys.user, fd, LOCK_EX | LOCK_NB);
}

// all, else temp files only; false if it stays
bool LinuxFs::wipeEntry(int dir, const char* nm, bool all, int depth, int* n) {
  struct stat st;
  if (fstatat(dir, nm, &st, AT_SYMLINK_NOFOLLOW)) return false;
  bool ok = true;
  if (S_ISDIR(st.st_mode)) {
    int sub = openat(dir, nm, DIR_FLAGS);
    if (sub < 0) return false;
    ok = wipe(sub, all, depth + 1, n);
    ::close(sub);
    if (all && unlinkat(dir, nm, AT_REMOVEDIR)) ok = false;
    else if (all) (*n)++;
  } else if (all || (S_ISREG(st.st_mode) && ends_tmp(nm))) {
    if (unlinkat(dir, nm, 0)) ok = false;
    else (*n)++;
  }
  return ok;
}

// everything below dir, or just temps
bool LinuxFs::wipe(int dir, bool all, int depth, int* n) {
  if (depth > DEPTH_MAX) return false;
  int dfd = dup(dir);
  if (dfd < 0) return false;
  DIR* d = fdopendir(dfd);
  if (!d) { ::close(dfd); return false; }
  rewinddir(d);                         // the dup shares its offset with dir
  std::vector<std::string> all_names;   // read first, readdir can skip entries if the dir changes
  while (dirent* e = readdir(d)) all_names.push_back(e->d_name);
  closedir(d);
  bool ok = true;
  for (const std::string& s : all_names) {
    const char* nm = s.c_str();
    if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue;
    if (!wipeEntry(dir, nm, all, depth, n)) ok = false;
  }
  return ok;
}

// made if missing, -1 if it can't be
int LinuxFs::openRoot(const char* root, bool* made) {
  int fd = ::open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);   // root may be a link
  if (fd < 0 && errno == ENOENT) {
    if (::mkdir(root, DIR_MODE)) {
      if (errno != EEXIST) {
        int e = errno;
        say("fs: %s: can't make the data dir (%s)", root, strerror(e));
        fail(e);
        return -1;
      }
    } else {
      *made = true;
    }
    fd = ::open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  }
  if (fd < 0) {
    int e = errno;
    say("fs: %s: can't open the data dir (%s)", root, strerror(e));
    fail(e);
  }
  return fd;
}

bool LinuxFs::begin(const char* root) {
  end();
  if (!root || !*root) return fail(EINVAL);
  bool made = false;
  int fd = openRoot(root, &made);
  if (fd < 0) return false;
  struct stat st = {};
  const char* why = fstat(fd, &st) ? "can't read the data dir" : root_why(st, made);
  if (why) {
    say("fs: %s: %s (mode %03o)", root, why, (unsigned)(st.st_mode & 0777));
    ::close(fd);
    return fail(EPERM);
  }
  // only a dir made here gets 0700, an old one keeps its mode
  if (made && (st.st_mode & 0777) != DIR_MODE && fchmod(fd, DIR_MODE)) {
    int e = errno;
    say("fs: %s: can't make the data dir private (%s)", root, strerror(e));
    ::close(fd);
    return fail(e);
  }
  // held till end(), a second copy would wipe the first's temp
  // no lock on nfs: said, goes on
  if (sysLock(fd)) {
    int e = errno;
    if (e == EWOULDBLOCK) {
      say("fs: %s: already running on this data dir", root);
      ::close(fd);
      return fail(e);
    }
    say("fs: %s: can't lock the data dir (%s), going on unlocked", root, strerror(e));
  }
  _root = fd;
  _path = root;
  int n = 0;
  wipe(_root, false, 0, &n);
  if (n) say("fs: %d stale temp file%s removed", n, n == 1 ? "" : "s");
  return true;
}

void LinuxFs::end() {
  if (_root >= 0) ::close(_root);
  _root = -1;
}

bool LinuxFs::format() {
  if (_root < 0) return fail(ENODEV);
  int n = 0;
  if (!wipe(_root, true, 0, &n)) return fail(EIO);
  return true;
}

// dir of the last part (new fd, caller closes) and the part; -1 if refused
// no links followed
int LinuxFs::parent(const char* path, char* leaf, size_t cap) {
  if (_root < 0) { _err = ENODEV; return -1; }
  if (!path || strlen(path) > PATH_MAX_LEN || cap <= NAME_MAX_LEN) { _err = EINVAL; return -1; }
  char b[PATH_MAX_LEN + 1];
  snprintf(b, sizeof(b), "%s", path);
  const char* part[DEPTH_MAX + 1];
  size_t plen[DEPTH_MAX + 1];
  const int n = split_path(b, part, plen);
  if (n < 0 || (n && ends_tmp(part[n - 1]))) { _err = EINVAL; return -1; }
  leaf[0] = 0;
  int cur = dup(_root);
  if (cur < 0) { _err = errno; return -1; }
  for (int i = 0; i < n; i++) {
    if (i == n - 1) {
      memcpy(leaf, part[i], plen[i] + 1);
      break;
    }
    int next = openat(cur, part[i], DIR_FLAGS);
    int e = errno;
    ::close(cur);
    if (next < 0) { _err = e; return -1; }
    cur = next;
  }
  return cur;
}

bool LinuxFs::exists(const char* path) {
  char leaf[NAME_MAX_LEN + 2];
  int d = parent(path, leaf, sizeof(leaf));
  if (d < 0) return false;
  bool r = true;
  if (leaf[0]) {
    struct stat st;
    r = !fstatat(d, leaf, &st, AT_SYMLINK_NOFOLLOW) && (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode));
    if (!r) _err = ENOENT;
  }
  ::close(d);
  return r;
}

bool LinuxFs::mkdir(const char* path) {
  char leaf[NAME_MAX_LEN + 2];
  int d = parent(path, leaf, sizeof(leaf));
  if (d < 0) return false;
  bool r = false;
  if (!leaf[0]) {
    r = true;                      // the root
  } else if (!mkdirat(d, leaf, DIR_MODE)) {
    int nd = openat(d, leaf, DIR_FLAGS);   // umask only takes bits away
    if (nd >= 0) {
      r = !fchmod(nd, DIR_MODE) && !sysSync(nd) && !sysSync(d);
      ::close(nd);
    }
    if (!r) _err = errno;
  } else if (errno == EEXIST) {
    struct stat st;
    r = !fstatat(d, leaf, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode);
    if (!r) _err = EEXIST;
  } else {
    _err = errno;
  }
  ::close(d);
  return r;
}

bool LinuxFs::remove(const char* path) {
  char leaf[NAME_MAX_LEN + 2];
  int d = parent(path, leaf, sizeof(leaf));
  if (d < 0) return false;
  bool r = false;
  struct stat st;
  if (!leaf[0]) {
    _err = EPERM;                  // not the root
  } else if (fstatat(d, leaf, &st, AT_SYMLINK_NOFOLLOW) || (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))) {
    _err = ENOENT;
  } else if (unlinkat(d, leaf, S_ISDIR(st.st_mode) ? AT_REMOVEDIR : 0)) {
    _err = errno;
  } else {
    r = !sysSync(d);
    if (!r) _err = errno;
  }
  ::close(d);
  return r;
}

bool LinuxFs::rename(const char* from, const char* to) {
  char lf[NAME_MAX_LEN + 2], lt[NAME_MAX_LEN + 2];
  int a = parent(from, lf, sizeof(lf));
  if (a < 0) return false;
  int b = parent(to, lt, sizeof(lt));
  if (b < 0) { ::close(a); return false; }
  bool r = false;
  struct stat st;
  if (!lf[0] || !lt[0]) {
    _err = EPERM;
  } else if (fstatat(a, lf, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) {
    _err = ENOENT;
  } else if (!fstatat(b, lt, &st, AT_SYMLINK_NOFOLLOW) && !S_ISREG(st.st_mode)) {
    _err = EEXIST;                 // a dir or a link there
  } else if (sysRename(a, lf, b, lt)) {
    _err = errno;
  } else {
    r = !sysSync(b) && !sysSync(a);
    if (!r) _err = errno;
  }
  ::close(a);
  ::close(b);
  return r;
}

// these close d, but a "w" keeps it for the rename
int LinuxFs::openRead(int d, const char* leaf, LinuxFile::Impl& p) {
  p.ro = true;
  int fd = leaf[0] ? sysOpen(d, leaf, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0) : dup(_root);   // never blocks on a fifo
  struct stat st;
  if (fd < 0) _err = errno;
  else if (fstat(fd, &st) || (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))) { _err = EINVAL; ::close(fd); fd = -1; }
  else p.isdir = S_ISDIR(st.st_mode);
  ::close(d);
  return fd;
}

int LinuxFs::openAppend(int d, const char* leaf) {
  int fd = sysOpen(d, leaf, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, FILE_MODE);
  struct stat st;
  if (fd < 0) _err = errno;
  else if (fstat(fd, &st) || !S_ISREG(st.st_mode) || fchmod(fd, FILE_MODE)) { _err = EINVAL; ::close(fd); fd = -1; }
  ::close(d);
  return fd;
}

int LinuxFs::openWrite(int d, LinuxFile::Impl& p) {
  p.tmp = std::string(".") + p.leaf + TMP_SUFFIX;
  int fd = -1;
  struct stat st;
  if (!fstatat(d, p.leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) && !S_ISREG(st.st_mode)) {
    _err = EISDIR;               // a dir or a link stays
  } else {
    fd = sysOpen(d, p.tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, FILE_MODE);
    if (fd < 0) _err = errno;
    else if (fchmod(fd, FILE_MODE)) {   // umask only takes bits away
      _err = errno;
      ::close(fd);
      unlinkat(d, p.tmp.c_str(), 0);
      fd = -1;
    }
  }
  if (fd >= 0) { p.wr = true; p.dir = d; } else ::close(d);
  return fd;
}

LinuxFile LinuxFs::open(const char* path, const char* mode) {
  LinuxFile f;
  if (!mode_ok(mode)) { _err = EINVAL; return f; }
  char leaf[NAME_MAX_LEN + 2];
  int d = parent(path, leaf, sizeof(leaf));
  if (d < 0) return f;
  auto p = std::make_shared<LinuxFile::Impl>();
  p->fs = this;
  p->leaf = leaf;
  int fd = -1;
  if (mode[0] == 'r') {
    fd = openRead(d, leaf, *p);
  } else if (mode[0] == 'a' && leaf[0]) {
    fd = openAppend(d, leaf);
  } else if (mode[0] == 'w' && leaf[0]) {
    fd = openWrite(d, *p);
  } else {
    _err = EINVAL;
    ::close(d);
  }
  if (fd < 0) return f;
  p->fd = fd;
  f._p = p;
  return f;
}

bool LinuxFs::writeFile(const char* path, const void* buf, size_t len) {
  LinuxFile f = open(path, "w");
  if (!f) return false;
  bool w = f.write((const uint8_t*)buf, len) == len;
  bool c = f.close();
  if (!(w && c)) _err = f.err() ? f.err() : EIO;
  return w && c;
}

bool LinuxFs::space(uint64_t* total, uint64_t* avail) {
  if (_root < 0) return fail(ENODEV);
  struct statvfs v;
  if ((_sys.fstatvfs ? _sys.fstatvfs : real_fstatvfs)(_sys.user, _root, &v)) return fail(errno);
  if (total) *total = (uint64_t)v.f_blocks * v.f_frsize;
  if (avail) *avail = (uint64_t)v.f_bavail * v.f_frsize;
  return true;
}

#endif
