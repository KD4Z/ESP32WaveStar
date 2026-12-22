#include "WebUi.h"
#include "WebPage.h"
#include "StatsProxy.h"
#include "Favorites.h"

namespace web {

bool WebUi::authorized()
{
  const char *pw = api_->adminPassword();
  if (!pw[0]) return true;
  if (server_.authenticate("admin", pw)) return true;
  server_.requestAuthentication(BASIC_AUTH, "ESPWaveStar");
  return false;
}

void WebUi::begin(Api &api)
{
  api_ = &api;
  if (!routes_) {
    routes_ = true;
    server_.on("/", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send_P(200, "text/html", WEB_PAGE);
    });
    server_.on("/api/config", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send(200, "text/plain", api_->configText());
    });
    server_.on("/api/config", HTTP_POST, [this]() {
      if (!authorized()) return;
      // The page posts text/plain (body in "plain"); a form post (curl -d) arrives as named arguments: accept both,
      // and never answer "ok" to a request that carried nothing.
      String body = server_.arg("plain");
      if (!body.length())
        for (int i = 0; i < server_.args(); i++) body += server_.argName(i) + "=" + server_.arg(i) + "\n";
      if (!body.length()) return server_.send(400, "text/plain", "empty request: send key=value lines");
      String err;
      if (api_->applyConfig(body, err)) server_.send(200, "text/plain", "ok");
      else server_.send(400, "text/plain", err);
    });
    server_.on("/api/favorites", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send(200, "text/plain", api_->favoritesText());
    });
    server_.on("/api/favorites", HTTP_POST, [this]() {
      if (!authorized()) return;
      String body = server_.arg("plain");  // empty = an empty list
      String err;
      if (api_->applyFavorites(body, err)) server_.send(200, "text/plain", err.length() ? err : String("ok"));
      else server_.send(400, "text/plain", err);
    });
    server_.on("/api/macros", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send(200, "text/plain", api_->macrosText());
    });
    server_.on("/api/macros", HTTP_POST, [this]() {
      if (!authorized()) return;
      String body = server_.arg("plain");  // empty = an empty list
      String err;
      if (api_->applyMacros(body, err)) server_.send(200, "text/plain", err.length() ? err : String("ok"));
      else server_.send(400, "text/plain", err);
    });
    server_.on("/api/wifi", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send(200, "text/plain", api_->wifiText());
    });
    server_.on("/api/wifi", HTTP_POST, [this]() {
      if (!authorized()) return;
      String body = server_.arg("plain");
      String err;
      if (api_->applyWifi(body, err)) server_.send(200, "text/plain", err.length() ? err : String("ok"));
      else server_.send(400, "text/plain", err);
    });
    server_.on("/api/status", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.sendHeader("Cache-Control", "no-store");
      server_.send(200, "text/plain", api_->statusText());
    });
    server_.on("/api/log", HTTP_GET, [this]() {
      if (!authorized()) return;
      server_.send(200, "text/plain", api_->logText());
    });
    server_.on("/api/cmd", HTTP_POST, [this]() {
      if (!authorized()) return;
      String reply = "ok";
      if (api_->command(server_.arg("name"), server_.arg("arg"), reply)) server_.send(200, "text/plain", reply);
      else server_.send(400, "text/plain", reply);
    });
    server_.on("/api/stats", HTTP_GET, [this]() {  // the node listing's answer for the link map, fetched by this device
      if (!authorized()) return;
      String node = server_.arg("node"), json;
      if (!fav::validNode(node.c_str())) return server_.send(400, "text/plain", "bad node number");
      int retry = 0;
      int code = statsproxy::get(node.c_str(), json, retry);
      server_.sendHeader("Cache-Control", "no-store");
      if (retry) server_.sendHeader("Retry-After", String(retry));
      if (code == 200 || code == 404) server_.send(code, "application/json", json);
      else server_.send(code, "text/plain", code == 202 ? "pending" : code == 429 ? "slow down" : "unavailable");
    });
    server_.on("/api/screen", HTTP_GET, [this]() {
      if (!authorized()) return;
      const uint16_t *f = api_->frame();
      if (!f) return server_.send(503, "text/plain", "no frame");
      server_.setContentLength(640 * 172 * 2);
      server_.send(200, "application/octet-stream", "");
      server_.sendContent((const char *)f, 640 * 172 * 2);
    });
    server_.onNotFound([this]() { server_.send(404, "text/plain", "not found\n"); });
  }
  server_.begin();
  running_ = true;
}

void WebUi::stop()
{
  server_.stop();
  running_ = false;
}

void WebUi::handle()
{
  if (running_) server_.handleClient();
}

}  // namespace web
