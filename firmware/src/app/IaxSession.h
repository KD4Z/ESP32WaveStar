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
  // The hub's list of linked nodes from its "L" text frames, e.g. "T29931,T41170,R5674". Empty when not connected.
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
  uint32_t unkeyAtMs_ = 0;
  bool unkeyPending_ = false;
  char log_[12][120] = {};
  int logCount_ = 0;
  char links_[400] = "";
};

}  // namespace app
