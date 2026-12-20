#include "StatsProxy.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <string>
#include "Favorites.h"
#include "StatsScan.h"

namespace statsproxy {
namespace {

constexpr uint32_t TTL_MS = 120000;        // an answer is reused for this long
constexpr uint32_t SPACING_MS = 700;       // between two requests to the listing
constexpr uint32_t COOL_429_MS = 30000;    // after the listing says 429
constexpr uint32_t COOL_FAIL_MS = 8000;    // after any other failure
constexpr size_t BODY_CAP = 600000;        // give up on a reply longer than this
constexpr uint32_t READ_MS = 20000;
constexpr int SLOTS = 6;

struct Slot {
  char node[12] = "";
  int code = 0;
  uint32_t t = 0;
  std::string json;
};
Slot slot[SLOTS];
int nextSlot = 0;

struct Job {
  char node[12];
  int code;  // what to answer
  std::string json;
  volatile int state = 0;  // 0 idle, 1 running, 2 finished and not yet taken
};
Job job;
uint32_t lastStart = 0, coolUntil = 0;
bool started = false;

void taskEntry(void *)
{
  stats::Result *r = new stats::Result();
  uint8_t *buf = (uint8_t *)malloc(1024);
  int code = 502;
  if (r && buf) {
    char url[80];
    snprintf(url, sizeof(url), "http://stats.allstarlink.org/api/stats/%s", job.node);
    WiFiClient client;
    HTTPClient http;
    http.useHTTP10(true);  // no chunked encoding: the body can be scanned as it comes
    http.setTimeout(5000);
    if (http.begin(client, url)) {
      int st = http.GET();
      if (st == 200) {
        stats::Scanner sc(*r);
        WiFiClient *s = http.getStreamPtr();
        size_t total = 0;
        uint32_t deadline = millis() + READ_MS;
        while (total < BODY_CAP && millis() < deadline && (http.connected() || s->available())) {
          int avail = s->available();
          if (avail <= 0) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
          }
          int got = s->readBytes(buf, avail < 1024 ? avail : 1024);
          if (got <= 0) break;
          sc.feed((const char *)buf, (size_t)got);
          total += (size_t)got;
        }
        sc.finish();
        code = (r->callsign[0] || r->nLinks) ? 200 : 502;  // an empty parse means a cut-off or foreign reply
      } else if (st == 404) {
        code = 404;
      } else if (st == 429) {
        code = 429;
      }
    }
    http.end();
    if (code == 200 || code == 404) job.json = stats::toJson(job.node, *r);
  }
  free(buf);
  delete r;
  job.code = code;
  job.state = 2;
  vTaskDelete(nullptr);
}

}  // namespace

int get(const char *node, String &json, int &retryAfterS)
{
  retryAfterS = 0;
  if (WiFi.status() != WL_CONNECTED) return 503;
  uint32_t now = millis();
  if (job.state == 2) {  // collect the finished request
    if (job.code == 200 || job.code == 404) {
      Slot &s = slot[nextSlot];
      nextSlot = (nextSlot + 1) % SLOTS;
      snprintf(s.node, sizeof(s.node), "%s", job.node);
      s.code = job.code;
      s.t = now;
      s.json = job.json;
    } else {
      coolUntil = now + (job.code == 429 ? COOL_429_MS : COOL_FAIL_MS);
    }
    job.json.clear();
    job.state = 0;
  }
  for (const Slot &s : slot)
    if (s.code && !strcmp(s.node, node) && now - s.t < TTL_MS) {
      json = s.json.c_str();
      return s.code;
    }
  if (job.state == 1) return 202;
  if ((int32_t)(coolUntil - now) > 0) {
    retryAfterS = (int)((coolUntil - now) / 1000) + 1;
    return 429;
  }
  if (started && now - lastStart < SPACING_MS) return 202;
  snprintf(job.node, sizeof(job.node), "%s", node);
  job.state = 1;
  if (xTaskCreatePinnedToCore(taskEntry, "stats", 8192, nullptr, 1, nullptr, 0) != pdPASS) {
    job.state = 0;
    return 503;
  }
  started = true;
  lastStart = now;
  return 202;
}

}  // namespace statsproxy
