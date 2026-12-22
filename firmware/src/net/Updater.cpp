#include "Updater.h"
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_task_wdt.h>
#include <memory>
#include <mbedtls/sha256.h>
#include "Https.h"

namespace updater {
namespace {

constexpr size_t LIST_CAP = 256 * 1024;  // a reply longer than this is not a release list we want to hold
constexpr uint32_t READ_MS = 15000;      // no data for this long: give up

bool secure(const char *url) { return !strncmp(url, "https://", 8); }

// one request, redirects followed (GitHub sends the file from another host); the caller ends `http` and then drops `tls`/`client`
struct Conn {
  std::unique_ptr<TlsPsram> tls;  // declared first: destroyed last
  std::unique_ptr<WiFiClient> client;
  HTTPClient http;

  int get(const char *url, String &err)
  {
    if (WiFi.status() != WL_CONNECTED) { err = "no Wi-Fi"; return -1; }
    if (secure(url)) {
      if (ESP.getFreeHeap() < HTTPS_MIN_FREE_HEAP) { err = "not enough memory for TLS"; return -1; }
      tls.reset(new TlsPsram());
      WiFiClientSecure *s = new WiFiClientSecure();
      s->useBuiltinCACertBundle();  // verify the server; the clock must be set for the certificate dates
      client.reset(s);
    } else {
      client.reset(new WiFiClient());
    }
    http.useHTTP10(true);  // no chunked encoding: the body can be read straight through
    http.setTimeout(8000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("ESPWaveStar");
    if (!http.begin(*client, url)) { err = "bad URL"; return -1; }
    int code = http.GET();
    if (code <= 0) err = HTTPClient::errorToString(code);
    else if (code != 200) err = String("HTTP ") + code;
    return code;
  }
  ~Conn()
  {
    http.end();
    client.reset();  // the TLS client goes before the allocator is put back
    tls.reset();
  }
};

}  // namespace

bool fetch(const char *listUrl, std::vector<rel::Release> &out, String &err)
{
  out.clear();
  if (!rel::validUrl(listUrl)) { err = "set the update URL first (updUrl)"; return false; }
  Conn c;
  if (c.get(listUrl, err) != 200) return false;
  std::string body;
  WiFiClient *s = c.http.getStreamPtr();
  int len = c.http.getSize();
  if (len > 0) body.reserve(len < (int)LIST_CAP ? len : LIST_CAP);
  uint8_t buf[1024];
  uint32_t last = millis();
  while (c.http.connected() || s->available()) {
    int avail = s->available();
    if (avail <= 0) {
      if (millis() - last > READ_MS) break;
      delay(5);
      continue;
    }
    int got = s->readBytes(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
    if (got <= 0) break;
    last = millis();
    if (body.size() + got > LIST_CAP) { err = "release list too long"; return false; }
    body.append((const char *)buf, got);
    esp_task_wdt_reset();
  }
  if (!rel::parse(body, out)) { err = "not a release list (check the URL)"; return false; }
  return true;
}

bool fetchText(const char *url, String &out, size_t cap, String &err)
{
  out = "";
  if (!rel::validUrl(url)) { err = "bad URL"; return false; }
  Conn c;
  if (c.get(url, err) != 200) return false;
  WiFiClient *s = c.http.getStreamPtr();
  uint32_t last = millis();
  while ((c.http.connected() || s->available()) && out.length() < cap) {
    int avail = s->available();
    if (avail <= 0) {
      if (millis() - last > READ_MS) break;
      delay(5);
      continue;
    }
    last = millis();
    out += (char)s->read();
  }
  return true;
}

bool install(const char *url, long expectSize, const uint8_t *sha256, void (*progress)(int pct), String &err)
{
  if (!rel::validUrl(url)) { err = "bad download URL"; return false; }
  Conn c;
  if (c.get(url, err) != 200) return false;
  long size = c.http.getSize();
  if (size <= 0) size = expectSize;
  if (size < 100000 || size > 4000000) { err = "unexpected image size"; return false; }  // a slot holds 4 MB; the firmware is about 1.6 MB
  if (expectSize > 0 && c.http.getSize() > 0 && c.http.getSize() != expectSize) { err = "size does not match the release"; return false; }
  if (!Update.begin((size_t)size, U_FLASH)) { err = String("no room: ") + Update.errorString(); return false; }
  WiFiClient *s = c.http.getStreamPtr();
  static uint8_t buf[4096];
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  long done = 0;
  uint32_t last = millis();
  int lastPct = -1;
  while (done < size) {
    int avail = s->available();
    if (avail <= 0) {
      if (!c.http.connected() || millis() - last > READ_MS) break;
      delay(2);
      esp_task_wdt_reset();
      continue;
    }
    size_t want = (size_t)(size - done) < sizeof(buf) ? (size_t)(size - done) : sizeof(buf);
    int got = s->readBytes(buf, avail < (int)want ? avail : (int)want);
    if (got <= 0) break;
    last = millis();
    if (done == 0 && buf[0] != 0xE9) { Update.abort(); err = "not an ESP32 firmware image"; return false; }  // image magic byte
    if (Update.write(buf, got) != (size_t)got) { err = String("flash write: ") + Update.errorString(); Update.abort(); mbedtls_sha256_free(&sha); return false; }
    mbedtls_sha256_update(&sha, buf, got);
    done += got;
    esp_task_wdt_reset();
    int pct = (int)(done * 100LL / size);
    if (pct > 99) pct = 99;
    if (progress && pct != lastPct) { lastPct = pct; progress(pct); }
  }
  uint8_t got256[32];
  mbedtls_sha256_finish(&sha, got256);
  mbedtls_sha256_free(&sha);
  if (done != size) { Update.abort(); err = "download interrupted"; return false; }
  if (sha256 && memcmp(sha256, got256, 32) != 0) { Update.abort(); err = "checksum does not match: image not used"; return false; }  // before end(): the old image stays the boot image
  if (!Update.end(true)) { err = String("image rejected: ") + Update.errorString(); return false; }  // checks the image and sets the boot partition
  return true;
}

}  // namespace updater
