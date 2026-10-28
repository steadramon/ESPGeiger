/*
  Updater.h - the Update object on a host with no flash to write: begin() says no, the page refuses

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
#ifndef CORIUM_LINUX_UPDATER_H
#define CORIUM_LINUX_UPDATER_H
#include <stddef.h>
#include <stdint.h>
#include <functional>

#define UPDATE_ERROR_OK                 (0)
#define UPDATE_ERROR_WRITE              (1)
#define UPDATE_ERROR_ERASE              (2)
#define UPDATE_ERROR_READ               (3)
#define UPDATE_ERROR_SPACE              (4)
#define UPDATE_ERROR_SIZE               (5)
#define UPDATE_ERROR_STREAM             (6)
#define UPDATE_ERROR_MD5                (7)
#define UPDATE_ERROR_FLASH_CONFIG       (8)
#define UPDATE_ERROR_NEW_FLASH_CONFIG   (9)
#define UPDATE_ERROR_MAGIC_BYTE         (10)
#define UPDATE_ERROR_BOOTSTRAP          (11)
#define UPDATE_ERROR_SIGN               (12)
#define UPDATE_ERROR_NO_DATA            (13)
#define UPDATE_ERROR_OOM                (14)

#define U_FLASH   0
#define U_FS      100

// no flash, begin() fails
class UpdaterClass {
public:
  using THandlerFunction_Progress = std::function<void(size_t, size_t)>;
  bool begin(size_t, int = U_FLASH, int = -1, uint8_t = 0) { _err = UPDATE_ERROR_BOOTSTRAP; return false; }
  size_t write(uint8_t*, size_t) { return 0; }
  bool end(bool = false) { return false; }
  uint8_t getError() { return _err; }
  void clearError() { _err = UPDATE_ERROR_OK; }
  bool hasError() { return _err != UPDATE_ERROR_OK; }
  bool isRunning() { return false; }
  bool isFinished() { return false; }
  size_t size() { return 0; }
  size_t progress() { return 0; }
  size_t remaining() { return 0; }
  void onProgress(THandlerFunction_Progress) {}
  void runAsync(bool) {}
private:
  uint8_t _err = UPDATE_ERROR_OK;
};

inline UpdaterClass Update;

#endif
