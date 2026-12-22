#include "WifiPortal.h"
#include <WiFi.h>
#include "WifiNvs.h"

namespace wifi {

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESPWaveStar Wi-Fi setup</title>
<style>
body{margin:0;background:#0a0e13;color:#e8eef4;font:16px/1.45 system-ui,sans-serif}main{max-width:480px;margin:0 auto;padding:16px}
h1{font-size:20px;margin:6px 0 14px}.card{background:#131a22;border-radius:14px;padding:16px;margin-bottom:14px}
label{display:block;font-size:13px;color:#8896a8;margin:10px 0 3px}
input{width:100%;box-sizing:border-box;background:#1c2632;color:#e8eef4;border:1px solid #2a3647;border-radius:9px;padding:10px 11px;font:inherit}
button{border:0;border-radius:10px;padding:11px 18px;font:inherit;font-weight:600;color:#fff;background:#0e7c70;cursor:pointer;margin-top:14px}
button.sec{background:#2a3647;margin-top:0}
.net{display:flex;justify-content:space-between;align-items:center;padding:10px 4px;border-bottom:1px solid #2a3647;cursor:pointer}
.net:last-child{border:0}.dim{color:#8896a8;font-size:13px}
</style></head><body><main>
<h1>ESPWaveStar Wi-Fi setup</h1>
<div class="card"><div style="display:flex;justify-content:space-between;align-items:center"><b>Networks nearby</b><button class="sec" type="button" onclick="scan()">Rescan</button></div>
<div id="list" class="dim" style="margin-top:8px">Scanning&hellip;</div>
<div class="dim" style="margin-top:8px">Tap a network to fill in its name. Rescanning may disconnect your phone from this page for a couple of seconds.</div></div>
<form class="card" method="post" action="/save">
<label for="s">Network name</label><input id="s" name="ssid" maxlength="32" required autocapitalize="none" autocorrect="off">
<label for="p">Password (empty for an open network)</label><input id="p" name="pass" type="password" maxlength="63" autocapitalize="none" autocorrect="off">
<div class="dim" style="margin-top:8px">Up to four networks are kept; the board tries them in order. The new one takes the first free place, or replaces the fourth. The password travels over this open setup network.</div>
<button type="submit">Save and restart</button></form>
</main><script>
const $=id=>document.getElementById(id);
function bars(r){return r>-55?4:r>-65?3:r>-75?2:r>-85?1:0}
function scan(){$('list').textContent='Scanning\u2026';poll(true)}
async function poll(first){try{const r=await fetch('/scan'+(first?'?new=1':''));const j=await r.json();
if(j.scanning){setTimeout(poll,1000);return}
const l=$('list');l.textContent='';if(!j.nets.length)l.textContent='No networks found.';
j.nets.forEach(n=>{const d=document.createElement('div');d.className='net';const a=document.createElement('span');a.textContent=n.s;
const b=document.createElement('span');b.className='dim';b.textContent=(n.l?'\uD83D\uDD12 ':'')+'\u2582\u2584\u2586\u2588'.slice(0,Math.max(1,bars(n.r)));
d.append(a,b);d.onclick=()=>{$('s').value=n.s;$('p').focus()};l.append(d)})}catch(e){setTimeout(poll,2000)}}
poll(false);
</script></body></html>)HTML";

static const char SAVED[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Saved</title></head><body style="background:#0a0e13;color:#e8eef4;font:16px system-ui,sans-serif;padding:24px">
<h1>Saved</h1><p>The board is restarting and will join the network. You can close this page and reconnect your phone to your usual Wi-Fi.</p></body></html>)HTML";

static void jsonEscape(String &out, const String &s)
{
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else out += c;
  }
}

void Portal::sendPage()
{
  server_.sendHeader("Cache-Control", "no-store");
  server_.send_P(200, "text/html", PAGE);
}

// The scan, async: the page asks until it is done. Names are de-duplicated (strongest signal wins), strongest first; hidden
// networks and names with non-ASCII bytes (which JSON here cannot carry safely) are left out: those can be typed.
void Portal::sendScan()
{
  if (server_.hasArg("new")) WiFi.scanDelete(), WiFi.scanNetworks(true);
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) {
    WiFi.scanNetworks(true);
    n = WIFI_SCAN_RUNNING;
  }
  server_.sendHeader("Cache-Control", "no-store");
  if (n == WIFI_SCAN_RUNNING) return server_.send(200, "application/json", "{\"scanning\":true}");
  int order[40], m = 0;
  for (int i = 0; i < n && m < 40; i++) {
    String s = WiFi.SSID(i);
    if (!s.length() || s.length() > SSID_MAX) continue;
    bool ascii = true;
    for (size_t k = 0; k < s.length(); k++)
      if ((unsigned char)s[k] < 0x20 || (unsigned char)s[k] > 0x7E) ascii = false;
    if (!ascii) continue;
    int dup = -1;
    for (int k = 0; k < m; k++)
      if (WiFi.SSID(order[k]) == s) dup = k;
    if (dup >= 0) {
      if (WiFi.RSSI(i) > WiFi.RSSI(order[dup])) order[dup] = i;
      continue;
    }
    order[m++] = i;
  }
  for (int a = 1; a < m; a++)  // insertion sort, strongest first
    for (int b = a; b > 0 && WiFi.RSSI(order[b]) > WiFi.RSSI(order[b - 1]); b--) std::swap(order[b], order[b - 1]);
  String o = "{\"scanning\":false,\"nets\":[";
  for (int k = 0; k < m; k++) {
    if (k) o += ',';
    o += "{\"s\":\"";
    jsonEscape(o, WiFi.SSID(order[k]));
    o += "\",\"r\":" + String(WiFi.RSSI(order[k])) + ",\"l\":" + String(WiFi.encryptionType(order[k]) != WIFI_AUTH_OPEN ? 1 : 0) + "}";
  }
  o += "]}";
  server_.send(200, "application/json", o);
}

void Portal::routes()
{
  routes_ = true;
  server_.on("/", HTTP_GET, [this]() { sendPage(); });
  server_.on("/scan", HTTP_GET, [this]() { sendScan(); });
  server_.on("/save", HTTP_POST, [this]() {
    String ssid = server_.arg("ssid"), pass = server_.arg("pass");
    if (!validSsid(ssid.c_str()) || !validPass(pass.c_str()))
      return server_.send(400, "text/plain", "The network name must be 1 to 32 characters and the password empty or 8 to 63 characters. Go back and try again.");
    store_->saveFromPortal(ssid.c_str(), pass.c_str());
    save(*store_);
    server_.send_P(200, "text/html", SAVED);
    restartAt_ = millis() + 1500;  // let the answer out first
  });
  // phones and PCs probe fixed addresses to detect a captive portal; sending them to the page makes the pop-up appear
  server_.onNotFound([this]() {
    server_.sendHeader("Location", "http://192.168.4.1/");
    server_.send(302, "text/plain", "");
  });
}

void Portal::start(Store &store, const char *apName)
{
  store_ = &store;
  if (!routes_) routes();
  WiFi.mode(WIFI_AP_STA);  // the station side stays so the page can scan
  WiFi.softAP(apName);
  dns_.start(53, "*", WiFi.softAPIP());
  server_.begin();
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
  restartAt_ = 0;
  active_ = true;
}

void Portal::stop()
{
  if (!active_) return;
  server_.stop();
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.scanDelete();
  active_ = false;
}

void Portal::process()
{
  if (!active_) return;
  dns_.processNextRequest();
  server_.handleClient();
  if (restartAt_ && (int32_t)(millis() - restartAt_) >= 0) ESP.restart();
}

}  // namespace wifi
