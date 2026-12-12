/*
  LinuxFs.h - the data dir as the filesystem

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
#ifndef CORIUM_LINUX_FS_H
#define CORIUM_LINUX_FS_H
#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>

class LinuxFs;

// "w" writes a hidden temp; close() syncs, renames, syncs the dir
// a failed write: close() drops the temp, old file stays
// copies share the file
class LinuxFile {
  public:
    LinuxFile() {}
    operator bool() const;
    bool isDirectory() const;
    bool close();                                  // false: nothing of this write is kept
    const char* name() const;                      // the last part of the path
    size_t size() const;
    size_t position() const;
    int available();
    int read();
    int read(uint8_t* buf, size_t n);
    int peek();
    size_t readBytes(char* buf, size_t n) { int r = read((uint8_t*)buf, n); return r > 0 ? (size_t)r : 0; }
    size_t readBytesUntil(char end, char* buf, size_t n);
    bool seek(uint32_t pos);
    bool truncate(uint32_t size);
    void flush();
    size_t write(uint8_t c) { return write(&c, 1); }
    size_t write(const uint8_t* buf, size_t n);    // less than n: it failed, and stays failed
    int err() const;                               // errno of the first failure, 0 none

  private:
    friend class LinuxFs;
    struct Impl;
    std::shared_ptr<Impl> _p;
};

class LinuxFs {
  public:
    using Log = void (*)(void* user, const char* msg);                    // one line, no newline

    // null = the real call, tests swap them
    struct Sys {
      void* user = nullptr;
      int (*openat)(void* user, int dir, const char* name, int flags, mode_t mode) = nullptr;
      ssize_t (*write)(void* user, int fd, const void* buf, size_t n) = nullptr;
      int (*fsync)(void* user, int fd) = nullptr;
      int (*renameat)(void* user, int odir, const char* o, int ndir, const char* n) = nullptr;
      int (*fstatvfs)(void* user, int fd, struct statvfs* out) = nullptr;
      int (*flock)(void* user, int fd, int op) = nullptr;
    };

    LinuxFs() {}
    ~LinuxFs() { end(); }
    LinuxFs(const LinuxFs&) = delete;
    LinuxFs& operator=(const LinuxFs&) = delete;

    void hooks(void* user, Log log) { _user = user; _log = log; }
    void source(const Sys& s);

    // made 0700 if missing; old dir must be the user's, not group or world writable
    // second copy refused (EWOULDBLOCK) before anything is touched; stale temps removed
    [[nodiscard]] bool begin(const char* root);
    void end();                                    // files still open must be closed first
    bool mounted() const { return _root >= 0; }
    // wipes the contents, not the dir; mounted only
    [[nodiscard]] bool format();

    // paths sit under root; "..", bad characters, symlinks and *.egtmp refused
    bool exists(const char* path);
    bool mkdir(const char* path);                  // true also when it is a dir already
    [[nodiscard]] bool remove(const char* path);   // a file, or an empty dir; true = gone by this call
    [[nodiscard]] bool rename(const char* from, const char* to);   // a file over a file, replaced whole
    LinuxFile open(const char* path, const char* mode);   // "r" file or dir, "w" whole-or-nothing, "a" append
    [[nodiscard]] bool writeFile(const char* path, const void* buf, size_t len);   // open "w", write, close

    bool space(uint64_t* total, uint64_t* avail);  // bytes, what a normal user can still write
    int err() const { return _err; }               // errno of the last failure

  private:
    friend class LinuxFile;
    friend struct LinuxFile::Impl;
    void say(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    bool fail(int e) { _err = e; return false; }
    int openRoot(const char* root, bool* made);
    int parent(const char* path, char* leaf, size_t cap);
    bool wipe(int dir, bool all, int depth, int* n);
    bool wipeEntry(int dir, const char* nm, bool all, int depth, int* n);
    int openRead(int d, const char* leaf, LinuxFile::Impl& p);
    int openAppend(int d, const char* leaf);
    int openWrite(int d, LinuxFile::Impl& p);
    int sysOpen(int dir, const char* name, int flags, mode_t mode);
    ssize_t sysWrite(int fd, const void* buf, size_t n);
    int sysSync(int fd);
    int sysRename(int od, const char* o, int nd, const char* n);
    int sysLock(int fd);

    void* _user = nullptr;
    Log _log = nullptr;
    Sys _sys;
    int _root = -1;
    int _err = 0;
    std::string _path;
};

#endif
