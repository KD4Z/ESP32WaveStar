#pragma once
// IAX2 client for one outbound call to an AllStarLink node or hub (RFC 5456, as spoken by Asterisk/app_rpt).
//
// Handles: CallToken (NEW -> CALLTOKEN -> NEW with token), MD5 challenge authentication, ACCEPT, full/mini voice frames
// (ulaw only), ACK/sequence numbers with retransmission, PING/PONG and LAGRQ/LAGRP, key/unkey (CONTROL RADIO_KEY /
// RADIO_UNKEY), DTMF and text frames, HANGUP. Inbound calls and registration over IAX are not implemented
// (registration is HTTP, see net/Registration.h).
//
// Single threaded and clockless: the caller passes millis() into every call and drives service(). The transport is one
// connected UDP socket, so tests can run it on the host against a script or a mock hub.
#include "Iax2Proto.h"

namespace iax {

struct Transport {
  virtual ~Transport() {}
  virtual bool send(const uint8_t *p, size_t n) = 0;
  virtual int recv(uint8_t *p, size_t cap) = 0;  // 0 when nothing is waiting
};

// Reason given for a call the far end accepted and then hung up within REFUSED_AFTER_ACCEPT_MS with no cause: what an ASL node
// does when app_rpt or the dialplan rejects the caller after the IAX handshake (unknown node number, IP mismatch, bad token).
constexpr const char *REASON_REFUSED_AFTER_ACCEPT = "Refused after accept";

enum class CallState : uint8_t { Idle, Calling, Authenticating, Connected, Closing };

// Why a call ended, for deciding whether to redial: Lost = nothing heard (network or Wi-Fi trouble, node gone), Kicked = the far
// end hung up on a call that was up, Refused = it said no (reject, busy, congestion, hang-up soon after accept, sign-in failure).
enum class EndKind : uint8_t { Lost, Kicked, Refused };

struct Events {
  virtual ~Events() {}
  virtual void onState(CallState s, const char *detail) {}  // detail: why it ended, for Idle
  virtual void onVoice(uint32_t ts, const uint8_t *ulaw, size_t n) {}
  virtual void onRemoteKey(bool keyed) {}
  virtual void onText(const char *text) {}
  virtual void onDtmf(char digit) {}
  virtual void onLog(const char *line) {}
};

struct CallParams {
  char called[24] = "";         // called number: the node to link to (or the extension on a hub); empty = none sent (extension "s")
  char callingNumber[24] = "";  // our node number
  char callingName[96] = "";    // shown by the far end (callsign); in App Authentication mode "TOKEN/CALLSIGN"
  char username[40] = "";       // IAX user on the far end; empty = none sent
  char secret[64] = "";
  char context[24] = "";        // called context; empty = the user's default
  bool allowPlaintext = false;  // answer a plaintext-only AUTHREQ with the secret in the clear
};

struct CallStats {
  uint32_t rttMs = 0;
  uint32_t voiceRx = 0, voiceTx = 0, retransmits = 0, dropped = 0;
};

class Iax2Client {
 public:
  Iax2Client(Transport &t, Events &e) : tp_(t), ev_(e) {}

  // Starts a call. callNo: any 15-bit non-zero number, ideally random.
  void call(const CallParams &p, uint32_t nowMs, uint16_t callNo);
  void hangup(uint32_t nowMs, const char *cause = "Normal Clear");
  EndKind endKind() const { return end_; }  // valid once the call is back to Idle
  // Reads packets, retransmits, runs the timers. Call at least every ~10 ms while a call exists.
  void service(uint32_t nowMs);

  CallState state() const { return state_; }
  bool connected() const { return state_ == CallState::Connected; }
  const CallStats &stats() const { return stats_; }

  // One 20 ms ulaw frame (160 bytes). Only while Connected; the first frame after setKey(true) re-bases the timestamp.
  bool sendVoice(const uint8_t *ulaw, size_t n, uint32_t nowMs);
  void setKey(bool keyed, uint32_t nowMs);
  void sendDtmf(char digit, uint32_t nowMs);  // begin now, end after 80 ms
  void sendText(const char *text, uint32_t nowMs);

 private:
  static constexpr size_t MAX_PAYLOAD = 240;  // IE bytes in one full frame
  struct Pending {
    bool used = false;
    uint8_t oseq = 0, tries = 0, len = 0;
    uint32_t nextMs = 0;
    uint8_t buf[FULL_HDR + MAX_PAYLOAD];
  };
  static constexpr int QUEUE = 10;
  static constexpr int MAX_TRIES = 6;
  static constexpr uint32_t REFUSED_AFTER_ACCEPT_MS = 5000, CONNECT_TIMEOUT_MS = 8000, IDLE_TIMEOUT_MS = 30000, PING_MS = 10000;

  Transport &tp_;
  Events &ev_;
  CallParams p_;
  CallState state_ = CallState::Idle;
  uint16_t callNo_ = 0, remoteCall_ = 0;
  uint8_t oseq_ = 0, iseq_ = 0;
  uint32_t acceptMs_ = 0, startMs_ = 0, lastRxMs_ = 0, closeAtMs_ = 0, nextPingMs_ = 0, pingTs_ = 0, dtmfEndAtMs_ = 0;
  bool pingOut_ = false, tokenTried_ = false;
  uint8_t token_[128];
  size_t tokenLen_ = 0;
  Pending q_[QUEUE];
  uint32_t rxTs_ = 0;
  // transmit voice state
  bool spurtOpen_ = false;
  uint32_t spurtNextTs_ = 0, lastTxTs_ = 0, lastFullHigh_ = 0;
  bool fullSent_ = false;
  char dtmfPending_ = 0;
  CallStats stats_;
  EndKind end_ = EndKind::Lost;

  uint32_t callMs(uint32_t now) const { return now - startMs_; }
  void log(const char *msg);
  void setState(CallState s, const char *detail = "");
  void finish(const char *reason, EndKind kind = EndKind::Refused);
  bool sendNew(uint32_t now);
  bool sendFull(uint8_t type, uint32_t sub, const uint8_t *payload, size_t n, uint32_t now, bool tracked = true,
                const uint32_t *tsOverride = nullptr);
  void sendAck(const FullHdr &h);
  void enqueue(const uint8_t *pkt, size_t n, uint8_t oseq, uint32_t now);
  void ackedUpTo(uint8_t peerIseq);
  void retransmit(uint32_t now, bool all);
  void handleFull(const uint8_t *p, size_t n, uint32_t now);
  void handleMini(const uint8_t *p, size_t n, uint32_t now);
  void handleIax(const FullHdr &h, const uint8_t *pl, size_t n, uint32_t now);
  void handleControl(const FullHdr &h, uint32_t now);
  void sendAuthReply(const IeSet &ie, uint32_t now);
};

}  // namespace iax
