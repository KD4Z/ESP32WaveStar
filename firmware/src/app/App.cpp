#include "App.h"
#include <algorithm>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <esp_wifi.h>
#include "../net/WifiNvs.h"
#include "../hw/TouchMap.h"
#include "../hw/Battery.h"
#include "../net/Registration.h"
#include "../net/Updater.h"
#include "../net/AppAuth.h"

#if __has_include("BuildStamp.h")
#include "BuildStamp.h"
#endif
#ifndef FW_BUILD_DATE
#define FW_BUILD_DATE __DATE__ " " __TIME__
#endif
#ifndef FW_BUILD_NUM
#define FW_BUILD_NUM "0.0.0"
#endif
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

namespace app {

using namespace ui;

static constexpr int KEY_BS_CLEAR_MS = 700;
static constexpr int FAV_LONG_MS = 600;  // press and hold the digit display this long to open the favourites
static_assert(ui::FAV_MAX == fav::MAX, "the UI model and the favourites list must agree");
static_assert(ui::MAC_MAX == macro::MAX, "the UI model and the macro list must agree");

// ---------------------------------------------------------------------------------------------------------------------------
// bring-up
// ---------------------------------------------------------------------------------------------------------------------------

void App::initHardware()
{
  i2c_ = new hw::I2cBus(pins::I2C_SCL, pins::I2C_SDA, 0);
  expander_.begin(*i2c_);
  display_.begin(expander_);
  fb_ = (uint16_t *)ps_calloc((size_t)W * H, sizeof(uint16_t));
  buttons_.begin();
  buttons_.armHold(hw::Buttons::Pwr, 3000);
  touch_.begin();
  imu_.begin(*i2c_);
  battery_.begin(pins::BATTERY_ADC, 3.0f);
  battery_.poll(millis());
}

void App::setup()
{
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never wait for a USB reader: a full, unread CDC buffer would otherwise stall every print (and the loop)
  cfg_.load();
  if (appauth::ensureClientId(cfg_)) cfg_.save();  // the installation id for App Authentication sign-in, made once
  initHardware();
  m_.screen = Screen::Boot;
  snprintf(m_.version, sizeof(m_.version), "%s", FW_VERSION);
  snprintf(m_.built, sizeof(m_.built), "%s", FW_BUILD_DATE);
  snprintf(m_.buildNum, sizeof(m_.buildNum), "%s", FW_BUILD_NUM);
  snprintf(m_.status, sizeof(m_.status), "Starting\u2026");
  render(millis());
  display_.setBacklight(cfg_.brightness);

  // audio: the I2S clocks must run before the codecs are configured
  audioIo_.begin();
  delay(30);
  dac_.begin(*i2c_);
  adc_.begin(*i2c_);
  Serial.printf("audio: i2s %d, es8311 %d, es7210 %d\n", audioIo_.ok(), dac_.ok(), adc_.ok());
  audio_.begin(audioIo_, dac_, adc_, expander_);
  applyAudioConfig();
  session_.begin(audio_, &cfg_);
  registration::begin(&cfg_);

  Preferences p;
  p.begin("wavestar", true);
  snprintf(lastNode_, sizeof(lastNode_), "%s", p.getString("last", cfg_.defaultNode).c_str());
  p.end();
  loadFavorites();
  loadMacros();

  snprintf(m_.status, sizeof(m_.status), "Connecting to Wi-Fi\u2026");
  render(millis());
  startWifi();
  lastActivity_ = millis();
  // Watchdog: if the main loop stops running for 30 s (the longest honest stall is a Wi-Fi connect or an HTTPS fetch), reset
  // the board instead of leaving it hung until someone pulls the battery. Armed only now: start-up has long blocking steps.
  esp_task_wdt_config_t wdt = { .timeout_ms = 30000, .idle_core_mask = 0, .trigger_panic = true };
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(nullptr);
}

void App::applyAudioConfig()
{
  audio_.setVolume(cfg_.volume);
  audio_.setMicGain(cfg_.micGain);
  audio_.setMicChannel(cfg_.micChannel);
  audio_.setMicTrim(cfg_.micTrim);
  m_.micMode = cfg_.micChannel;
  m_.updPre = cfg_.updPre;
  m_.micTrim = cfg_.micTrim;
  audio_.jitter.configure(cfg_.jitterMin, cfg_.jitterMax);
  m_.volume = cfg_.volume;
  m_.micGain = cfg_.micGain;
  m_.brightness = cfg_.brightness;
  m_.pttLatch = cfg_.pttLatch;
  m_.keyBeeps = cfg_.keyBeeps;
  m_.pttLock = cfg_.pttLock;
  m_.autoReconnect = cfg_.autoReconnect;
  m_.macKeep = cfg_.macroKeep;
  m_.saverMin = cfg_.saverMin;
  for (int i = 0; i < 5; i++) m_.eq[i] = cfg_.eq[i];
  audio_.setTxEq(cfg_.eq);
  schedSync();
}

void App::startWifi()
{
  String host = cfg_.effectiveHostname();
  WiFi.mode(WIFI_STA);
  snprintf(m_.apName, sizeof(m_.apName), "%s", host.c_str());

  // The one network the old set-up library left in the Wi-Fi stack becomes slot 1, once. Read before persistent(false).
  wifi::load(wifiStore_);
  if (!wifi::migrationDone()) {
    wifi_config_t conf = {};
    if (wifiStore_.count() == 0 && esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0]) {
      char ssid[sizeof(conf.sta.ssid) + 1] = "", pass[sizeof(conf.sta.password) + 1] = "";
      memcpy(ssid, conf.sta.ssid, sizeof(conf.sta.ssid));
      memcpy(pass, conf.sta.password, sizeof(conf.sta.password));
      if (wifiStore_.saveFromPortal(ssid, pass) >= 0) wifi::save(wifiStore_);
      Serial.printf("wifi: kept the saved network \"%s\" as slot 1\n", ssid);
    }
    wifi::setMigrationDone();
  }

  WiFi.persistent(false);  // the list is ours; the stack no longer keeps a copy
  WiFi.setHostname(host.c_str());
  WiFi.setAutoReconnect(false);  // WifiLink owns the retries
  WiFi.setSleep(false);  // power-save modes add tens of ms of jitter to every packet

  link_.begin(&wifiStore_);
  if (!wifiStore_.anyEnabled()) {  // fresh board or after "forget": wait for ever in the set-up page
    openPortal();
    return;
  }
  link_.start(0, millis());
}

// Called every pass: the set-up page while it is open, otherwise the connection and the services that need it.
void App::serviceWifi(uint32_t now)
{
  if (portal_) {
    wifiPortal_.process();
    return;
  }
  link_.service(now);
  if (link_.connected()) {
    gaveUpShown_ = false;
    if (booting_) bootOnline();
    if (!servicesUp_) startServices();
    web_.handle();
    ArduinoOTA.handle();
    serviceUpdate();
  } else if (link_.state() == WifiLink::State::Trying) {
    if (booting_) link_.progressText(m_.status, sizeof(m_.status));
  } else if (link_.state() == WifiLink::State::GaveUp && !gaveUpShown_) {
    gaveUpShown_ = true;  // the main screen shows the red no-Wi-Fi state; say how to get out of it
    if (booting_) {
      booting_ = false;
      m_.screen = Screen::Main;
    }
    toast("No Wi-Fi: restart, or Settings > Wi-Fi setup", 6000);
  }
}

void App::bootOnline()
{
  booting_ = false;
  startServices();
  snprintf(m_.status, sizeof(m_.status), "Ready to communicate!");  // show it on the splash for a moment, then the main screen
  render(millis());
  delay(1500);
  m_.screen = Screen::Main;
}

void App::openPortal()
{
  web_.stop();
  servicesUp_ = false;
  booting_ = false;
  if (!link_.connected()) link_.stop();  // an attempt in progress would fight the scan; a working link stays up
  char ap[33];
  snprintf(ap, sizeof(ap), "%s", cfg_.effectiveHostname().c_str());
  snprintf(m_.apName, sizeof(m_.apName), "%s", ap);
  wifiPortal_.start(wifiStore_, ap);
  portal_ = true;
  m_.screen = Screen::WifiSetup;
}

void App::closePortal()
{
  wifiPortal_.stop();
  WiFi.mode(WIFI_STA);
  portal_ = false;
  if (WiFi.status() == WL_CONNECTED) startServices();
  else if (wifiStore_.anyEnabled()) link_.start(link_.slot(), millis());
  m_.screen = Screen::Main;
}

void App::startServices()
{
  if (servicesUp_) return;
  String host = cfg_.effectiveHostname();
  MDNS.begin(host.c_str());
  MDNS.addService("http", "tcp", 80);
  web_.begin(*this);
  ArduinoOTA.setHostname(host.c_str());
  if (cfg_.adminPass[0]) ArduinoOTA.setPassword(cfg_.adminPass);
  // an upload blocks handle() for its whole length: keep the watchdog fed and paint the update screen from these callbacks
  static App *self;
  self = this;
  ArduinoOTA.onStart([] { if (self->tx_) self->stopTx(); self->userHangup(); self->showUpdate(0); });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    esp_task_wdt_reset();
    static int last = -1;
    int pct = total ? (int)(done * 100ULL / total) : 0;
    if (pct > 99) pct = 99;
    if (pct != last && (pct % 2 == 0 || pct == 99)) { last = pct; self->showUpdate(pct); }
  });
  ArduinoOTA.onEnd([] { self->showUpdate(100); delay(1500); });  // the library restarts the board right after this
  ArduinoOTA.onError([](ota_error_t) { self->m_.screen = Screen::Main; self->m_.updPct = 0; self->dirty_ = true; });
  ArduinoOTA.begin();
  servicesUp_ = true;
  snprintf(m_.host, sizeof(m_.host), "%s.local", host.c_str());
  Serial.printf("online: http://%s.local  %s\n", host.c_str(), WiFi.localIP().toString().c_str());
}

void App::showUpdate(int pct)
{
  m_.screen = Screen::Update;
  m_.updPct = (uint8_t)pct;
  m_.saver = false;
  m_.toast[0] = 0;
  if (!displayOn_ || dimmed_ || saver_) {
    displayOn_ = true;
    dimmed_ = saver_ = false;
    display_.setBacklight(cfg_.brightness);
  }
  dirty_ = true;
  lastRender_ = 0;
  render(millis());
}

// Self-update. "updcheck" fetches the release list; "update" (arg: a tag, or "latest") only records the request and answers at once, because
// the download blocks this task for a minute or more. The loop starts it here, the splash shows the progress, and the outcome is in /api/status (update=).
bool App::updateCheck(String &reply)
{
  String err;
  m_.updMsg[0] = 0;
  if (!updater::fetch(cfg_.updListUrl(), updList_, err)) {
    reply = err;
    m_.updState = 3;
    snprintf(m_.updMsg, sizeof(m_.updMsg), "%s", err.c_str());
    dirty_ = true;
    return false;
  }
  rel::Ver cur = rel::parseVer(FW_BUILD_NUM);
  const rel::Release *nw = rel::newest(updList_, cfg_.updPre);
  m_.updState = 2;
  // the panel offers the newest release and the four before it (those with an image for this board, prereleases only if asked)
  std::vector<const rel::Release *> cand;
  for (const rel::Release &r : updList_)
    if (rel::parseVer(r.tag.c_str()).ok && (!r.prerelease || cfg_.updPre) && rel::pickAsset(r)) cand.push_back(&r);
  std::sort(cand.begin(), cand.end(), [](const rel::Release *a, const rel::Release *b) { return rel::cmp(rel::parseVer(a->tag.c_str()), rel::parseVer(b->tag.c_str())) > 0; });
  if (cand.empty() && !cfg_.updPre) {  // say why the list is empty when prereleases are the only ones there
    for (const rel::Release &r : updList_)
      if (r.prerelease && rel::parseVer(r.tag.c_str()).ok && rel::pickAsset(r)) {
        snprintf(m_.updMsg, sizeof(m_.updMsg), "Only pre-releases: pick Pre-Release");
        break;
      }
  }
  m_.updCount = (uint8_t)std::min<size_t>(cand.size(), ui::UPD_MAX);
  m_.updSel = 0;
  for (int i = 0; i < m_.updCount; i++) {
    snprintf(m_.updTags[i], sizeof(m_.updTags[i]), "%s", cand[i]->tag.c_str());
    m_.updRel[i] = (int8_t)rel::cmp(rel::parseVer(cand[i]->tag.c_str()), cur);
  }
  dirty_ = true;
  reply = String("current=") + FW_BUILD_NUM + "\n";
  reply += String("latest=") + (nw ? nw->tag.c_str() : "") + "\n";
  reply += String("newer=") + ((nw && rel::cmp(rel::parseVer(nw->tag.c_str()), cur) > 0) ? "1" : "0") + "\n";
  for (const rel::Release &r : updList_) {  // one line per release that has an image for this board: tag, prerelease, name
    if (!rel::pickAsset(r)) continue;
    reply += String("release=") + r.tag.c_str() + "\t" + (r.prerelease ? "1" : "0") + "\t" + r.name.c_str() + "\n";
  }
  return true;
}

void App::serviceUpdate()
{
  if (!updPending_) return;
  updPending_ = false;
  if (tx_) stopTx();
  userHangup();
  showUpdate(0);
  static App *self;
  self = this;
  String err;
  bool ok = updater::install(updUrl_.c_str(), updSize_, updHaveSum_ ? updSum_ : nullptr, [](int pct) {
    static int last = -1;
    if (pct != last && (pct % 2 == 0 || pct == 99)) { last = pct; self->showUpdate(pct); }
  }, err);
  if (ok) {
    updMsg_ = "installed " + updWant_ + ", restarting";
    showUpdate(100);
    delay(1500);
    ESP.restart();
  }
  updMsg_ = "failed: " + err;
  snprintf(m_.updMsg, sizeof(m_.updMsg), "%s", err.c_str());
  m_.screen = Screen::Settings;  // back where an on-device update was started; the reason is shown on the Update tab
  m_.tab = ui::TAB_UPDATE;
  m_.updPct = 0;
  dirty_ = true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// loop
// ---------------------------------------------------------------------------------------------------------------------------

void App::loop()
{
  uint32_t now = millis();
  esp_task_wdt_reset();
  buttons_.poll(now);
  handleButtons(now);
  handleTouch(now);

  serviceWifi(now);

  if (now - lastSensors_ > 3000) {
    lastSensors_ = now;
    battery_.poll(now);
    rssiDbm_ = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
    if (WiFi.status() == WL_CONNECTED) snprintf(m_.ssid, sizeof(m_.ssid), "%s", WiFi.SSID().c_str());
  }
  if (cfgDirty_ && !touching_ && m_.screen == Screen::Main) {
    cfgDirty_ = false;
    cfg_.save();
  }
  if (mictestUntil_ && (int32_t)(now - mictestUntil_) >= 0) {
    mictestUntil_ = 0;
    if (!tx_) audio_.setTx(false);
  }
  // Test tab: the tone is keyed only while the tab is showing, and for at most ui::TEST_MAX_S seconds
  if (testOn_ && (m_.screen != Screen::Settings || m_.tab != ui::TAB_TEST || m_.portrait)) stopTx();
  else if (testOn_ && (int32_t)(now - testStartMs_) >= ui::TEST_MAX_S * 1000) {
    stopTx();
    toast("Test tone: released after 30 s");
  }
  // transmit time-out timer
  if (tx_ && cfg_.txTimeoutS && (int32_t)(now - txStartMs_) > (int32_t)(cfg_.txTimeoutS * 1000UL)) {
    stopTx();
    toast("Transmit time-out");
  }
  if (pendingRestartAt_ && (int32_t)(now - pendingRestartAt_) >= 0) ESP.restart();
  if (pendingPortalAt_ && (int32_t)(now - pendingPortalAt_) >= 0) {
    pendingPortalAt_ = 0;
    openPortal();
    m_.wifiOpening = false;
  }
  updateOrientation(now);
  syncModel(now);
  serviceReconnect(now);
  serviceSchedule(now);
  setBacklightFor(now);
  serviceNodeInfo(now);
  serviceMacros(now);
  // The amplifier stays on while linked and while the screen is awake (on and not dimmed), so the first key beep after a
  // pause is not lost to the amplifier's start-up. It switches off 1.5 s after the screen dims or turns off.
  audio_.setSpeakerWanted(m_.link == Link::Connected || (displayOn_ && !dimmed_));
  render(now);
  vTaskDelay(pdMS_TO_TICKS(4));
}

void App::showSignalAndBattery()
{
  static const char *const level[5] = { "poor", "weak", "fair", "good", "great" };
  char a[40], b[40], msg[48];
  int bars = wifiBars();
  if (bars < 0) snprintf(a, sizeof(a), "Wi-Fi: not connected");
  else if (m_.portrait) snprintf(a, sizeof(a), "Signal: %s", level[bars]);  // the narrow screen has no room for the dBm
  else snprintf(a, sizeof(a), "Signal: %s (%d dBm)", level[bars], rssiDbm_);
  int pct = battery_.percent();
  if (pct < 0) snprintf(b, sizeof(b), "Battery: no reading");
  else if (m_.portrait) snprintf(b, sizeof(b), "%s: %d%%", battery_.charging() ? "Charging" : "Battery", pct);
  else snprintf(b, sizeof(b), "Battery: %d%%%s", pct, battery_.charging() ? " (charging)" : "");
  snprintf(msg, sizeof(msg), "%s\n%s", a, b);
  toast(msg, 3000);
}

int App::wifiBars() const
{
  if (WiFi.status() != WL_CONNECTED) return -1;
  int r = rssiDbm_;
  return r > -55 ? 4 : (r > -65 ? 3 : (r > -75 ? 2 : (r > -85 ? 1 : 0)));
}

// The sensor reports along its own axes; imuRot turns them to the landscape frame (x right, y down). A resting sensor reads
// +1 g toward the sky, so an upright landscape screen shows gy = -1.
void App::updateOrientation(uint32_t now)
{
  if (m_.screen == Screen::TouchTest) {  // the targets are in landscape coordinates
    if (orient_.current() != ui::Orient::Landscape) setOrientation(ui::Orient::Landscape);
    return;
  }
  if (m_.favOpen || m_.macOpen || (m_.screen == Screen::Settings && m_.macEdit >= 0)) {  // the list and the macro editor need the full width: landscape for as long as they are open, then the usual rules again
    lockLandscapeForFavorites();
    return;
  }
  if (cfg_.orient) {
    static const ui::Orient forced[5] = { ui::Orient::Landscape, ui::Orient::Landscape, ui::Orient::Portrait,
                                          ui::Orient::PortraitFlip, ui::Orient::LandscapeFlip };
    if (orient_.current() != forced[cfg_.orient]) setOrientation(forced[cfg_.orient]);
    return;
  }
  if (now - lastImuMs_ < 50 || !imu_.present()) return;
  lastImuMs_ = now;
  float ax, ay, az;
  if (!imu_.read(ax, ay, az)) return;
  imuG_[0] = ax; imuG_[1] = ay; imuG_[2] = az;
  // The sensor's x axis points to the left edge of the landscape strip (calibrated on the board), so mirror it first.
  float bx = -ax, by = ay, gx, gy;
  switch (cfg_.imuRot & 3) {
    case 1: gx = by; gy = -bx; break;
    case 2: gx = -bx; gy = -by; break;
    case 3: gx = -by; gy = bx; break;
    default: gx = bx; gy = by; break;
  }
  ui::Orient before = orient_.current();
  if (orient_.update(gx, gy, now) != before) setOrientation(orient_.current());
}

void App::setOrientation(ui::Orient o)
{
  orient_.force(o);
  const bool wasPortrait = m_.portrait;
  m_.portrait = ui::isPortrait(o);
  if (m_.locked && !lockKeep_ && wasPortrait && !m_.portrait) {  // laid down flat again: the lock has done its job
    autoLocked_ = false;
    setLocked(false);
  }
  m_.pressed = {};
  down_ = {};
  if (touching_) swallow_ = true;  // a finger already down must not act on the new layout
  dirty_ = true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// touch test: targets along the middle row and the middle column (the squash at the edges is what we measure), then four
// off-axis points to check the two axes are independent. Each tap is averaged from touch-down to lift.
// ---------------------------------------------------------------------------------------------------------------------------

void App::touchTestBegin()
{
  static const int16_t XS[] = { 12, 30, 55, 80, 160, 240, 320, 400, 480, 520, 545, 570, 590, 605, 620, 632 };
  static const int16_t YS[] = { 8, 20, 35, 50, 70, 100, 120, 135, 148, 158, 165 };
  ttCount_ = 0;
  for (int16_t x : XS) tt_[ttCount_++] = { x, 86, 0, 0, 0 };
  for (int16_t y : YS) tt_[ttCount_++] = { 320, y, 0, 0, 0 };
  tt_[ttCount_++] = { 30, 30, 0, 0, 0 };
  tt_[ttCount_++] = { 610, 30, 0, 0, 0 };
  tt_[ttCount_++] = { 610, 150, 0, 0, 0 };
  tt_[ttCount_++] = { 30, 150, 0, 0, 0 };
  ttDone_ = ttSamples_ = 0;
  ttSumA_ = ttSumC_ = 0;
  m_.ttTotal = ttCount_;
  m_.ttIndex = 0;
  m_.ttX = tt_[0].x;
  m_.ttY = tt_[0].y;
  m_.toast[0] = 0;
  m_.pressed = {};
  touching_ = false;
  m_.screen = Screen::TouchTest;
  dirty_ = true;
}

void App::touchTestSample(bool down)
{
  if (down) {
    touching_ = true;
    ttSumA_ += touch_.rawAlong;
    ttSumC_ += touch_.rawAcross;
    ttSamples_++;
    return;
  }
  if (!touching_) return;
  touching_ = false;
  if (ttSamples_ < 3) {  // a brush, not a tap
    ttSamples_ = 0;
    ttSumA_ = ttSumC_ = 0;
    return;
  }
  TtPoint &p = tt_[ttDone_];
  p.rawAlong = (int16_t)(ttSumA_ / ttSamples_);
  p.rawAcross = (int16_t)(ttSumC_ / ttSamples_);
  p.n = (uint8_t)min(ttSamples_, 255);
  ttSamples_ = 0;
  ttSumA_ = ttSumC_ = 0;
  if (++ttDone_ >= ttCount_) {
    m_.screen = Screen::Main;
    toast("Touch test done");
  } else {
    m_.ttIndex = ttDone_;
    m_.ttX = tt_[ttDone_].x;
    m_.ttY = tt_[ttDone_].y;
    if (cfg_.keyBeeps) audio_.keyBeep('5');
  }
  dirty_ = true;
}

// One line per target: where it was (landscape x,y), what the controller said (along, across) and the counts we expect from a
// perfect panel (639 - x, 171 - y).
String App::touchTestResult() const
{
  String s = "target_x,target_y,raw_along,raw_across,expect_along,expect_across,samples,mapped_x,mapped_y\n";
  for (int i = 0; i < ttDone_; i++) {
    int mx, my;
    hw::touchToPixel(tt_[i].rawAlong, tt_[i].rawAcross, mx, my);
    s += String(tt_[i].x) + "," + tt_[i].y + "," + tt_[i].rawAlong + "," + tt_[i].rawAcross + "," + (639 - tt_[i].x) + "," +
         (171 - tt_[i].y) + "," + tt_[i].n + "," + mx + "," + my + "\n";
  }
  return s;
}

void App::syncModel(uint32_t now)
{
  snap_ = session_.snapshot();
  Link prev = prevLink_;
  if (snap_.link != prev) {
    prevLink_ = snap_.link;
    if (snap_.link == Link::Connected) {
      if (cfg_.keyBeeps) audio_.chime(true);
      wantUp_ = true;
      arActive_ = arTrying_ = false;
      snprintf(lastNode_, sizeof(lastNode_), "%s", snap_.node);
      if (favs_.touch(snap_.node)) saveFavorites();  // a node we reached goes to the top of the favourites
      if (favs_.needsInfo(snap_.node)) {  // new to us: ask the node listing who it is, a few seconds in so the call settles first
        snprintf(lookupNode_, sizeof(lookupNode_), "%s", snap_.node);
        lookupAt_ = now + 4000;
      }
      Preferences p;
      p.begin("wavestar", false);
      p.putString("last", lastNode_);
      p.end();
      m_.typed[0] = 0;
    } else if (prev == Link::Connected) {
      if (tx_) stopTx();
      if (cfg_.keyBeeps) audio_.chime(false);
      m_.typed[0] = 0;
      if (wantUp_ && arOn() && snap_.endKind != (uint8_t)iax::EndKind::Kicked) {
        // the link dropped and nobody hung up: start the hold-off ladder. A refusal goes straight to the slow stage.
        bool refused = snap_.endKind == (uint8_t)iax::EndKind::Refused;
        snprintf(arNode_, sizeof(arNode_), "%s", lastNode_);
        arActive_ = true;
        arTrying_ = false;
        arAttempts_ = refused ? 20 : 0;
        arNextMs_ = now + (refused ? 600000UL : 5000UL);
      } else if (snap_.endKind == (uint8_t)iax::EndKind::Kicked) {
        wantUp_ = false;  // the far end hung up on us on purpose: stay down
      }
    }
    if (snap_.link != Link::Idle && snap_.link != Link::Failed && m_.favOpen) closeFavorites();
    if (snap_.link != Link::Connected) {  // macros are for a live link only
      macSend_.cancel();
      if (m_.macOpen) closeMacros();
    }
    dirty_ = true;
  }
  m_.link = snap_.link;
  snprintf(m_.node, sizeof(m_.node), "%s", snap_.node);
  if (!booting_) snprintf(m_.status, sizeof(m_.status), "%s", snap_.status);  // the splash shows the Wi-Fi progress
  if (arActive_ && !arTrying_ && (snap_.link == Link::Idle || snap_.link == Link::Failed))
    snprintf(m_.status, sizeof(m_.status), "Reconnecting to %s: try %u, in %us", arNode_, (unsigned)arAttempts_ + 1,
             (unsigned)((int32_t)(arNextMs_ - now) > 0 ? (arNextMs_ - now + 999) / 1000 : 0));
  snprintf(m_.lastNode, sizeof(m_.lastNode), "%s", lastNode_);
  m_.rx = snap_.rx;
  m_.tx = tx_;
  m_.testOn = testOn_;
  m_.testLeft = testOn_ ? (uint8_t)constrain(ui::TEST_MAX_S - (int)((now - testStartMs_) / 1000), 0, ui::TEST_MAX_S) : 0;
  m_.muted = muted_;
  m_.level = (uint8_t)(tx_ ? audio_.txLevel() : audio_.rxLevel());
  if (tx_) {
    int pk = audio_.txPeak();
    if (pk >= peakHold_ || now - peakAt_ > 1200) { peakHold_ = pk; peakAt_ = now; }
    if (audio_.takeTxClip()) clipAt_ = now ? now : 1;
  } else {
    peakHold_ = 0;
    clipAt_ = 0;
    audio_.takeTxClip();
  }
  m_.peak = (uint8_t)peakHold_;
  m_.clip = clipAt_ && now - clipAt_ < 1500;
  m_.connectedSec = snap_.link == Link::Connected ? (now - snap_.connectedSinceMs) / 1000 : 0;
  m_.rttMs = snap_.rttMs;
  m_.legacyAuth = snap_.legacyAuth;
  m_.linkCount = snap_.link == Link::Connected ? snap_.linkCount : -1;
  m_.wifiBars = (int8_t)wifiBars();
  m_.battPct = (int8_t)battery_.percent();
  m_.charging = battery_.charging();
  m_.nowMs = now;
  if (WiFi.status() == WL_CONNECTED) {
    snprintf(m_.ip, sizeof(m_.ip), "%s", WiFi.localIP().toString().c_str());
  } else {
    m_.ip[0] = 0;
    m_.ssid[0] = 0;
  }
  if (toastUntil_ && (int32_t)(now - toastUntil_) >= 0) {
    toastUntil_ = 0;
    m_.toast[0] = 0;
  }
}

void App::render(uint32_t now)
{
  bool active = m_.link != Link::Idle || m_.pressed.act != Act::None || m_.toast[0] || m_.screen == Screen::Boot || (m_.screen == Screen::Settings && m_.tab == ui::TAB_ABOUT);  // About is animated
  uint32_t interval = saver_ ? 1000 : (active ? 50 : 200);
  if (!dirty_ && now - lastRender_ < interval) return;
  dirty_ = false;
  lastRender_ = now;
  gfx::Canvas c(fb_, m_.portrait ? H : W, m_.portrait ? W : H);
  Ui::render(c, m_);
  if (displayOn_) display_.push(fb_, orient_.current());
}

void App::toast(const char *msg, uint32_t ms)
{
  snprintf(m_.toast, sizeof(m_.toast), "%s", msg);
  toastUntil_ = millis() + ms;
  dirty_ = true;
}

static constexpr int SAVER_BACKLIGHT = 2;  // backlight level while the screen saver shows (0 = off, 12 = the dim level)

void App::setBacklightFor(uint32_t now)
{
  if (!displayOn_) return;
  bool idle = cfg_.dimSeconds && now - lastActivity_ > cfg_.dimSeconds * 1000UL && m_.link != Link::Connected;
  // the saver counts idle time whether or not we are linked; any touch, button or talk key ends it
  bool saver = cfg_.saverMin && m_.screen != Screen::Boot && m_.screen != Screen::TouchTest && now - lastActivity_ > cfg_.saverMin * 60000UL;
  if (saver != saver_) {
    saver_ = saver;
    saverSince_ = now;
    dirty_ = true;
  }
  if (saver_) {
    idle = true;
    updateSaverModel(now);
  }
  m_.saver = saver_;
  // saver: as low as it goes while the text stays readable (SAVER_BACKLIGHT); dim: 12
  if (idle != dimmed_ || (idle && saver_ != saverLit_)) {
    dimmed_ = idle;
    saverLit_ = saver_;
    display_.setBacklight(idle ? (saver_ ? SAVER_BACKLIGHT : 12) : cfg_.brightness);
  }
}

void App::startNtp()
{
  if (ntpStarted_ || WiFi.status() != WL_CONNECTED) return;
  configTzTime(cfg_.tz[0] ? cfg_.tz : "UTC0", "pool.ntp.org", "time.nist.gov");
  ntpStarted_ = true;
}

// What the saver shows: the text moves every 15 s; the clock needs NTP (started once Wi-Fi is up) and the configured zone.
void App::updateSaverModel(uint32_t now)
{
  uint16_t slot = (uint16_t)((now - saverSince_) / 15000UL);
  if (slot != m_.saverSlot) {
    m_.saverSlot = slot;
    dirty_ = true;
  }
  m_.reconnecting = arActive_ && arOn() && m_.link != Link::Connected;
  char clk[8] = "";
  time_t t = time(nullptr);
  if (t > 1700000000) {  // before the first sync the clock reads 1970
    struct tm tmv;
    localtime_r(&t, &tmv);
    snprintf(clk, sizeof(clk), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
  }
  if (strcmp(clk, m_.clock)) {
    snprintf(m_.clock, sizeof(m_.clock), "%s", clk);
    dirty_ = true;
  }
}

// ---------------------------------------------------------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------------------------------------------------------

void App::handleButtons(uint32_t now)
{
  // BOOT = hardware talk button
  if (buttons_.pressed(hw::Buttons::Boot)) {
    lastActivity_ = now;
    pttFromButton_ = true;
    pttDown();
  }
  if (buttons_.released(hw::Buttons::Boot) && pttFromButton_) {
    pttFromButton_ = false;
    pttUp();
  }
  // PWR: tap = screen on/off, hold 3 s = power off (on battery; on USB power the board stays up with the screen dark)
  if (buttons_.released(hw::Buttons::Pwr) && !buttons_.heldFor(hw::Buttons::Pwr, 3000)) {
    displayOn_ = !displayOn_;
    display_.setBacklight(displayOn_ ? cfg_.brightness : 0);
    lastActivity_ = now;
    dirty_ = true;
  }
  if (buttons_.heldFor(hw::Buttons::Pwr, 3000)) {
    if (tx_) stopTx();
    userHangup();
    session_.disconnect();
    displayOn_ = false;
    display_.setBacklight(0);
    expander_.setPowerLatch(false);
  }
}

void App::handleTouch(uint32_t now)
{
  if (now - lastTouchPoll_ < 15) return;
  lastTouchPoll_ = now;
  int x = 0, y = 0;
  bool down = touch_.read(x, y);
  if (needLift_) {  // a finger still down from before a restart (the Restart button sits under PTT) must not act on the new screen
    if (down) return;
    needLift_ = false;
  }
  if (m_.screen == Screen::TouchTest) {
    if (down) lastActivity_ = now;
    touchTestSample(down);
    return;
  }
  if (down) {
    lastActivity_ = now;
    { int fx, fy; ui::touchToFrame(orient_.current(), x, y, fx, fy); x = fx; y = fy; }
  }

  if (down && !touching_) {
    touching_ = true;
    touchDowns_++;
    tx0_ = tcx_ = x;
    ty0_ = tcy_ = y;
    touchDownMs_ = now;
    bsClearDone_ = false;
    if (!displayOn_ || dimmed_) {  // the first touch only wakes the screen
      swallow_ = true;
      if (!displayOn_) {
        displayOn_ = true;
        display_.setBacklight(cfg_.brightness);
      }
      dimmed_ = false;
      saver_ = m_.saver = false;
      display_.setBacklight(cfg_.brightness);
      dirty_ = true;
      return;
    }
    swallow_ = false;
    down_ = Ui::hit(m_, x, y);
    favMoved_ = favLong_ = false;
    favLastY_ = y;
    lastHit_ = down_;
    lastTouchXY_ = ((uint32_t)x << 16) | (uint32_t)y;
    m_.pressed = down_;
    gearArmed_ = down_.act == Act::OpenSettings;
    dirty_ = true;
    // the gear acts on release, and so do the list's rows (a drag scrolls them); the digit display waits for a long press
    scrollMoved_ = false;
    scrollLastY_ = y;
    repeatMs_ = now + 450;  // the editor's steppers repeat after this
    const bool onRelease = down_.act == Act::OpenSettings || down_.act == Act::FavPick || down_.act == Act::FavClose || down_.act == Act::Field ||
                           down_.act == Act::MacPick || down_.act == Act::MacClose || down_.act == Act::MacOpen ||
                           down_.act == Act::SchedOpen || down_.act == Act::SchedToggle || (down_.act == Act::Tab && !m_.portrait);
    if (down_.act != Act::None && !onRelease) onAction(down_, false);
  } else if (down && touching_ && !swallow_) {
    tcx_ = x;
    tcy_ = y;
    if (m_.favOpen || m_.macOpen) {  // drag to scroll the list; a tap that stays put picks on release
      const bool fv = m_.favOpen;
      int ms = fv ? ui::FavLayout::maxScroll(m_.favCount) : ui::MacLayout::maxScroll(m_.macCount);
      // a finger that wanders is a scroll only when the list can scroll and the touch began on a row; otherwise it is a tap
      if (ms > 0 && down_.act == (fv ? Act::FavPick : Act::MacPick) && (abs(x - tx0_) > 14 || abs(y - ty0_) > 14)) favMoved_ = true;
      if (favMoved_) {
        int16_t &sc = fv ? m_.favScroll : m_.macScroll;
        sc = (int16_t)constrain(sc - (y - favLastY_), 0, ms);
        m_.pressed = {};
        dirty_ = true;
      }
      favLastY_ = y;
    } else if (down_.act == Act::Field && !favLong_ && now - touchDownMs_ > FAV_LONG_MS && abs(x - tx0_) < 12 && abs(y - ty0_) < 12) {
      favLong_ = true;
      if (m_.link == Link::Connected) openMacros();
      else openFavorites();
    }
    if (gearArmed_ && Ui::hit(m_, x, y).act != Act::OpenSettings) {  // slid off the gear: cancel and drop the highlight
      gearArmed_ = false;
      m_.pressed = {};
      dirty_ = true;
    }
    if (down_.act == Act::Tab && !m_.portrait) {  // the tab rail scrolls under a finger that moves; a tap that stays put picks on release
      if (abs(y - ty0_) > 8) scrollMoved_ = true;
      if (scrollMoved_) {
        m_.tabScroll = (int16_t)constrain(m_.tabScroll - (y - scrollLastY_), 0, Ui::tabMaxScroll());
        m_.pressed = {};
        dirty_ = true;
      }
      scrollLastY_ = y;
    }
    if (down_.act == Act::MacOpen) {  // the Macros tab's list scrolls under a finger that moves; a tap that stays put opens on release
      if (abs(y - ty0_) > 8) scrollMoved_ = true;
      if (scrollMoved_) {
        m_.macTabScroll = (int16_t)constrain(m_.macTabScroll - (y - scrollLastY_), 0, Ui::macTabMaxScroll(m_));
        m_.pressed = {};
        dirty_ = true;
      }
      scrollLastY_ = y;
    }
    if (down_.act >= Act::SchedHourDn && down_.act <= Act::SchedDurUp && (int32_t)(now - repeatMs_) >= 0 && Ui::hit(m_, x, y) == down_) {
      repeatMs_ = now + 110;
      onAction(down_, false);
    }
    Hit d = Ui::drag(m_, down_, x, y);
    if (d.act != Act::None) onAction(d, true);
    if (down_.act == Act::Backspace && !bsClearDone_ && now - touchDownMs_ > KEY_BS_CLEAR_MS) {
      bsClearDone_ = true;
      m_.typed[0] = 0;
      dirty_ = true;
    }
  } else if (!down && touching_) {
    touching_ = false;
    if (!swallow_) {
      const bool wasFav = m_.favOpen || m_.macOpen;
      if (wasFav && !favMoved_ && (down_.act == Act::FavPick || down_.act == Act::FavClose || down_.act == Act::MacPick || down_.act == Act::MacClose))
        onAction(down_, false);
      if ((down_.act == Act::MacOpen || down_.act == Act::SchedOpen || down_.act == Act::SchedToggle || (down_.act == Act::Tab && !m_.portrait)) && !scrollMoved_ &&
          Ui::hit(m_, tcx_, tcy_) == down_)
        onAction(down_, false);
      if (down_.act == Act::Ptt && !cfg_.pttLatch) pttUp();
      if (down_.act == Act::OpenSettings && gearArmed_) {
        onAction(down_, false);  // lifted on the gear: open (sliding off cancels)
        tx0_ = tcx_;             // not also a swipe
      }
      // a long sideways swipe on the main screen opens the settings, and back
      int dx = tcx_ - tx0_, dy = tcy_ - ty0_;
      bool sliderOrPtt = (down_.act >= Act::Eq1 && down_.act <= Act::Eq5) || down_.act == Act::Volume || down_.act == Act::Ptt || down_.act == Act::MicGain || down_.act == Act::Brightness || down_.act == Act::MicTrim;
      if (!m_.locked && !sliderOrPtt && !wasFav && abs(dx) > (m_.portrait ? 100 : 140) && abs(dy) < 60) {
        if (m_.screen == Screen::Main && dx < 0) {
          m_.screen = Screen::Settings;
          m_.tab = 0;
        }
        else if (m_.screen == Screen::Settings && dx > 0) onAction({ Act::Back, 0 }, false);
      }
    }
    m_.pressed = {};
    down_ = {};
    dirty_ = true;
  }
}

void App::onAction(const Hit &h, bool fromDrag)
{
  switch (h.act) {
    case Act::Key: onKey((char)h.arg); break;
    case Act::Backspace: {
      size_t n = strlen(m_.typed);
      if (n) m_.typed[n - 1] = 0;
      if (cfg_.keyBeeps) audio_.keyBeep('0');
      break;
    }
    case Act::FavPick:
      if (h.arg >= 0 && h.arg < m_.favCount) {
        snprintf(m_.typed, sizeof(m_.typed), "%s", m_.fav[h.arg].node);
        if (cfg_.keyBeeps) audio_.keyBeep('5');
      }
      closeFavorites();
      break;
    case Act::FavClose: closeFavorites(); break;
    case Act::MacPick:
      if (h.arg >= 0 && h.arg < macs_.count() && m_.link == Link::Connected) {
        if (macSend_.add(macs_.at(h.arg).digits, millis())) {
          char t[40];
          snprintf(t, sizeof(t), "Sending %s", macs_.at(h.arg).desc[0] ? macs_.at(h.arg).desc : macs_.at(h.arg).digits);
          toast(t, 1500);
        } else toast("Still sending: wait a moment", 1500);
      }
      if (!cfg_.macroKeep) closeMacros();
      break;
    case Act::MacClose: closeMacros(); break;
    case Act::MacOpen:
      if (h.arg == macs_.count()) {  // the Add row: a new macro, straight into the editor
        if (macs_.add() < 0) { toast("The list holds 16 macros"); break; }
        syncMacModel();
        macOpenEditor(h.arg);
      } else if (h.arg >= 0 && h.arg < macs_.count()) {
        m_.macSel = (int8_t)h.arg;  // a tap only selects; Execute sends, Edit edits
      }
      break;
    case Act::MacEditSel:
      if (m_.macSel >= 0 && m_.macSel < macs_.count()) macOpenEditor(m_.macSel);
      break;
    case Act::MacExec:
      if (m_.macSel >= 0 && m_.macSel < macs_.count()) {
        if (m_.link != Link::Connected) toast("Connect first to send a macro", 1500);
        else if (macSend_.add(macs_.at(m_.macSel).digits, millis())) {
          char t[40];
          snprintf(t, sizeof(t), "Sending %s", macs_.at(m_.macSel).desc[0] ? macs_.at(m_.macSel).desc : macs_.at(m_.macSel).digits);
          toast(t, 1500);
        } else toast("Still sending: wait a moment", 1500);
      }
      break;
    case Act::MacDone: macFinishEdit(); break;
    case Act::MacDelete:
      if (m_.macEdit >= 0) macs_.removeAt(m_.macEdit);
      m_.macEdit = -1;
      m_.macSel = -1;
      saveMacros();
      syncMacModel();
      break;
    case Act::MacField:
      m_.macField = (uint8_t)(h.arg ? 1 : 0);
      break;
    case Act::MacKey: macKey((char)h.arg); break;
    case Act::MacKeep:
      cfg_.macroKeep = m_.macKeep = !m_.macKeep;
      cfgDirty_ = true;
      break;
    case Act::Field: break;  // only a long press does anything (see handleTouch)
    case Act::Connect: onConnectPressed(); break;
    case Act::Ptt: pttDown(); break;
    case Act::TestTone:
      m_.testTone = (uint8_t)constrain(h.arg, 0, ui::TEST_TONES - 1);
      if (testOn_) audio_.setTestTone(ui::TEST_HZ[m_.testTone], ui::TEST_DB[m_.testLevel]);
      break;
    case Act::TestLevel:
      m_.testLevel = (uint8_t)constrain(h.arg, 0, ui::TEST_LEVELS - 1);
      if (testOn_) audio_.setTestTone(ui::TEST_HZ[m_.testTone], ui::TEST_DB[m_.testLevel]);
      break;
    case Act::TestPtt:
      if (testOn_) stopTx();
      else if (m_.link != Link::Connected) toast("Connect to a node first");
      else if (tx_) toast("Already transmitting");
      else {
        audio_.setTestTone(ui::TEST_HZ[m_.testTone], ui::TEST_DB[m_.testLevel]);
        testOn_ = true;
        testStartMs_ = millis();
        startTx();
      }
      break;
    case Act::Mute: toggleMute(); break;
    case Act::Status: showSignalAndBattery(); break;
    case Act::OpenSettings: m_.screen = Screen::Settings; m_.tab = 0; break;
    case Act::Back:
      if (m_.screen == Screen::WifiSetup) closePortal();
      else {
        if (m_.macEdit >= 0) macFinishEdit();
        m_.screen = Screen::Main;
        m_.schedEdit = -1;
        cfg_.brightness = m_.brightness;
        cfg_.save();
      }
      break;
    case Act::Volume:
      cfg_.volume = m_.volume = (uint8_t)h.arg;
      audio_.setVolume(h.arg);
      cfgDirty_ = true;
      break;
    case Act::MicGain:
      cfg_.micGain = m_.micGain = (uint8_t)h.arg;
      audio_.setMicGain(h.arg);
      cfgDirty_ = true;
      break;
    case Act::MicMode:
      cfg_.micChannel = m_.micMode = (uint8_t)constrain(h.arg, 0, 3);
      audio_.setMicChannel(cfg_.micChannel);
      cfgDirty_ = true;
      break;
    case Act::MicTrim: {
      int v = abs(h.arg - 50) <= 2 ? 50 : h.arg;  // a little magnetism at 0 dB
      cfg_.micTrim = m_.micTrim = (uint8_t)constrain(v, 0, 100);
      audio_.setMicTrim(cfg_.micTrim);
      cfgDirty_ = true;
      break;
    }
    case Act::Brightness:
      m_.brightness = (uint8_t)max(5, h.arg);
      cfg_.brightness = m_.brightness;
      display_.setBacklight(cfg_.brightness);
      cfgDirty_ = true;
      break;
    case Act::PttMode:
      cfg_.pttLatch = m_.pttLatch = !m_.pttLatch;
      cfgDirty_ = true;
      break;
    case Act::SchedOpen:
      if (h.arg >= 0 && h.arg < ui::SCHED_MAX) m_.schedEdit = (int8_t)h.arg;
      break;
    case Act::SchedToggle:
    case Act::SchedOn: {
      int i = h.act == Act::SchedOn ? m_.schedEdit : h.arg;
      if (i >= 0 && i < ui::SCHED_MAX) {
        m_.sched[i].on = !m_.sched[i].on;
        schedSaveRow(i);
      }
      break;
    }
    case Act::SchedDone: m_.schedEdit = -1; break;
    case Act::SchedClear:
      if (m_.schedEdit >= 0) {
        m_.sched[m_.schedEdit] = ui::SchedRow();
        schedSaveRow(m_.schedEdit);
      }
      break;
    case Act::SchedHourDn: case Act::SchedHourUp: case Act::SchedMinDn: case Act::SchedMinUp:
    case Act::SchedDurDn: case Act::SchedDurUp: case Act::SchedAction: case Act::SchedKey: {
      int i = m_.schedEdit;
      if (i < 0 || i >= ui::SCHED_MAX) break;
      ui::SchedRow &r = m_.sched[i];
      switch (h.act) {
        case Act::SchedHourDn: r.hour = (uint8_t)((r.hour + 23) % 24); break;
        case Act::SchedHourUp: r.hour = (uint8_t)((r.hour + 1) % 24); break;
        case Act::SchedMinDn: r.minute = (uint8_t)((r.minute + 59) % 60); break;
        case Act::SchedMinUp: r.minute = (uint8_t)((r.minute + 1) % 60); break;
        case Act::SchedDurDn: case Act::SchedDurUp: {
          int k = 0;  // the step at or just below the current value (the web page may have set an odd one)
          for (int j = 0; j < ui::SCHED_DUR_COUNT; j++)
            if (ui::SCHED_DURS[j] <= r.dur) k = j;
          bool exact = ui::SCHED_DURS[k] == r.dur;
          if (h.act == Act::SchedDurUp) k++;
          else if (exact) k--;
          r.dur = ui::SCHED_DURS[constrain(k, 0, ui::SCHED_DUR_COUNT - 1)];
          break;
        }
        case Act::SchedAction: r.restart = h.arg == 1; break;
        default: {  // SchedKey
          size_t n = strlen(r.node);
          if (h.arg == '<') {
            if (n) r.node[n - 1] = 0;
          } else if (n < 8) {
            r.node[n] = (char)h.arg;
            r.node[n + 1] = 0;
          }
          if (cfg_.keyBeeps) audio_.keyBeep((char)(h.arg == '<' ? '0' : h.arg));
        }
      }
      schedSaveRow(i);
      break;
    }
    case Act::Tab: m_.tab = (uint8_t)constrain(h.arg, 0, ui::TAB_COUNT - 1); break;
    case Act::EqFlat:
      for (int i = 0; i < 5; i++) cfg_.eq[i] = m_.eq[i] = 50;
      audio_.setTxEq(cfg_.eq);
      cfgDirty_ = true;
      break;
    case Act::Eq1: case Act::Eq2: case Act::Eq3: case Act::Eq4: case Act::Eq5: {
      int b = (int)h.act - (int)Act::Eq1;
      // a little magnetism at the flat mark, so 0 dB is easy to hit
      int v = abs(h.arg - 50) <= 2 ? 50 : h.arg;
      cfg_.eq[b] = m_.eq[b] = (uint8_t)v;
      audio_.setTxEq(cfg_.eq);
      cfgDirty_ = true;
      break;
    }
    case Act::AutoReconnect:
      cfg_.autoReconnect = m_.autoReconnect = !m_.autoReconnect;
      if (!arOn()) arActive_ = false;
      cfgDirty_ = true;
      break;
    case Act::Saver:
      cfg_.saverMin = m_.saverMin = (uint8_t)h.arg;
      cfgDirty_ = true;
      break;
    case Act::PttLock:
      cfg_.pttLock = m_.pttLock = !m_.pttLock;
      cfgDirty_ = true;
      break;
    case Act::Lock:
      setLocked(!m_.locked);
      autoLocked_ = false;
      lockKeep_ = m_.locked && !m_.portrait;  // locked by hand while flat: the user wants it locked until they say otherwise
      break;
    case Act::KeyBeeps:
      cfg_.keyBeeps = m_.keyBeeps = !m_.keyBeeps;
      cfgDirty_ = true;
      break;
    case Act::UpdCheck: {
      if (m_.updState == 1) break;
      m_.updState = 1;
      m_.updMsg[0] = 0;
      dirty_ = true;
      lastRender_ = 0;
      render(millis());  // "Checking..." first: the request blocks this task for a moment
      String r;
      updateCheck(r);
      break;
    }
    case Act::UpdChannel: {  // Stable | Pre-Release: remember it and look again, since the list depends on it
      bool pre = h.arg == 1;
      if (pre == m_.updPre || m_.updState == 1) break;
      cfg_.updPre = m_.updPre = pre;
      cfgDirty_ = true;
      m_.updState = 1;
      m_.updMsg[0] = 0;
      dirty_ = true;
      lastRender_ = 0;
      render(millis());
      String r;
      updateCheck(r);
      break;
    }
    case Act::UpdOlder:
      if (m_.updSel + 1 < m_.updCount) m_.updSel++;
      break;
    case Act::UpdNewer:
      if (m_.updSel > 0) m_.updSel--;
      break;
    case Act::UpdInstall:
      if (m_.updState == 2 && m_.updCount > 0 && m_.updRel[m_.updSel] != 0) {
        String r;
        command("update", m_.updTags[m_.updSel], r);
        if (!updPending_) snprintf(m_.updMsg, sizeof(m_.updMsg), "%s", r.c_str());
      }
      break;
    case Act::Restart:
      m_.restarting = true;  // show it, then reboot on a later pass so the colour gets painted
      pendingRestartAt_ = millis() + 300;
      break;
    case Act::WifiSetup:
      m_.wifiOpening = true;  // show it, then start the portal on a later pass (it blocks for a moment)
      pendingPortalAt_ = millis() + 200;
      break;
    default: break;
  }
  (void)fromDrag;
}

void App::onKey(char c)
{
  size_t n = strlen(m_.typed);
  if (m_.link == Link::Connected) {  // while linked the keypad is a DTMF pad (e.g. *3 connects another node on a hub)
    macClearAt_ = 0;  // what is typed by hand stays
    dtmfOut(c, cfg_.keyBeeps);
    return;
  }
  if (!isdigit((unsigned char)c)) {
    toast("Letters are only sent once connected");
    return;
  }
  if (n >= 8) {
    toast("Node numbers have at most 8 digits");
    return;
  }
  m_.typed[n] = c;
  m_.typed[n + 1] = 0;
  if (cfg_.keyBeeps) audio_.keyBeep(c);
}

void App::userHangup() { wantUp_ = arActive_ = arTrying_ = false; schedPhase_ = SP_None; }  // a hang-up by hand also cancels a running scheduled stay

// Hold-off ladder after a drop: 10 tries 5 s apart, then 10 tries 60 s apart, then one try every 10 minutes, until linked or cancelled.
void App::serviceReconnect(uint32_t now)
{
  if (!arActive_ || !arOn()) return;
  bool idle = m_.link == Link::Idle || m_.link == Link::Failed;
  if (!idle) {  // a try is in progress (or we are linked)
    if (arTrying_) arBusy_ = true;
    return;
  }
  if (arTrying_) {  // idle again: the try ended without a link (the session may take a moment to leave Idle after connect())
    if (!arBusy_ && now - arNextMs_ < 3000) return;
    arTrying_ = arBusy_ = false;
    if (snap_.endKind == (uint8_t)iax::EndKind::Kicked) {  // hung up on us: stop trying
      arActive_ = wantUp_ = false;
      dirty_ = true;
      return;
    }
    if (snap_.endKind == (uint8_t)iax::EndKind::Refused && arAttempts_ < 20) arAttempts_ = 20;  // busy or rejected: slow stage
    uint32_t wait = arAttempts_ < 10 ? 5000UL : (arAttempts_ < 20 ? 60000UL : 600000UL);
    arNextMs_ = now + wait;
    dirty_ = true;
    return;
  }
  if ((int32_t)(now - arNextMs_) < 0) return;
  if (WiFi.status() != WL_CONNECTED) {  // no network is not a failed try: look again shortly
    arNextMs_ = now + 2000;
    return;
  }
  if (arAttempts_ < 255) arAttempts_++;
  arTrying_ = true;
  arBusy_ = false;
  arNextMs_ = now;
  session_.connect(arNode_);
}

// ---------------------------------------------------------------------------------------------------------------------------
// scheduler
// ---------------------------------------------------------------------------------------------------------------------------

static_assert(ui::SCHED_MAX == sched::MAX, "the UI and the scheduler must agree on the number of events");

// config text -> events and the rows the UI shows
void App::schedSync()
{
  for (int i = 0; i < sched::MAX; i++) {
    if (!sched::parse(cfg_.ev[i], sev_[i])) sev_[i] = sched::Event();
    ui::SchedRow &r = m_.sched[i];
    r.on = sev_[i].on;
    r.restart = sev_[i].restart;
    r.hour = sev_[i].hour;
    r.minute = sev_[i].minute;
    r.dur = sev_[i].durMin;
    snprintf(r.node, sizeof(r.node), "%s", sev_[i].node);
    srun_.forget(i);
  }
}

// an edit on the device: row -> config text (saved with the other settings) and the live event
void App::schedSaveRow(int i)
{
  const ui::SchedRow &r = m_.sched[i];
  sched::Event e;
  e.on = r.on;
  e.restart = r.restart;
  e.hour = r.hour;
  e.minute = r.minute;
  e.durMin = r.dur;
  snprintf(e.node, sizeof(e.node), "%s", r.node);
  bool unused = !e.on && !e.restart && !e.node[0] && !e.hour && !e.minute && !e.durMin;
  if (unused) cfg_.ev[i][0] = 0;
  else sched::format(e, cfg_.ev[i], sizeof(cfg_.ev[i]));
  sev_[i] = e;
  srun_.forget(i);
  cfgDirty_ = true;
  dirty_ = true;
}

void App::schedDial(uint32_t now)
{
  session_.connect(schedNode_);
  schedPhase_ = SP_Running;
  schedEndMs_ = schedDur_ ? now + (uint32_t)schedDur_ * 60000UL : 0;
}

// An event is due. A connect event leaves the current node (remembering it if we were linked), calls its own node and, after the
// stay, drops it and goes back. Two events in a row keep the first one's memory: the "before" is what we had before any of them.
void App::schedStart(int i, uint32_t now)
{
  const sched::Event &e = sev_[i];
  if (tx_) stopTx();
  if (e.restart) {
    userHangup();
    session_.disconnect();
    toast("Scheduled restart");
    pendingRestartAt_ = millis() + 800;  // give the hang-up a moment to leave
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    toast("Scheduled connect skipped: no Wi-Fi", 3000);
    return;
  }
  bool had = schedPhase_ != SP_None ? schedHadLink_ : m_.link == Link::Connected;
  char prior[12];
  snprintf(prior, sizeof(prior), "%s", schedPhase_ != SP_None ? schedPrior_ : (m_.link == Link::Connected ? snap_.node : ""));
  bool onNode = m_.link == Link::Connected && !strcmp(snap_.node, e.node);
  bool busy = m_.link != Link::Idle && m_.link != Link::Failed;
  userHangup();  // clears every redial and the old schedule state; the new state is set below
  schedHadLink_ = had && prior[0];
  snprintf(schedPrior_, sizeof(schedPrior_), "%s", prior);
  snprintf(schedNode_, sizeof(schedNode_), "%s", e.node);
  schedKeep_ = schedHadLink_ && !strcmp(prior, e.node);  // already on it before we began: nothing to drop or restore
  schedDur_ = e.durMin;
  char t[40];
  snprintf(t, sizeof(t), "Scheduled: node %s", e.node);
  toast(t, 3000);
  if (onNode) {
    wantUp_ = true;
    schedPhase_ = SP_Running;
    schedEndMs_ = schedDur_ ? now + (uint32_t)schedDur_ * 60000UL : 0;
  } else if (busy) {
    session_.disconnect();
    schedPhase_ = SP_Dial;
    schedWaitMs_ = now;
  } else {
    schedDial(now);
  }
}

// The stay is over: drop the node, and if we were linked when the event began, call that node again.
void App::schedEnd(uint32_t now)
{
  if (tx_) stopTx();
  bool keep = schedKeep_;
  arActive_ = arTrying_ = wantUp_ = false;
  if (keep) {
    schedPhase_ = SP_None;
    return;
  }
  session_.disconnect();
  schedPhase_ = schedHadLink_ ? SP_Return : SP_None;
  schedWaitMs_ = now;
  toast(schedHadLink_ ? "Scheduled stay over: going back" : "Scheduled stay over", 3000);
}

void App::serviceSchedule(uint32_t now)
{
  startNtp();
  const bool idle = m_.link == Link::Idle || m_.link == Link::Failed;
  switch (schedPhase_) {
    case SP_Dial:  // waiting for the old link to close
      if ((idle && now - schedWaitMs_ > 800) || now - schedWaitMs_ > 15000) schedDial(now);
      break;
    case SP_Running:
      if (schedEndMs_ && (int32_t)(now - schedEndMs_) >= 0) schedEnd(now);
      break;
    case SP_Return:
      if (idle && now - schedWaitMs_ > 800) {
        schedPhase_ = SP_None;
        if (WiFi.status() == WL_CONNECTED) session_.connect(schedPrior_);
      } else if (now - schedWaitMs_ > 60000) {
        schedPhase_ = SP_None;
      }
      break;
    default: break;
  }
  if (now - schedTickMs_ < 1000) return;
  schedTickMs_ = now;
  time_t t = time(nullptr);
  if (t < 1700000000) return;  // the clock is not set yet
  struct tm tmv;
  localtime_r(&t, &tmv);
  int day = tmv.tm_year * 400 + tmv.tm_yday, minute = tmv.tm_hour * 60 + tmv.tm_min, i;
  while ((i = srun_.due(sev_, sched::MAX, day, minute)) >= 0) schedStart(i, now);
}

void App::onConnectPressed()
{
  if (m_.link == Link::Connected || m_.link == Link::Calling || m_.link == Link::Authenticating || m_.link == Link::Resolving) {
    if (tx_) stopTx();
    userHangup();
    session_.disconnect();
    return;
  }
  if (arActive_ && (m_.link == Link::Idle || m_.link == Link::Failed) && !m_.typed[0]) {  // Connect while a redial is pending: cancel it
    userHangup();
    toast("Auto reconnect stopped");
    return;
  }
  userHangup();
  const char *node = m_.typed[0] ? m_.typed : lastNode_;
  if (!node[0]) {
    toast("Enter a node number");
    return;
  }
  if (!Config::validNode(node)) {
    toast("Not a valid node number");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    toast("No Wi-Fi connection");
    return;
  }
  if (cfg_.authMode == Config::AUTH_NODE && !cfg_.node[0]) toast("Tip: set your node number on the web page", 3000);
  session_.connect(node);
  m_.typed[0] = 0;
}

void App::pttDown()
{
  if (m_.link != Link::Connected) {
    toast("Connect to a node first");
    return;
  }
  if (cfg_.pttLatch) {
    if (tx_) stopTx();
    else startTx();
  } else {
    startTx();
  }
}

void App::pttUp()
{
  if (!cfg_.pttLatch && tx_) stopTx();
}

// Mute silences what we send but changes nothing else: a transmission in progress stays keyed and carries silence, so a
// sneeze or a passing siren can be hidden without dropping the channel (the usual case is latched TALK). The speaker is untouched.
void App::toggleMute()
{
  muted_ = !muted_;
  audio_.setMicMuted(muted_);
  toast(muted_ ? "Microphone muted" : "Microphone on");
  dirty_ = true;
}

void App::setLocked(bool on)
{
  if (on) {
    if (m_.favOpen) closeFavorites();
    if (m_.macOpen) closeMacros();
    if (m_.macEdit >= 0) macFinishEdit();
    if (m_.screen == Screen::Settings) m_.screen = Screen::Main;
  }
  m_.locked = on;
  if (!on) lockKeep_ = false;
  dirty_ = true;
}

void App::startTx()
{
  if (tx_) return;
  tx_ = true;
  txStartMs_ = millis();
  if (cfg_.pttLock && pttFromButton_ && m_.portrait && !m_.locked) {  // talking with the hardware button while held upright: no stray taps
    setLocked(true);
    autoLocked_ = true;
  }
  session_.key(true);
  audio_.setTx(true);
}

void App::stopTx()
{
  if (!tx_) return;
  tx_ = false;
  if (testOn_) {
    testOn_ = false;
    audio_.setTestTone(0);
  }
  if (autoLocked_) {
    autoLocked_ = false;
    setLocked(false);
  }
  audio_.setTx(false);
  session_.key(false);
}

// ---------------------------------------------------------------------------------------------------------------------------
// web API
// ---------------------------------------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------------------------------------
// favourites
// ---------------------------------------------------------------------------------------------------------------------------

void App::loadFavorites()
{
  Preferences p;
  p.begin("wavestar", true);
  String t = p.getString("fav", "");
  p.end();
  favs_.parse(t.c_str());
}

void App::saveFavorites()
{
  static char buf[fav::MAX * (fav::NODE_LEN + fav::LABEL_LEN + fav::SERVER_LEN + fav::DESC_LEN + fav::LOC_LEN + 8) + 1];
  favs_.serialize(buf, sizeof(buf));
  Preferences p;
  p.begin("wavestar", false);
  if (p.getString("fav", "\x01") != buf) p.putString("fav", buf);  // flash is written only when the list changed
  p.end();
}

void App::syncFavModel()
{
  m_.favCount = (uint8_t)favs_.count();
  for (int i = 0; i < favs_.count(); i++) {
    const fav::Entry &e = favs_.at(i);
    ui::FavRow &r = m_.fav[i];
    snprintf(r.node, sizeof(r.node), "%s", e.node);
    snprintf(r.label, sizeof(r.label), "%s", e.label);
    snprintf(r.server, sizeof(r.server), "%s", e.server);
    snprintf(r.desc, sizeof(r.desc), "%s", e.desc);
    snprintf(r.loc, sizeof(r.loc), "%s", e.loc);
    r.keep = e.keep;
  }
  int ms = ui::FavLayout::maxScroll(m_.favCount);
  if (m_.favScroll > ms) m_.favScroll = (int16_t)ms;
}

void App::lockLandscapeForFavorites()
{
  ui::Orient o = orient_.current();
  if (ui::isPortrait(o)) o = cfg_.orient == 4 ? ui::Orient::LandscapeFlip : ui::Orient::Landscape;
  if (o != orient_.current()) setOrientation(o);
}

void App::openFavorites()
{
  if (m_.link != Link::Idle && m_.link != Link::Failed) return;  // while linked the digit display is the DTMF pad
  if (favs_.count() == 0) {
    toast("No favorites yet: nodes you connect to are added", 3000);
    return;
  }
  syncFavModel();
  m_.favScroll = 0;
  m_.favOpen = true;
  m_.pressed = {};
  lockLandscapeForFavorites();  // now, so no frame is drawn in the old orientation
  dirty_ = true;
}

void App::closeFavorites()
{
  m_.favOpen = false;
  m_.pressed = {};
  dirty_ = true;
}

// A node we have just connected to has no name yet: ask the node listing, once the call has settled.
void App::serviceNodeInfo(uint32_t now)
{
  if (lookupNode_[0] && (int32_t)(now - lookupAt_) >= 0) {
    if (nodeinfo::request(lookupNode_)) lookupNode_[0] = 0;
    else if (!fav::validNode(lookupNode_) || WiFi.status() != WL_CONNECTED) lookupNode_[0] = 0;
    else lookupAt_ = now + 3000;  // a lookup is still running: try again shortly
  }
  char node[12];
  bool ok;
  fav::NodeInfo info;
  if (nodeinfo::take(node, sizeof(node), ok, info) && ok && favs_.fillBlank(node, info)) {
    saveFavorites();
    if (m_.favOpen) syncFavModel();
    dirty_ = true;
  }
}

String App::wifiText()
{
  return String(wifiStore_.serializeApi().c_str());
}

bool App::applyWifi(const String &body, String &err)
{
  std::string e;
  if (!wifiStore_.parseApi(body.c_str(), e)) {
    err = e.c_str();
    return false;
  }
  wifi::save(wifiStore_);
  if (!portal_ && link_.state() == WifiLink::State::Trying) link_.start(0, millis());  // the list changed under the attempt
  err = "The network in use changes at the next restart.";
  return true;
}

String App::favoritesText()
{
  static char buf[fav::MAX * (fav::NODE_LEN + fav::LABEL_LEN + fav::SERVER_LEN + fav::DESC_LEN + fav::LOC_LEN + 8) + 1];
  favs_.serialize(buf, sizeof(buf));
  return String(buf);
}

bool App::applyFavorites(const String &body, String &err)
{
  int skipped = favs_.parse(body.c_str());
  saveFavorites();
  if (m_.favOpen) closeFavorites();  // the open list would show the old one
  dirty_ = true;
  if (skipped) err = String(skipped) + " line(s) skipped (node numbers are 1 to 8 digits, no repeats)";
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// macros
// ---------------------------------------------------------------------------------------------------------------------------

static constexpr size_t MAC_TEXT_MAX = macro::MAX * (macro::DESC_LEN + macro::DIGITS_LEN + 4) + 1;

void App::loadMacros()
{
  Preferences p;
  p.begin("wavestar", true);
  String t = p.getString("mac", "");
  p.end();
  macs_.parse(t.c_str());
  syncMacModel();
}

void App::saveMacros()
{
  static char buf[MAC_TEXT_MAX];
  macs_.serialize(buf, sizeof(buf));
  Preferences p;
  p.begin("wavestar", false);
  if (p.getString("mac", "\x01") != buf) p.putString("mac", buf);  // flash is written only when the list changed
  p.end();
}

void App::syncMacModel()
{
  m_.macCount = (uint8_t)macs_.count();
  for (int i = 0; i < macs_.count(); i++) {
    snprintf(m_.mac[i].desc, sizeof(m_.mac[i].desc), "%s", macs_.at(i).desc);
    snprintf(m_.mac[i].digits, sizeof(m_.mac[i].digits), "%s", macs_.at(i).digits);
  }
  int ms = ui::MacLayout::maxScroll(m_.macCount);
  if (m_.macScroll > ms) m_.macScroll = (int16_t)ms;
  ms = Ui::macTabMaxScroll(m_);
  if (m_.macTabScroll > ms) m_.macTabScroll = (int16_t)ms;
  if (m_.macEdit >= m_.macCount) m_.macEdit = -1;
  if (m_.macSel >= m_.macCount) m_.macSel = -1;
  dirty_ = true;
}

void App::openMacros()
{
  if (m_.link != Link::Connected) return;
  if (macs_.count() == 0) {
    toast("No macros yet: add them in Settings > Macros", 3000);
    return;
  }
  syncMacModel();
  m_.macScroll = 0;
  m_.macOpen = true;
  m_.pressed = {};
  lockLandscapeForFavorites();  // now, so no frame is drawn in the old orientation
  dirty_ = true;
}

void App::closeMacros()
{
  m_.macOpen = false;
  m_.pressed = {};
  dirty_ = true;
}

void App::macOpenEditor(int i)
{
  m_.macSel = (int8_t)i;
  m_.macEdit = (int8_t)i;
  m_.macField = 0;
  m_.macShift = !macs_.at(i).desc[0];
  lockLandscapeForFavorites();  // now, so no frame is drawn in the old orientation
}

void App::macFinishEdit()
{
  int i = m_.macEdit;
  m_.macEdit = -1;
  if (i >= 0 && i < macs_.count()) {
    macro::Entry &e = macs_.at(i);
    macro::cleanDesc(e.desc, sizeof(e.desc), e.desc);
    if (!e.digits[0]) {  // nothing to send: not kept
      if (e.desc[0]) toast("Macro dropped: it has no digits", 2500);
      macs_.removeAt(i);
      m_.macSel = -1;
    }
  }
  saveMacros();
  syncMacModel();
}

void App::macKey(char ch)
{
  int i = m_.macEdit;
  if (i < 0 || i >= macs_.count()) return;
  if (ch == 14) {  // shift
    m_.macShift = !m_.macShift;
    return;
  }
  macro::Entry &e = macs_.at(i);
  const bool dig = m_.macField == 1;
  char *buf = dig ? e.digits : e.desc;
  const size_t cap = dig ? sizeof(e.digits) : sizeof(e.desc), n = strlen(buf);
  if (ch == '\b') {
    if (n) buf[n - 1] = 0;
  } else {
    if (dig) {
      if (ch >= 'a' && ch <= 'd') ch = (char)(ch - 'a' + 'A');
      if (!macro::validDigit(ch)) return;
    } else if (m_.macShift && ch >= 'a' && ch <= 'z') {
      ch = (char)(ch - 'a' + 'A');
    }
    if (n + 1 >= cap) {
      toast("20 characters at most", 1200);
      return;
    }
    buf[n] = ch;
    buf[n + 1] = 0;
  }
  if (!dig) {  // a capital at the start of the description and of each word, unless shift was toggled by hand
    size_t k = strlen(e.desc);
    m_.macShift = k == 0 || e.desc[k - 1] == ' ';
  }
  if (cfg_.keyBeeps) audio_.keyBeep(macro::validDigit(ch) ? ch : '5');
  syncMacModel();
}

void App::dtmfOut(char c, bool beep)
{
  size_t n = strlen(m_.typed);
  session_.dtmf(c);
  if (n >= sizeof(m_.typed) - 1) {
    memmove(m_.typed, m_.typed + 1, n);
    n--;
  }
  m_.typed[n] = c;
  m_.typed[n + 1] = 0;
  if (beep) audio_.keyBeep(c);
  dirty_ = true;
}

// one digit at a time, so each is a tone of its own (the IAX client ends a tone when the next one begins)
void App::serviceMacros(uint32_t now)
{
  if (macClearAt_ && (int32_t)(now - macClearAt_) >= 0 && !macSend_.busy()) {  // 3 s after the last digit: clear the display
    macClearAt_ = 0;
    m_.typed[0] = 0;
    dirty_ = true;
  }
  if (!macSend_.busy()) return;
  if (m_.link != Link::Connected) {
    macSend_.cancel();
    return;
  }
  char c = macSend_.next(now);
  if (c) {
    dtmfOut(c, cfg_.keyBeeps);  // the tone is heard on the speaker as it goes out, if key beeps are on
    macClearAt_ = now + 3000;
  }
}

String App::macrosText()
{
  static char buf[MAC_TEXT_MAX];
  macs_.serialize(buf, sizeof(buf));
  return String(buf);
}

bool App::applyMacros(const String &body, String &err)
{
  int skipped = macs_.parse(body.c_str());
  saveMacros();
  m_.macEdit = -1;
  if (m_.macOpen) closeMacros();  // the open list would show the old one
  syncMacModel();
  if (skipped) err = String(skipped) + " line(s) skipped (digits are 0-9 * # A-D, at most 20; 16 macros)";
  return true;
}

bool App::applyConfig(const String &body, String &err)
{
  if (!cfg_.apply(body, err)) return false;
  cfg_.save();
  applyAudioConfig();
  ntpStarted_ = false;  // the time zone may have changed
  display_.setBacklight(cfg_.brightness);
  registration::configChanged();
  dirty_ = true;
  return true;
}

bool App::command(const String &name, const String &arg, String &reply)
{
  if (name == "connect") {
    if (!Config::validNode(arg.c_str()) && !cfg_.hubHost[0]) { reply = "not a node number"; return false; }
    userHangup();
    session_.connect(arg.c_str());
  } else if (name == "disconnect") {
    if (tx_) stopTx();
    userHangup();
    session_.disconnect();
  } else if (name == "mute") {
    toggleMute();
  } else if (name == "dtmf" && arg.length() == 1) {
    session_.dtmf(arg[0]);
  } else if (name == "dtmfs") {  // a string of digits, paced (the web page's macro Send button)
    char dg[macro::DIGITS_LEN];
    if (m_.link != Link::Connected) { reply = "not connected"; return false; }
    if (!macro::cleanDigits(dg, sizeof(dg), arg.c_str()) || !dg[0]) { reply = "digits are 0-9 * # A-D"; return false; }
    if (!macSend_.add(dg, millis())) { reply = "still sending"; return false; }
  } else if (name == "loopback") {
    audio_.setLoopback(!audio_.loopback());
    reply = audio_.loopback() ? "loopback on: use headphones or keep the volume low, it can howl" : "loopback off";
  } else if (name == "key") {  // remote PTT for testing: arg 1 = talk, 0 = stop
    if (arg == "1") {
      if (m_.link != Link::Connected) { reply = "not connected"; return false; }
      startTx();
    } else stopTx();
  } else if (name == "mictest") {  // mic path live for 8 s with the speaker silent (as when keyed), no call needed
    mictestUntil_ = millis() + 8000;
    audio_.setTx(true);
    reply = "mic test for 8 s, speaker muted";
  } else if (name == "touchtest") {  // arg 1: start; result: the measurements as CSV
    if (arg == "result") reply = touchTestResult();
    else if (arg == "1") {
      touchTestBegin();
      reply = "touch test started: tap each cross on the screen";
    } else if (m_.screen == Screen::TouchTest) m_.screen = Screen::Main;
  } else if (name == "updcheck") {
    return updateCheck(reply);
  } else if (name == "update") {  // arg: "latest" or a release tag from the last updcheck
    if (updPending_) { reply = "an update is already starting"; return false; }
    if (updList_.empty() && !updateCheck(reply)) return false;
    const rel::Release *r = nullptr;
    if (arg == "latest" || !arg.length()) r = rel::newest(updList_, cfg_.updPre);
    else for (const rel::Release &x : updList_) if (arg == x.tag.c_str()) r = &x;
    const rel::Asset *a = r ? rel::pickAsset(*r) : nullptr;
    if (!a) { reply = "no such release for this board (run updcheck first)"; return false; }
    // the checksum file of this image: fetched now, so a missing or unreadable one is reported at once
    updHaveSum_ = false;
    const rel::Asset *sa = rel::pickSum(*r, *a);
    if (sa) {
      String txt, e2;
      std::string sumUrl = rel::rebaseUrl(cfg_.updListUrl(), sa->url);
      if (!updater::fetchText(sumUrl.c_str(), txt, 300, e2)) { reply = "checksum file: " + e2; return false; }
      if (!rel::parseSha256(txt.c_str(), txt.length(), updSum_)) { reply = "the checksum file is not a SHA-256 sum"; return false; }
      updHaveSum_ = true;
    } else if (!cfg_.updUnsigned) {
      reply = "this release has no checksum file (.sha256)";
      return false;
    }
    updWant_ = r->tag.c_str();
    updUrl_ = rel::rebaseUrl(cfg_.updListUrl(), a->url).c_str();
    updSize_ = a->size;
    updMsg_ = "downloading " + updWant_;
    updPending_ = true;
    reply = "updating to " + updWant_ + ": the screen shows the progress and the device restarts when done";
  } else if (name == "reboot") {
    delay(200);
    ESP.restart();
  } else if (name == "forgetwifi") {
    wifiStore_.clear();
    wifi::save(wifiStore_);
    wifi::setMigrationDone();  // do not take the stack's old copy back
    delay(200);
    ESP.restart();
  } else {
    reply = "unknown command";
    return false;
  }
  return true;
}

String App::statusText()
{
  SessionSnapshot s = session_.snapshot();
  auto js = audio_.jitter.stats();
  String o;
  auto kv = [&](const char *k, const String &v) { o += String(k) + "=" + v + "\n"; };
  static const char *LINK[] = { "Ready", "Looking up", "Calling", "Signing in", "Connected", "Call failed" };
  kv("link", LINK[(int)s.link]);
  // which login this call used: app (AppAuth), legacy (Web Transceiver), iax (plain IAX2 user/secret); empty when no call
  bool inCall = s.link == Link::Calling || s.link == Link::Authenticating || s.link == Link::Connected;
  kv("auth", !inCall ? "" : s.legacyAuth ? "legacy" : cfg_.authMode == Config::AUTH_APP ? "app" : "iax");
  kv("update", updMsg_);
  kv("node", s.node);
  kv("links", s.link == Link::Connected ? session_.linksText() : String());
  kv("status", s.status);
  kv("rx", s.rx ? "1" : "0");
  kv("tx", tx_ ? "1" : "0");
  kv("muted", muted_ ? "1" : "0");
  kv("rtt", String(s.rttMs));
  kv("voiceRx", String(s.voiceRx));
  kv("voiceTx", String(s.voiceTx));
  kv("retrans", String(s.retransmits));
  kv("jitterMs", String(js.jitterMs, 1));
  kv("jitterFrames", String(s.jitterFrames));
  kv("jitterTarget", String(js.targetFrames));
  kv("late", String(js.late));
  kv("concealed", String(js.concealed));
  kv("micLevel", String(audio_.txLevel()));
  kv("spkLevel", String(audio_.rxLevel()));
  kv("loopback", audio_.loopback() ? "1" : "0");
  kv("txDropped", String(audio_.txDropped()));
  kv("audioLate", String(audio_.lateLoops()));
  kv("rssi", String(rssiDbm_));
  kv("ip", WiFi.localIP().toString());
  kv("ssid", WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String());
  kv("reg", registration::status());
  kv("touchDowns", String(touchDowns_));
  kv("lastTouch", String(lastTouchXY_ >> 16) + "," + String(lastTouchXY_ & 0xFFFF) + " act=" + String((int)lastHit_.act) + " arg=" + String(lastHit_.arg));
  kv("board", display_.revision());
  kv("orient", String((int)orient_.current()));
  kv("imu", imu_.present() ? String(imuG_[0], 2) + "," + String(imuG_[1], 2) + "," + String(imuG_[2], 2) : String("missing"));
  kv("dac", dac_.ok() ? "ok" : "missing");
  kv("adc", adc_.ok() ? "ok" : "missing");
  kv("touch", "ok");
  kv("heap", String(ESP.getFreeHeap()));
  kv("psram", String(ESP.getFreePsram()));
  kv("uptime", String(millis() / 1000));
  kv("version", FW_VERSION);
  kv("build", FW_BUILD_NUM);
  kv("built", FW_BUILD_DATE);
  return o;
}

}  // namespace app
