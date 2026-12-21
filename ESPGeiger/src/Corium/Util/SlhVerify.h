/*
  SlhVerify - SLH-DSA-SHA2-128s signature check (FIPS 205, pure mode), verify only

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

#ifndef CORIUM_SLHVERIFY_H
#define CORIUM_SLHVERIFY_H

#include <stddef.h>
#include <stdint.h>
#include "Corium/Util/Attr.h"

namespace corium {

struct SlhSt;   // the run, on the heap

// begin, feed in any split, one final. Bad stays bad until the next begin
class SlhVerify {
 public:
  static const size_t PUB_LEN = 32;     // PK.seed || PK.root
  static const size_t SIG_LEN = 7856;
  static const size_t CTX_MAX = 255;
  static const size_t MSG_MAX = 8192;

  SlhVerify() : s_(nullptr), st_(IDLE) {}
  ~SlhVerify() { drop(); }
  SlhVerify(const SlhVerify&) = delete;
  SlhVerify& operator=(const SlhVerify&) = delete;

  // ctx and msg stay as they are until final. false = refused, bad now
  CORIUM_NODISCARD bool begin(const uint8_t* pub, const uint8_t* ctx, size_t ctxLen,
                              const uint8_t* msg, size_t msgLen, size_t sigLen);
  // Bytes taken, one unit of work a call at most. Loop until none are left
  CORIUM_NODISCARD size_t feed(const uint8_t* d, size_t len);
  // true = all SIG_LEN bytes and a good signature. Heap is gone after
  CORIUM_NODISCARD bool final();
  void abort() { drop(); st_ = IDLE; }

 private:
  enum : uint8_t { IDLE, RUN, BAD, DONE };
  void drop();
  void bad();
  SlhSt* s_;
  uint8_t st_;
};

}  // namespace corium

#endif
