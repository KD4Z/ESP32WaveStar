#pragma once
// HTTP page and API for configuration and remote control, on port 80 once Wi-Fi is up:
//   GET  /                the page            GET  /api/config   key=value (secrets masked)
//   POST /api/config      key=value lines     GET  /api/status   key=value
//   POST /api/cmd         name=..&arg=..      GET  /api/log      text
//   GET  /api/favorites   POST /api/favorites   the favourites list, one "node<TAB>callsign<TAB>keep<TAB>server<TAB>description<TAB>location"
//                         line per node (a POST replaces the whole list; an empty body empties it)
//   GET  /api/macros      POST /api/macros      the macro list, one "description<TAB>digits" line per macro (a POST replaces the list)
//   GET  /api/wifi        POST /api/wifi        the stored Wi-Fi networks in try order, one "ssid<TAB>pass_set<TAB>enabled" line each; a POST sends
//                         "ssid<TAB>pass<TAB>keep|clear<TAB>enabled" lines and replaces the list (see net/WifiCreds.h)
//   GET  /api/stats?node=N  that node's links and callsigns from the AllStarLink listing (202 pending: ask again; 429: wait Retry-After)
//   GET  /api/screen      raw RGB565 640x172 (tools/ppm2png.py --raw565)
// Protected by HTTP basic auth ("admin" + the web password) when a password is set. Plain HTTP: keep it on the LAN.
#include <Arduino.h>
#include <WebServer.h>

namespace web {

class Api {
 public:
  virtual ~Api() {}
  virtual String statusText() = 0;
  virtual String logText() = 0;
  virtual String configText() = 0;
  virtual bool applyConfig(const String &body, String &err) = 0;
  virtual String favoritesText() = 0;
  virtual bool applyFavorites(const String &body, String &err) = 0;
  virtual String macrosText() = 0;
  virtual bool applyMacros(const String &body, String &err) = 0;
  virtual String wifiText() = 0;
  virtual bool applyWifi(const String &body, String &err) = 0;
  virtual bool command(const String &name, const String &arg, String &reply) = 0;
  virtual const char *adminPassword() = 0;
  virtual const uint16_t *frame() = 0;
};

class WebUi {
 public:
  void begin(Api &api);
  void stop();
  void handle();
  bool running() const { return running_; }

 private:
  bool authorized();
  WebServer server_{80};
  Api *api_ = nullptr;
  bool routes_ = false, running_ = false;
};

}  // namespace web
