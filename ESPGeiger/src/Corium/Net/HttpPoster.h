/*
  HttpPoster.h - periodic HTTP upload, shared by the output modules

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
#ifndef CORIUM_HTTPPOSTER_H
#define CORIUM_HTTPPOSTER_H

#include <Arduino.h>
#include "App/AppConfig.h"
#include "Corium/Module/Module.h"
#include "Corium/Net/HttpDriver.h"
#include "Corium/Net/SendSlot.h"
#include "Corium/Util/Attr.h"

#ifndef CORIUM_HTTPPOSTER_URL_MAX
#define CORIUM_HTTPPOSTER_URL_MAX 256
#endif
#ifndef CORIUM_HTTPPOSTER_REPLY_MAX
#define CORIUM_HTTPPOSTER_REPLY_MAX 128
#endif
// Memory misses in a row before the poster backs off, each is only a slot lost
#ifndef POSTER_OOM_MAX
#define POSTER_OOM_MAX 3
#endif
namespace corium {

// One request at a time
class HttpPoster : public Sender {
  public:
    bool requiresWifi() override { return true; }
    static constexpr uint16_t LOOP_MS = 500;
    void begin() override;   // claims its second, on or off
    void loop(unsigned long now) override;
    size_t statusJson(char* buf, size_t cap) override;
    void onPrefsLoaded() override;   // on/off comes from the group's enableKey
    void onPrefsSaved() override;
    HttpDriver request{this};
    // Set by the app. true = no new posts, replies are still taken
    static bool (*hold)();

  protected:
    // body is null for GET, else malloc'd and post() frees it
    virtual bool prepare(char* url, size_t cap, const char** body) = 0;
    // true = a good send
    virtual bool interpret(const char* reply) = 0;
    virtual const char* logTag() = 0;
    virtual const char* statusKey() { return name(); }
    virtual const char* method() const { return "GET"; }
    virtual uint16_t timeoutS() const { return 30; }
    virtual size_t replyCap() const { return 64; }   // reply bytes kept, REPLY_CAP max
    // Any other code is logged as an error
    virtual bool okCode(int code) const { return code == 200; }
    // Type of the body, also sent as Accept
    virtual PGM_P contentType() const { return nullptr; }
    // More headers, they must last till prepare runs again
    virtual uint8_t headers(const HttpHeader** h) { (void)h; return 0; }

    void setEnabled(bool on);
    uint16_t setIntervalS(int s);
    // n is what snprintf returned
    bool urlFits(int n, size_t cap);
    // true = empty, logged once
    CORIUM_NODISCARD bool unset(const char* v, PGM_P label);

    uint32_t _ping_ms = 0;   // when the next send is due, 0 = not set
    uint32_t _off =SendSlot::UNSET;   // ms into the interval it sends at
    uint32_t _every_ms = 0;
    bool _send_enabled = false;
    bool _again = false;   // set in prepare, the next post goes when this reply is in

  private:
    static constexpr size_t URL_CAP = CORIUM_HTTPPOSTER_URL_MAX;
    static constexpr size_t REPLY_CAP = CORIUM_HTTPPOSTER_REPLY_MAX;
    bool _told = false;   // Logged once until the prefs change
    uint8_t _fails = 0;   // fails in a row
    uint8_t _skip = 0;    // slots left to sit out
    uint8_t _oom = 0;     // memory misses in a row
    void result(bool ok);
    void backoff(bool ok);
    bool slot_due(unsigned long now);
    void post();
    void send(const char* url, const char* body);
    bool take_reply();
};

}  // namespace corium

#endif
