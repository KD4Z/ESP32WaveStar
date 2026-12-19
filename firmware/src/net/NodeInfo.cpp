#include "NodeInfo.h"
#include <HTTPClient.h>
#include <WiFi.h>

namespace nodeinfo {
namespace {

constexpr size_t READ_CAP = 12000;  // the node's own fields come after a "stats" part that can be large; a busy hub's callsign sat ~3 KB in

struct Job {
  char node[12];
  fav::NodeInfo info;
  bool ok;
  volatile int state;  // 0 idle, 1 running, 2 finished and not yet taken
};
Job job;

void taskEntry(void *)
{
  char url[80];
  snprintf(url, sizeof(url), "http://stats.allstarlink.org/api/stats/%s", job.node);
  char *buf = (char *)malloc(READ_CAP + 1);
  if (buf) {
    WiFiClient client;
    HTTPClient http;
    http.useHTTP10(true);  // no chunked encoding: the body can be read as it comes
    http.setTimeout(5000);
    if (http.begin(client, url) && http.GET() == 200) {
      WiFiClient *s = http.getStreamPtr();
      size_t n = 0;
      uint32_t deadline = millis() + 6000;
      while (n < READ_CAP && millis() < deadline && (http.connected() || s->available())) {
        int avail = s->available();
        if (avail <= 0) {
          vTaskDelay(pdMS_TO_TICKS(10));
          continue;
        }
        size_t want = READ_CAP - n < (size_t)avail ? READ_CAP - n : (size_t)avail;
        int got = s->readBytes(buf + n, want);
        if (got <= 0) break;
        n += (size_t)got;
        buf[n] = 0;
        if (fav::parseNodeInfo(buf, job.info) && job.info.loc[0]) break;  // everything we want is in
      }
      buf[n] = 0;
      job.ok = fav::parseNodeInfo(buf, job.info);
    }
    http.end();
    free(buf);
  }
  job.state = 2;
  vTaskDelete(nullptr);
}

}  // namespace

bool request(const char *node)
{
  if (job.state != 0 || WiFi.status() != WL_CONNECTED || !fav::validNode(node)) return false;
  snprintf(job.node, sizeof(job.node), "%s", node);
  job.info = fav::NodeInfo();
  job.ok = false;
  job.state = 1;
  if (xTaskCreatePinnedToCore(taskEntry, "nodeinfo", 6144, nullptr, 1, nullptr, 0) != pdPASS) {
    job.state = 0;
    return false;
  }
  return true;
}

bool take(char *node, size_t nodeCap, bool &ok, fav::NodeInfo &info)
{
  if (job.state != 2) return false;
  snprintf(node, nodeCap, "%s", job.node);
  ok = job.ok;
  info = job.info;
  job.state = 0;
  return true;
}

}  // namespace nodeinfo
