/*
  UpdateWriter.h - the firmware writer of the Update page, for a download that has no upload.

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
#ifndef CORIUM_UPDATEWRITER_H
#define CORIUM_UPDATEWRITER_H

#include <stddef.h>
#include <stdint.h>
#include <pgmspace.h>
#include "App/AppConfig.h"
#include "Corium/Util/Attr.h"

#if CORIUM_FW_UPDATE

namespace corium {
namespace UpdateWriter {

// upload's checks all apply: entry point, env tag, length, last byte held back
// a failed put leaves it open, drop() closes
PGM_P begin(size_t size);   // nullptr = open, else why not
CORIUM_NODISCARD bool put(const uint8_t* p, size_t n);   // false = failed, why() says
CORIUM_NODISCARD bool done();   // all in and checked, commit, restart asked. false = failed
void drop();   // stop here, nothing commits
PGM_P why();

}
}  // namespace corium

#endif
#endif
