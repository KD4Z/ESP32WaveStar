#include "IaxSession.h"
#include "../net/NodeDirectory.h"
#include "../net/AppAuth.h"
#include "../net/AppAuthProto.h"
#include <functional>

namespace app {

void IaxSession::begin(AudioEngine &audio, const Config *cfg)
{
  audio_ = &audio;
  cfg_ = cfg;
  mx_ = xSemaphoreCreateMutex();
  q_ = xQueueCreate(16, sizeof(Cmd));
  client_ = new iax::Iax2Client(udp_, *this);
  // Core 0 with the Wi-Fi stack; audio runs on core 1.
  xTaskCreatePinnedToCore(taskEntry, "iax", 8192, this, 4, nullptr, 0);
}

void IaxSession::post(CmdType t, const char *arg)
{
  Cmd c = { t, "" };
  snprintf(c.arg, sizeof(c.arg), "%s", arg);
  xQueueSend(q_, &c, 0);
}

void IaxSession::connect(const char *node) { post(CmdType::Connect, node); }
void IaxSession::disconnect()
{
  cancelGen_ = cancelGen_ + 1;
  if (preCall_)  // the session task may be blocked for seconds in DNS or sign-in: do not wait for it to read the command
    update([&](SessionSnapshot &n) { n.link = ui::Link::Idle; n.status[0] = 0; n.rx = false; n.legacyAuth = false; });
  post(CmdType::Disconnect);
}
void IaxSession::key(bool keyed) { post(CmdType::Key, keyed ? "1" : "0"); }
void IaxSession::dtmf(char digit) { char a[2] = { digit, 0 }; post(CmdType::Dtmf, a); }

SessionSnapshot IaxSession::snapshot()
{
  xSemaphoreTake(mx_, portMAX_DELAY);
  SessionSnapshot s = snap_;
  xSemaphoreGive(mx_);
  return s;
}

void IaxSession::update(const std::function<void(SessionSnapshot &)> &fn)
{
  xSemaphoreTake(mx_, portMAX_DELAY);
  fn(snap_);
  snap_.seq++;
  xSemaphoreGive(mx_);
}

void IaxSession::addLog(const char *line)
{
  xSemaphoreTake(mx_, portMAX_DELAY);
  snprintf(log_[logCount_ % LOG_LINES], sizeof(log_[0]), "%lu.%03lu %s", (unsigned long)(millis() / 1000), (unsigned long)(millis() % 1000), line);
  logCount_++;
  xSemaphoreGive(mx_);
}

String IaxSession::linksText()
{
  xSemaphoreTake(mx_, portMAX_DELAY);
  String s = links_;
  xSemaphoreGive(mx_);
  return s;
}

String IaxSession::logText()
{
  String out;
  xSemaphoreTake(mx_, portMAX_DELAY);
  int first = logCount_ > LOG_LINES ? logCount_ - LOG_LINES : 0;
  for (int i = first; i < logCount_; i++) {
    out += log_[i % LOG_LINES];
    out += "\n";
  }
  xSemaphoreGive(mx_);
  return out;
}

// ---- events ---------------------------------------------------------------------------------------------------------------

void IaxSession::onState(iax::CallState s, const char *detail)
{
  char line[80];
  snprintf(line, sizeof(line), "state %d %s", (int)s, detail);
  addLog(line);
  update([&](SessionSnapshot &n) {
    switch (s) {
      case iax::CallState::Calling: n.link = ui::Link::Calling; n.status[0] = 0; break;
      case iax::CallState::Authenticating: n.link = ui::Link::Authenticating; break;
      case iax::CallState::Connected:
        n.link = ui::Link::Connected;
        n.connectedSinceMs = millis();
        n.status[0] = 0;
        wasConnected_ = true;
        connectedAtMs_ = millis();
        break;
      case iax::CallState::Closing: break;
      case iax::CallState::Idle:
        n.rx = false;
        n.endKind = (uint8_t)client_->endKind();
        // a call that never came up is a failure; one that ended after it was up, or that we ended, is just over
        if (cfg_->authMode == Config::AUTH_APP && cfg_->legacyFallback &&
            appauth::legacyFallbackWanted(userEnded_, usingLegacy_, client_->endKind() == iax::EndKind::Refused, detail)) {
          // the node does not take App Authentication: the run loop places the legacy call once this one is closed
          legacyPending_ = true;
          n.link = ui::Link::Calling;
          n.rx = false;
          snprintf(n.status, sizeof(n.status), "Trying legacy login");
        }
        else if (userEnded_) { n.link = ui::Link::Idle; n.status[0] = 0; }
        else if (wasConnected_) { n.link = ui::Link::Idle; snprintf(n.status, sizeof(n.status), "%s", detail); }
        else if (!strcmp(detail, iax::REASON_REFUSED_AFTER_ACCEPT)) {
          // accepted, then hung up with no reason: the node's own checks said no (see docs/RESEARCH.md)
          n.link = ui::Link::Failed;
          snprintf(n.status, sizeof(n.status), "%s", cfg_->authMode == Config::AUTH_APP ? "Node refused sign-in token" : "Node refused our node number/IP");
        }
        else { n.link = ui::Link::Failed; snprintf(n.status, sizeof(n.status), "%s", detail); }
        break;
    }
  });
  if (s == iax::CallState::Idle) {
    if (usingLegacy_ && !wasConnectedLong_) legacyNode_[0] = 0;  // the legacy login did not hold: start with AppAuth next time
    audio_->setTx(false);
    audio_->jitter.reset();
    keyed_ = false;
    unkeyPending_ = false;
  }
}

void IaxSession::onVoice(uint32_t ts, const uint8_t *ulaw, size_t n) { audio_->jitter.put(ts, ulaw, n, millis()); }

void IaxSession::onRemoteKey(bool keyed)
{
  if (!keyed) audio_->jitter.endOfSpurt();
  update([&](SessionSnapshot &n) { n.rx = keyed; });
}

void IaxSession::onText(const char *text)
{
  if (text[0] == 'L' && (text[1] == ' ' || !text[1])) {
    xSemaphoreTake(mx_, portMAX_DELAY);
    snprintf(links_, sizeof(links_), "%s", text[1] ? text + 2 : "");
    xSemaphoreGive(mx_);
    // count the entries (mode letter + node number), not counting the called node itself
    int cnt = 0;
    for (const char *p = text[1] ? text + 2 : ""; *p;) {
      const char *e = p;
      while (*e && *e != ',') e++;
      bool ok = (e - p) >= 2 && isalpha((unsigned char)*p);
      for (const char *q = p + 1; ok && q < e; q++) ok = isdigit((unsigned char)*q);
      if (ok && strlen(snap_.node) == (size_t)(e - p - 1) && !strncmp(p + 1, snap_.node, e - p - 1)) ok = false;
      if (ok) cnt++;
      p = *e ? e + 1 : e;
    }
    update([&](SessionSnapshot &n) { n.linkCount = (int16_t)cnt; });
  }
  if (text[0] == 'L' && text[1] == ' ') return;  // the link list repeats every 12 s and would push the call setup out of the log
  char line[120];
  snprintf(line, sizeof(line), "text: %s", text);
  addLog(line);
}

void IaxSession::onDtmf(char digit)
{
  char line[24];
  snprintf(line, sizeof(line), "dtmf: %c", digit);
  addLog(line);
}

// ---- task -----------------------------------------------------------------------------------------------------------------

// Places the IAX2 call to `node`: the App Authentication shape, or (legacy) the old Web Transceiver shape for nodes that do not
// know AppAuth. Runs on the session task; leaves the session Failed when no call could be made.
void IaxSession::placeCall(const char *node, bool legacy, uint32_t now)
{
  struct Clear { volatile bool &f; ~Clear() { f = false; } } clearPre{ preCall_ };
  preCall_ = true;
  usingLegacy_ = legacy;
  wasConnected_ = false;
  userEnded_ = false;
  keyed_ = false;
  audio_->jitter.reset();
  auto fail = [&](const char *msg) {
    if (cancelled()) return;  // the user already cancelled: the screen says Idle
    addLog(msg);
    update([&](SessionSnapshot &n) { n.link = ui::Link::Failed; snprintf(n.status, sizeof(n.status), "%s", msg); });
  };
  update([&](SessionSnapshot &n) { n.legacyAuth = legacy; if (legacy) n.link = ui::Link::Calling; });
  iax::CallParams p;
  if (cfg_->authMode != Config::AUTH_APP) snprintf(p.called, sizeof(p.called), "%s", node);
  if (cfg_->authMode == Config::AUTH_APP && legacy) {
    // Legacy Web Transceiver login (retired by AllStarLink about 2027-06-03), for nodes that cannot take App Authentication:
    // the 12 character token alone as the caller name, the shape this firmware used before ASL3 (called node, calling "0", no user).
    char token[80], err[48] = "";
    addLog("legacy sign-in to allstarlink.org");
    if (!appauth::fetchLegacyToken(*cfg_, token, sizeof(token), err, sizeof(err), cancelledCb, this)) { fail(err); return; }
    if (cancelled()) { memset(token, 0, sizeof(token)); return; }
    snprintf(p.callingName, sizeof(p.callingName), "%s", token);
    memset(token, 0, sizeof(token));
    snprintf(p.called, sizeof(p.called), "%s", node);
    snprintf(p.callingNumber, sizeof(p.callingNumber), "0");
  } else if (cfg_->authMode == Config::AUTH_APP) {
    // App Authentication (ASL002, replaces Web Transceiver): no node and no IAX user. A one-time token from the portal login goes
    // in the caller name as TOKEN/CALLSIGN and the node checks it with allstarlink.org. The token is used up by this call.
    char token[80], err[48] = "";
    addLog("signing in to allstarlink.org");
    if (!appauth::fetchToken(*cfg_, token, sizeof(token), err, sizeof(err), cancelledCb, this)) { fail(err); return; }
    if (cancelled()) { memset(token, 0, sizeof(token)); return; }
    bool named = appauth::makeCallingName(token, cfg_->aslUser, p.callingName, sizeof(p.callingName));
    memset(token, 0, sizeof(token));
    if (!named) { fail("Sign-in failed"); return; }
    // ASL3's [allstar-public] context has only extension "s" and takes the TARGET node from the calling number
    // (Set(NODENUM=${CALLERID(num)}) ... Rpt(${NODENUM},X)). So: no called number, the node as the calling number, and the
    // public user (MD5, secret "allstar" unless changed) that routes into that context. Checked against ASL3 on 2026-12-19.
    snprintf(p.callingNumber, sizeof(p.callingNumber), "%s", node);
    snprintf(p.username, sizeof(p.username), "allstar-public");
    // the public default is "allstar"; only our own node (Station node) is assumed to have a changed [allstar-public] secret; it gets the IAX secret, all others the default
    snprintf(p.secret, sizeof(p.secret), "%s", (cfg_->iaxSecret[0] && cfg_->node[0] && !strcmp(cfg_->node, node)) ? cfg_->iaxSecret : "allstar");
  } else {
    snprintf(p.callingNumber, sizeof(p.callingNumber), "%s", cfg_->node);
    snprintf(p.callingName, sizeof(p.callingName), "%s", cfg_->callsign);
    snprintf(p.username, sizeof(p.username), "%s", cfg_->iaxUser);
    snprintf(p.secret, sizeof(p.secret), "%s", cfg_->iaxSecret);
    p.allowPlaintext = cfg_->allowPlaintext;
  }
  client_->call(p, now, (uint16_t)(esp_random() & 0x7FFF));
}

void IaxSession::handle(const Cmd &c, uint32_t now)
{
  switch (c.type) {
    case CmdType::Connect: {
      if (client_->state() != iax::CallState::Idle) {
        userEnded_ = true;
        client_->hangup(now);
        client_->service(now);
      }
      userEnded_ = false;
      wasConnected_ = false;
      keyed_ = false;
      myGen_ = cancelGen_;  // a cancel from here on abandons this attempt
      preCall_ = true;
      audio_->jitter.configure(cfg_->jitterMin, cfg_->jitterMax);
      audio_->jitter.reset();
      xSemaphoreTake(mx_, portMAX_DELAY);
      links_[0] = 0;
      xSemaphoreGive(mx_);
      update([&](SessionSnapshot &n) {
        n = SessionSnapshot();
        n.seq = snap_.seq;
        n.link = ui::Link::Resolving;
        snprintf(n.node, sizeof(n.node), "%s", c.arg);
      });
      Endpoint ep;
      char err[48] = "";
      bool found = directory::resolve(*cfg_, c.arg, ep, err, sizeof(err), cancelledCb, this);
      if (cancelled()) { preCall_ = false; break; }  // cancelled while looking up: disconnect() already showed Idle
      if (!found) {
        preCall_ = false;
        addLog(err);
        update([&](SessionSnapshot &n) { n.link = ui::Link::Failed; snprintf(n.status, sizeof(n.status), "%s", err); });
        break;
      }
      if (userEnded_) break;
      IPAddress a(ep.ip);
      char line[64];
      snprintf(line, sizeof(line), "calling %s at %s:%u", c.arg, a.toString().c_str(), ep.port);
      addLog(line);
      if (!udp_.open(ep.ip, ep.port, 4569)) {
        preCall_ = false;
        update([&](SessionSnapshot &n) { n.link = ui::Link::Failed; snprintf(n.status, sizeof(n.status), "Network error"); });
        break;
      }
      snprintf(callNode_, sizeof(callNode_), "%s", c.arg);
      usingLegacy_ = legacyPending_ = false;
      wasConnectedLong_ = false;
      // a node that needed the legacy login last time gets it first this time (no wasted AppAuth try)
      placeCall(c.arg, cfg_->authMode == Config::AUTH_APP && cfg_->legacyFallback && !strcmp(legacyNode_, c.arg), now);
      break;
    }
    case CmdType::Disconnect:
      userEnded_ = true;
      legacyPending_ = false;
      if (client_->state() == iax::CallState::Idle) {
        update([&](SessionSnapshot &n) { n.link = ui::Link::Idle; n.status[0] = 0; });
      } else {
        client_->hangup(now);
      }
      break;
    case CmdType::Key:
      if (c.arg[0] == '1') {
        audio_->txRing.drain();
        keyed_ = true;
        unkeyPending_ = false;
        client_->setKey(true, now);
      } else if (keyed_) {
        unkeyPending_ = true;
        unkeyAtMs_ = now + 30;  // let the audio task finish the frame it is on
      }
      break;
    case CmdType::Dtmf: client_->sendDtmf(c.arg[0], now); break;
  }
}

void IaxSession::run()
{
  uint8_t frame[160];
  uint32_t lastStats = 0;
  for (;;) {
    uint32_t now = millis();
    Cmd c;
    while (xQueueReceive(q_, &c, 0) == pdTRUE) handle(c, now);
    client_->service(now);
    if (legacyPending_ && client_->state() == iax::CallState::Idle) {  // the AppAuth call was refused: now the legacy login
      legacyPending_ = false;
      addLog("node refused Application Authentication, trying legacy");
      placeCall(callNode_, true, now);
    }
    if (usingLegacy_ && !wasConnectedLong_ && client_->connected() && now - connectedAtMs_ > 6000) {
      wasConnectedLong_ = true;
      snprintf(legacyNode_, sizeof(legacyNode_), "%s", callNode_);  // it held: remember that this node needs the legacy login
    }
    if (keyed_ && client_->connected()) {
      while (audio_->txRing.pop(frame)) client_->sendVoice(frame, sizeof(frame), now);
      if (unkeyPending_ && (int32_t)(now - unkeyAtMs_) >= 0) {
        while (audio_->txRing.pop(frame)) client_->sendVoice(frame, sizeof(frame), now);
        client_->setKey(false, now);
        keyed_ = unkeyPending_ = false;
      }
    } else if (!keyed_) {
      audio_->txRing.drain();
    }
    if (now - lastStats > 500) {
      lastStats = now;
      auto js = audio_->jitter.stats();
      const iax::CallStats &cs = client_->stats();
      update([&](SessionSnapshot &n) {
        n.rttMs = (uint16_t)cs.rttMs;
        n.voiceRx = cs.voiceRx;
        n.voiceTx = cs.voiceTx;
        n.retransmits = cs.retransmits;
        n.jitterMs = js.jitterMs;
        n.jitterFrames = audio_->jitter.depth();
        n.jitterTarget = js.targetFrames;
        n.jitterLate = js.late;
        n.jitterConcealed = js.concealed;
      });
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

}  // namespace app
