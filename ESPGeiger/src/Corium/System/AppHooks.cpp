/*
  AppHooks.cpp - Corium's empty hooks, an app's own replace them.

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
#include <Arduino.h>
#include "Corium/System/AppHooks.h"

#define APP_HOOK __attribute__((weak))

APP_HOOK const corium::MenuEntry* corium::AppHooks::menu() { return nullptr; }
APP_HOOK void corium::AppHooks::routes(EGHttpServer&) {}
APP_HOOK void corium::AppHooks::statusRows(EGHttpResponse&) {}
APP_HOOK void corium::AppHooks::infoRows(EGHttpResponse&) {}
APP_HOOK void corium::AppHooks::rowTail(const char*, const char*, EGHttpResponse&) {}
APP_HOOK void corium::AppHooks::aboutJson(EGJson&) {}
APP_HOOK void corium::AppHooks::metrics(EGHttpResponse&, const char*) {}
APP_HOOK void corium::AppHooks::onCrash() {}
#ifdef APP_SETUP_CODE
APP_HOOK bool corium::AppHooks::setupCode(SetupScreen, const char*, const char*) { return false; }
#endif

APP_HOOK extern const char APP_CSS[] PROGMEM = "";
APP_HOOK extern const char APP_THEME_JS[] PROGMEM = "";
