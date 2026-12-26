#pragma once
// The application: wires the hardware, the audio engine, the IAX2 session, Wi-Fi and the web page to the touch UI.
#include <Arduino.h>
#include <memory>
#include "../hw/AudioIo.h"
#include "../hw/Buttons.h"
#include "../hw/Codecs.h"
#include "../hw/Display.h"
#include "../hw/Expander.h"
#include "../hw/Battery.h"
#include "../hw/I2cBus.h"
#include "../hw/Imu.h"
#include "../hw/TouchPanel.h"
#include "../net/Config.h"
#include "../net/Favorites.h"
#include "../net/Macros.h"
#include "../net/Schedule.h"
#include "../net/Release.h"
#include <vector>
#include "../net/NodeInfo.h"
#include "../net/WebUi.h"
#include "../net/WifiCreds.h"
#include "../net/WifiPortal.h"
#include "../ui/Ui.h"
#include "AudioEngine.h"
#include "IaxSession.h"
#include "WifiLink.h"

namespace app {

class App : public web::Api {
 public:
  void setup();
  void loop();

  // web::Api
  String statusText() override;
  String logText() override { return session_.logText(); }
  String configText() override { return cfg_.toText(true); }
  bool applyConfig(const String &body, String &err) override;
  String favoritesText() override;
  bool applyFavorites(const String &body, String &err) override;
  String macrosText() override;
  bool applyMacros(const String &body, String &err) override;
  String wifiText() override;
  bool applyWifi(const String &body, String &err) override;
  bool command(const String &name, const String &arg, String &reply) override;
  const char *adminPassword() override { return cfg_.adminPass; }
  const uint16_t *frame() override { return fb_; }

 private:
  // bring-up
  void initHardware();
  void startWifi();
  void serviceWifi(uint32_t now);
  void bootOnline();
  void startServices();
  void showUpdate(int pct);
  void serviceUpdate();      // runs a requested self-update from the loop (it blocks like an OTA upload)
  bool updateCheck(String &reply);  // full-screen "firmware is being updated" notice for an OTA upload
  void applyAudioConfig();
  // loop pieces
  void handleTouch(uint32_t now);
  void handleButtons(uint32_t now);
  void syncModel(uint32_t now);
  void render(uint32_t now);
  void onAction(const ui::Hit &h, bool fromDrag);
  void updateOrientation(uint32_t now);
  void toggleMute();
  void touchTestBegin();
  void touchTestSample(bool down);
  String touchTestResult() const;
  void setOrientation(ui::Orient o);
  void onKey(char c);
  void onConnectPressed();
  void loadFavorites();
  void saveFavorites();
  void syncFavModel();
  void openFavorites();
  void closeFavorites();
  void lockLandscapeForFavorites();
  void loadMacros();
  void saveMacros();
  void syncMacModel();
  void openMacros();
  void closeMacros();
  void macOpenEditor(int i);     // opens macro i in the editor (turns the screen to landscape)
  void macFinishEdit();          // leaves the editor: drops an empty macro and saves the list
  void macKey(char ch);
  void serviceMacros(uint32_t now);
  void dtmfOut(char c, bool beep);  // one DTMF digit to the far end, shown in the digit display
  void serviceNodeInfo(uint32_t now);
  void pttDown();
  void pttUp();
  void startTx();
  void setLocked(bool on);
  void stopTx();
  void userHangup();
  void serviceReconnect(uint32_t now);
  void toast(const char *msg, uint32_t ms = 1800);
  void showSignalAndBattery();
  void setBacklightFor(uint32_t now);
  void updateSaverModel(uint32_t now);
  void startNtp();
  // scheduler
  void serviceSchedule(uint32_t now);
  void schedStart(int i, uint32_t now);
  void schedDial(uint32_t now);
  void schedEnd(uint32_t now);
  void schedSync();
  void schedSaveRow(int i);
  bool arOn() const { return cfg_.autoReconnect || schedPhase_ == SP_Running; }
  void openPortal();
  void closePortal();
  int wifiBars() const;

  Config cfg_;
  hw::I2cBus *i2c_ = nullptr;
  hw::Expander expander_;
  hw::Display display_;
  hw::TouchPanel touch_;
  hw::Imu imu_;
  hw::Battery battery_;
  ui::OrientTracker orient_;
  uint32_t lastImuMs_ = 0;
  float imuG_[3] = {};
  hw::Buttons buttons_;
  hw::AudioIo audioIo_;
  hw::Es8311 dac_;
  hw::Es7210 adc_;
  AudioEngine audio_;
  IaxSession session_;
  web::WebUi web_;
  wifi::Store wifiStore_;
  wifi::Portal wifiPortal_;
  WifiLink link_;
  uint16_t *fb_ = nullptr;
  ui::Model m_;
  // self-update (net/Updater.h): the list from the last check, a requested install, and the last outcome
  std::vector<rel::Release> updList_;
  String updWant_, updUrl_, updMsg_;
  long updSize_ = 0;
  uint8_t updSum_[32] = {};  // expected SHA-256 of the image, when the release has a checksum file
  bool updHaveSum_ = false;
  volatile bool updPending_ = false;
  bool portal_ = false, booting_ = true, gaveUpShown_ = false, servicesUp_ = false, dirty_ = true;
  uint32_t lastRender_ = 0, lastSensors_ = 0, toastUntil_ = 0, lastActivity_ = 0, saverSince_ = 0;
  // touch
  bool touching_ = false, swallow_ = false, gearArmed_ = false, needLift_ = true;
  int tx0_ = 0, ty0_ = 0, tcx_ = 0, tcy_ = 0;
  uint32_t touchDownMs_ = 0, lastTouchPoll_ = 0;
  ui::Hit down_, lastHit_;
  // touch test (measures the controller's raw counts against known targets; see docs/TOUCH.md)
  static constexpr int TT_MAX = 40;
  struct TtPoint { int16_t x, y; int16_t rawAlong, rawAcross; uint8_t n; };
  TtPoint tt_[TT_MAX] = {};
  int ttCount_ = 0, ttDone_ = 0;
  long ttSumA_ = 0, ttSumC_ = 0;
  int ttSamples_ = 0;
  uint32_t pendingPortalAt_ = 0, pendingRestartAt_ = 0;
  uint32_t touchDowns_ = 0, lastTouchXY_ = 0;  // diagnostics: shown in /api/status
  bool bsClearDone_ = false;
  // call state
  bool muted_ = false, tx_ = false, autoLocked_ = false, lockKeep_ = false, pttFromButton_ = false, displayOn_ = true, dimmed_ = false, saver_ = false, saverLit_ = false, ntpStarted_ = false, cfgDirty_ = false;
  uint32_t txStartMs_ = 0, mictestUntil_ = 0, testStartMs_ = 0;
  bool testOn_ = false;  // Test tab: the tone is keyed
  int peakHold_ = 0; uint32_t peakAt_ = 0, clipAt_ = 0;  // TX meter peak hold and clip lamp
  ui::Link prevLink_ = ui::Link::Idle;
  SessionSnapshot snap_;
  char lastNode_[12] = "";
  // auto reconnect: wantUp_ = we are (or were just) linked and nobody asked to hang up
  bool wantUp_ = false, arActive_ = false, arTrying_ = false, arBusy_ = false;
  char arNode_[12] = "";
  uint8_t arAttempts_ = 0;
  uint32_t arNextMs_ = 0;  // when the next try is due; while a try runs, when it started
  // scheduler: an event that connects remembers what we were linked to, and puts it back when the stay is over
  enum SchedPhase : uint8_t { SP_None, SP_Dial, SP_Running, SP_Return };
  SchedPhase schedPhase_ = SP_None;
  sched::Event sev_[sched::MAX];
  sched::Runner srun_;
  bool schedHadLink_ = false, schedKeep_ = false;  // were we linked when the event began / was that node the event's own
  char schedPrior_[12] = "", schedNode_[12] = "";
  uint16_t schedDur_ = 0;
  uint32_t schedEndMs_ = 0, schedWaitMs_ = 0, schedTickMs_ = 0, repeatMs_ = 0;
  bool scrollMoved_ = false;
  int scrollLastY_ = 0;
  // favourites: the list (kept in NVS), the touch state of the popup, and the pending callsign lookup
  fav::List favs_;
  bool favMoved_ = false, favLong_ = false;
  int favLastY_ = 0;
  // macros: the list (kept in NVS) and the digits waiting to be sent
  macro::List macs_;
  macro::Sender macSend_;
  uint32_t macClearAt_ = 0;  // when the digit display is cleared after a macro (0 = not pending)
  char lookupNode_[12] = "";
  uint32_t lookupAt_ = 0;
  int rssiDbm_ = 0;
  uint32_t seqSeen_ = 0;
};

}  // namespace app
