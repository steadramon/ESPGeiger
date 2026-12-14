/*
  FwPage.h - the firmware offer on the Update page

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

#ifndef CORIUM_FWPAGE_H
#define CORIUM_FWPAGE_H

#include "App/AppConfig.h"

#if CORIUM_FW_UPDATE

class EGHttpResponse;

namespace corium {
void sendFwPage(EGHttpResponse& res);
void fwPageOpened();   // the Update page opened, a check may be due
}

#endif
#endif
