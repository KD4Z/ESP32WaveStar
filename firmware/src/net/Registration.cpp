#include "Registration.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "Https.h"

namespace registration {

static const Config *cfg = nullptr;
static char statusText[64] = "off";
static volatile bool dirty = true;
static constexpr const char *URL = "https://register.allstarlink.org";

const char *status() { return statusText; }
void configChanged() { dirty = true; }

// The reply is JSON; pull "refresh" and the message out without a JSON library.
static int jsonInt(const String &body, const char *key, int def)
{
  int i = body.indexOf(String("\"") + key + "\"");
  if (i < 0) return def;
  i = body.indexOf(':', i);
  return i < 0 ? def : body.substring(i + 1).toInt();
}

static int doRegister(int &refresh)
{
  if (ESP.getFreeHeap() < HTTPS_MIN_FREE_HEAP) return -2;
  TlsPsram tls;  // outlives the client below
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();  // verify the server: the body carries the node password
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, URL)) return -1;
  http.addHeader("Content-Type", "application/json");
  String body = String("{\"port\":4569,\"data\":{\"nodes\":{\"") + cfg->node + "\":{\"node\":\"" + cfg->node +
                "\",\"passwd\":\"" + cfg->nodePassword + "\",\"remote\":0}}}}";
  int code = http.POST(body);
  if (code == 200) refresh = constrain(jsonInt(http.getString(), "refresh", 120), 30, 600);
  http.end();
  return code;
}

static void task(void *)
{
  uint32_t nextMs = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (!cfg->registerAsl || !cfg->node[0] || !cfg->nodePassword[0]) {
      snprintf(statusText, sizeof(statusText), "off");
      dirty = false;
      continue;
    }
    if (WiFi.status() != WL_CONNECTED) continue;
    if (!dirty && (int32_t)(millis() - nextMs) < 0) continue;
    dirty = false;
    int refresh = 120;
    int code = doRegister(refresh);
    if (code == 200) {
      snprintf(statusText, sizeof(statusText), "registered, refresh %d s", refresh);
      nextMs = millis() + refresh * 1000UL;
    } else {
      snprintf(statusText, sizeof(statusText), "failed: %s", code > 0 ? (String("HTTP ") + code).c_str() : HTTPClient::errorToString(code).c_str());
      nextMs = millis() + 60000;
    }
  }
}

void begin(const Config *c)
{
  cfg = c;
  xTaskCreatePinnedToCore(task, "register", 12288, nullptr, 1, nullptr, 0);
}

}  // namespace registration
