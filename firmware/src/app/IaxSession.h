#pragma once
// Owns the IAX2 call: a network task that resolves the node, runs the protocol, moves audio frames between the audio engine
// and the wire, and reports state. Everything the UI does goes in as a command; everything it shows comes out of snapshot().
#include <Arduino.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "../iax/Iax2Client.h"
#include "../iax/UdpTransport.h"
#include "../net/Config.h"
#include "../ui/UiModel.h"
#include "AudioEngine.h"

namespace app {

struct SessionSnapshot {
  ui::Link link = ui::Link::Idle;
  char node[16] = "";
  char status[56] = "";
  bool legacyAuth = false;  // this call used the legacy Web Transceiver login (the fallback)
  uint8_t endKind = 0;      // iax::EndKind of the last call that ended
  bool rx = false;
  uint32_t connectedSinceMs = 0;
  uint16_t rttMs = 0;
  int16_t linkCount = -1;   // nodes linked to the called node (from its link list); -1 until a list arrives
  uint32_t voiceRx = 0, voiceTx = 0, retransmits = 0;
  float jitterMs = 0;
  int jitterFrames = 0, jitterTarget = 0;
  uint32_t jitterLate = 0, jitterConcealed = 0;
  uint32_t seq = 0;   // bumps on every change, so the UI knows to redraw
};

class IaxSession : public iax::Events {
 public:
  void begin(AudioEngine &audio, const Config *cfg);

  // Thread safe: queued for the session task.
  void connect(const char *node);
  void disconnect();
  void key(bool keyed);
  void dtmf(char digit);

  SessionSnapshot snapshot();
  // Last log lines, newest last, for the web page.
  String logText();
  // The hub's list of linked nodes from its "L" text frames, e.g. "T1002,T1005,R1009". Empty when not connected.
  String linksText();

 private:
  enum class CmdType : uint8_t { Connect, Disconnect, Key, Dtmf };
  struct Cmd {
    CmdType type;
    char arg[16];
  };
  static void taskEntry(void *self) { ((IaxSession *)self)->run(); }
  void run();
  void handle(const Cmd &c, uint32_t now);
  void post(CmdType t, const char *arg = "");
  void update(const std::function<void(SessionSnapshot &)> &fn);
  void addLog(const char *line);

  // iax::Events (called from the session task)
  void onState(iax::CallState s, const char *detail) override;
  void onVoice(uint32_t ts, const uint8_t *ulaw, size_t n) override;
  void onRemoteKey(bool keyed) override;
  void onText(const char *text) override;
  void onDtmf(char digit) override;
  void onLog(const char *line) override { addLog(line); }

  AudioEngine *audio_ = nullptr;
  const Config *cfg_ = nullptr;
  QueueHandle_t q_ = nullptr;
  SemaphoreHandle_t mx_ = nullptr;
  iax::UdpTransport udp_;
  iax::Iax2Client *client_ = nullptr;
  SessionSnapshot snap_;
  // session task state
  bool keyed_ = false, wasConnected_ = false, userEnded_ = false;
  bool usingLegacy_ = false, legacyPending_ = false, wasConnectedLong_ = false;
  uint32_t connectedAtMs_ = 0;  // this call is the legacy attempt / one is due once the failed call is Idle
  char callNode_[16] = "", legacyNode_[16] = "";   // node of the current call; last node that needed the legacy login
  void placeCall(const char *node, bool legacy, uint32_t now);
  // Cancel: disconnect() runs on another task while this one may be stuck in DNS or the sign-in, so it bumps cancelGen_ and shows Idle
  // itself; the stuck step notices (cancelled()) and gives up without touching the display.
  volatile uint32_t cancelGen_ = 0;
  uint32_t myGen_ = 0;
  volatile bool preCall_ = false;  // Resolving / signing in: no IAX call exists yet
  bool cancelled() const { return cancelGen_ != myGen_; }
  static bool cancelledCb(void *self) { return ((IaxSession *)self)->cancelled(); }
  uint32_t unkeyAtMs_ = 0;
  bool unkeyPending_ = false;
  static constexpr int LOG_LINES = 40;
  char log_[LOG_LINES][120] = {};
  int logCount_ = 0;
  char links_[400] = "";
};

}  // namespace app
