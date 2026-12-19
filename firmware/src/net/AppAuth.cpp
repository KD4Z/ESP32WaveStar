#include "AppAuth.h"
#include "AppAuthProto.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_random.h>
#include <freertos/semphr.h>
#include "Https.h"

namespace appauth {

bool ensureClientId(Config &cfg)
{
  if (validUuid(cfg.clientId)) return false;
  uint8_t r[16];
  esp_fill_random(r, sizeof(r));
  makeUuid(r, cfg.clientId);
  return true;
}

namespace {

// The TLS handshake needs more stack than the session task has, so the request gets a task of its own for its few seconds.
struct Job {
  char user[MAX_STR + 1], pass[MAX_STR + 1], clientId[40];
  char token[MAX_STR + 1];
  char err[48];
  bool ok;
  SemaphoreHandle_t done;
};
Job job;
volatile bool running = false;

void setErr(Job &j, const char *m) { snprintf(j.err, sizeof(j.err), "%s", m); }

void request(Job &j)
{
  if (ESP.getFreeHeap() < HTTPS_MIN_FREE_HEAP) { setErr(j, "Low memory, try again"); return; }
  char body[2 * MAX_STR + 2 * MAX_STR + 96];
  if (!buildRequest(body, sizeof(body), j.user, j.pass, j.clientId)) { setErr(j, "Login too long"); return; }
  TlsPsram tls;  // outlives the client below
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();  // the body carries the website password: verify the server
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, REQUEST_URL)) { setErr(j, "Sign-in failed"); return; }
  http.addHeader("Content-Type", "application/json");
  int code = http.POST((uint8_t *)body, strlen(body));
  memset(body, 0, sizeof(body));
  if (code == 429) { setErr(j, "Sign-in rate limited"); http.end(); return; }
  if (code != 200) {
    if (code > 0) snprintf(j.err, sizeof(j.err), "Sign-in: HTTP %d", code);
    else snprintf(j.err, sizeof(j.err), "Sign-in: %s", HTTPClient::errorToString(code).c_str());
    http.end();
    return;
  }
  String reply = http.getString();
  http.end();
  switch (parseReply(reply.c_str(), j.token, sizeof(j.token))) {
    case Reply::Ok: j.ok = true; break;
    case Reply::Refused: setErr(j, "Portal login refused"); break;
    default: setErr(j, "Unexpected sign-in reply"); break;
  }
}

void taskEntry(void *)
{
  request(job);
  memset(job.pass, 0, sizeof(job.pass));
  running = false;
  xSemaphoreGive(job.done);
  vTaskDelete(nullptr);
}

}  // namespace

bool fetchToken(const Config &cfg, char *token, size_t tokenCap, char *err, size_t errCap)
{
  auto fail = [&](const char *m) { snprintf(err, errCap, "%s", m); return false; };
  if (!cfg.aslUser[0] || !cfg.aslPass[0]) return fail("Portal login not set");
  if (!validUuid(cfg.clientId)) return fail("No client id");
  if (WiFi.status() != WL_CONNECTED) return fail("No Wi-Fi");
  if (running) return fail("Sign-in still busy");
  if (!job.done) job.done = xSemaphoreCreateBinary();
  xSemaphoreTake(job.done, 0);
  snprintf(job.user, sizeof(job.user), "%s", cfg.aslUser);
  snprintf(job.pass, sizeof(job.pass), "%s", cfg.aslPass);
  snprintf(job.clientId, sizeof(job.clientId), "%s", cfg.clientId);
  job.token[0] = job.err[0] = 0;
  job.ok = false;
  running = true;
  if (xTaskCreatePinnedToCore(taskEntry, "appauth", 12288, nullptr, 2, nullptr, 0) != pdPASS) {
    running = false;
    return fail("Out of memory");
  }
  bool finished = xSemaphoreTake(job.done, pdMS_TO_TICKS(25000)) == pdTRUE;
  if (!finished) return fail("Sign-in timed out");  // `running` stays set until the task ends, so no second request overlaps
  if (!job.ok) return fail(job.err[0] ? job.err : "Sign-in failed");
  snprintf(token, tokenCap, "%s", job.token);
  memset(job.token, 0, sizeof(job.token));
  return true;
}

}  // namespace appauth
