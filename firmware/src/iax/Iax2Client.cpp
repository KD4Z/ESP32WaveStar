#include "Iax2Client.h"
#include "Md5.h"
#include <stdio.h>

namespace iax {

static bool sequenced(uint8_t type, uint32_t sub)
{
  if (type != FT_IAX) return true;
  return !(sub == CMD_ACK || sub == CMD_INVAL || sub == CMD_TXCNT || sub == CMD_TXACC || sub == CMD_VNAK ||
           sub == CMD_CALLTOKEN);
}

void Iax2Client::log(const char *msg) { ev_.onLog(msg); }

void Iax2Client::setState(CallState s, const char *detail)
{
  state_ = s;
  ev_.onState(s, detail);
}

void Iax2Client::finish(const char *reason, EndKind kind)
{
  end_ = kind;
  for (auto &q : q_) q.used = false;
  if (state_ != CallState::Idle) setState(CallState::Idle, reason);
  spurtOpen_ = false;
}

void Iax2Client::call(const CallParams &p, uint32_t now, uint16_t callNo)
{
  if (state_ != CallState::Idle) finish("Replaced");
  p_ = p;
  callNo_ = callNo & 0x7FFF ? (callNo & 0x7FFF) : 1;
  remoteCall_ = 0;
  oseq_ = iseq_ = 0;
  startMs_ = now;
  lastRxMs_ = now;
  rxTs_ = 0;
  tokenTried_ = false;
  tokenLen_ = 0;
  pingOut_ = false;
  nextPingMs_ = now + PING_MS;
  spurtOpen_ = fullSent_ = false;
  lastFullHigh_ = 0;
  stats_ = CallStats();
  dtmfPending_ = 0;
  setState(CallState::Calling);
  sendNew(now);
}

bool Iax2Client::sendNew(uint32_t now)
{
  uint8_t ie[240];
  IeWriter w(ie, sizeof(ie));
  w.u16(IE_VERSION, IAX_VERSION);
  if (p_.called[0]) w.str(IE_CALLED_NUMBER, p_.called);  // absent, not empty: the far end then uses extension "s"
  if (p_.callingNumber[0]) {
    w.str(IE_CALLING_NUMBER, p_.callingNumber);
    w.str(IE_CALLING_ANI, p_.callingNumber);
  }
  if (p_.callingName[0]) w.str(IE_CALLING_NAME, p_.callingName);
  if (p_.context[0]) w.str(IE_CALLED_CONTEXT, p_.context);
  if (p_.username[0]) w.str(IE_USERNAME, p_.username);
  w.u32(IE_CAPABILITY, CODEC_ULAW);
  w.u32(IE_FORMAT, CODEC_ULAW);
  w.raw(IE_CALLTOKEN, token_, tokenTried_ ? tokenLen_ : 0);  // empty on the first try: "I speak CallToken"
  uint32_t ts = 0;
  return sendFull(FT_IAX, CMD_NEW, ie, w.size(), now, true, &ts);
}

bool Iax2Client::sendFull(uint8_t type, uint32_t sub, const uint8_t *payload, size_t n, uint32_t now, bool tracked,
                          const uint32_t *tsOverride)
{
  uint8_t pkt[FULL_HDR + MAX_PAYLOAD];
  if (n > sizeof(pkt) - FULL_HDR) return false;
  FullHdr h;
  h.scall = callNo_;
  h.dcall = remoteCall_;
  h.ts = tsOverride ? *tsOverride : callMs(now);
  bool seq = sequenced(type, sub);
  h.oseq = oseq_;
  h.iseq = iseq_;
  h.type = type;
  h.subclass = sub;
  writeFull(pkt, h);
  if (n) memcpy(pkt + FULL_HDR, payload, n);
  if (frameLoggable(type, sub)) { char d[120]; describeFrame("tx", type, sub, payload, n, d, sizeof(d)); log(d); }
  if (seq) {
    oseq_++;
    if (tracked) enqueue(pkt, FULL_HDR + n, h.oseq, now);
  }
  return tp_.send(pkt, FULL_HDR + n);
}

void Iax2Client::sendAck(const FullHdr &in)
{
  uint8_t pkt[FULL_HDR];
  FullHdr h;
  h.scall = callNo_;
  h.dcall = remoteCall_ ? remoteCall_ : in.scall;
  h.ts = in.ts;
  h.oseq = oseq_;
  h.iseq = iseq_;
  h.type = FT_IAX;
  h.subclass = CMD_ACK;
  writeFull(pkt, h);
  tp_.send(pkt, FULL_HDR);
}

void Iax2Client::enqueue(const uint8_t *pkt, size_t n, uint8_t oseq, uint32_t now)
{
  for (auto &q : q_) {
    if (q.used) continue;
    q.used = true;
    q.oseq = oseq;
    q.tries = 0;
    q.len = (uint8_t)n;
    memcpy(q.buf, pkt, n);
    uint32_t rto = stats_.rttMs ? stats_.rttMs * 2 + 100 : 400;
    q.nextMs = now + (rto < 250 ? 250 : (rto > 1500 ? 1500 : rto));
    return;
  }
  stats_.dropped++;  // the peer stopped acknowledging: service() will give up on the call
}

void Iax2Client::ackedUpTo(uint8_t peerIseq)
{
  for (auto &q : q_)
    if (q.used && (int8_t)(q.oseq - peerIseq) < 0) q.used = false;
}

void Iax2Client::retransmit(uint32_t now, bool all)
{
  for (auto &q : q_) {
    if (!q.used || (!all && (int32_t)(now - q.nextMs) < 0)) continue;
    if (q.tries >= MAX_TRIES) {
      finish(state_ == CallState::Calling || state_ == CallState::Authenticating ? "No response" : "Connection lost", EndKind::Lost);
      return;
    }
    q.tries++;
    q.buf[2] |= 0x80;  // retransmission bit
    q.buf[9] = iseq_;
    tp_.send(q.buf, q.len);
    stats_.retransmits++;
    uint32_t backoff = 250u << (q.tries < 4 ? q.tries : 4);
    q.nextMs = now + (backoff > 4000 ? 4000 : backoff);
  }
}

void Iax2Client::hangup(uint32_t now, const char *cause)
{
  if (state_ == CallState::Idle || state_ == CallState::Closing) return;
  if (remoteCall_ == 0) {  // nothing established yet: nothing to tell the far end
    finish("Cancelled");
    return;
  }
  uint8_t ie[64];
  IeWriter w(ie, sizeof(ie));
  w.str(IE_CAUSE, cause);
  w.u8(IE_CAUSECODE, 16);
  sendFull(FT_IAX, CMD_HANGUP, ie, w.size(), now);
  spurtOpen_ = false;
  closeAtMs_ = now + 1000;
  setState(CallState::Closing);
}

void Iax2Client::service(uint32_t now)
{
  uint8_t buf[512];
  for (int i = 0; i < 24; i++) {
    int n = tp_.recv(buf, sizeof(buf));
    if (n <= 0) break;
    if (state_ == CallState::Idle) continue;
    if (isMeta(buf, n)) continue;
    if (isFull(buf, n)) handleFull(buf, n, now);
    else handleMini(buf, n, now);
  }
  if (state_ == CallState::Idle) return;
  retransmit(now, false);
  if (state_ == CallState::Idle) return;
  if (state_ == CallState::Closing) {
    if ((int32_t)(now - closeAtMs_) >= 0) finish("Disconnected");
    return;
  }
  if (state_ == CallState::Connected) {
    if (now - lastRxMs_ > IDLE_TIMEOUT_MS) {
      finish("Connection lost", EndKind::Lost);
      return;
    }
    if ((int32_t)(now - nextPingMs_) >= 0) {
      nextPingMs_ = now + PING_MS;
      pingTs_ = callMs(now);
      pingOut_ = true;
      sendFull(FT_IAX, CMD_PING, nullptr, 0, now);
    }
    if (dtmfPending_ && (int32_t)(now - dtmfEndAtMs_) >= 0) {
      char c = dtmfPending_;
      dtmfPending_ = 0;
      sendFull(FT_DTMF_END, (uint8_t)c, nullptr, 0, now);
    }
  } else if (now - startMs_ > CONNECT_TIMEOUT_MS) {
    finish("No response", EndKind::Lost);
  }
}

void Iax2Client::handleMini(const uint8_t *p, size_t n, uint32_t now)
{
  if (n < MINI_HDR || state_ != CallState::Connected) return;
  if ((get16(p) & 0x7FFF) != remoteCall_) return;
  uint32_t ts = (rxTs_ & 0xFFFF0000u) | get16(p + 2);
  if (ts < rxTs_ && rxTs_ - ts > 0x8000) ts += 0x10000;  // 16-bit wrap
  if ((int32_t)(ts - rxTs_) > 0) rxTs_ = ts;
  lastRxMs_ = now;
  stats_.voiceRx++;
  ev_.onVoice(ts, p + MINI_HDR, n - MINI_HDR);
}

void Iax2Client::handleFull(const uint8_t *p, size_t n, uint32_t now)
{
  FullHdr h;
  if (!parseFull(p, n, h)) return;
  if (h.dcall != callNo_) return;
  const uint8_t *pl = p + FULL_HDR;
  size_t plen = n - FULL_HDR;
  if (frameLoggable(h.type, h.subclass)) { char d[120]; describeFrame("rx", h.type, h.subclass, pl, plen, d, sizeof(d)); log(d); }
  bool isToken = h.type == FT_IAX && h.subclass == CMD_CALLTOKEN;
  if (!isToken) {
    if (remoteCall_ == 0) remoteCall_ = h.scall;
    else if (h.scall != remoteCall_) return;
  }
  lastRxMs_ = now;
  if (!isToken) {
    ackedUpTo(h.iseq);
    if (sequenced(h.type, h.subclass)) {
      if (h.oseq != iseq_) {
        if ((int8_t)(h.oseq - iseq_) < 0) {
          sendAck(h);  // a duplicate: our ACK was lost
        } else {
          uint8_t pkt[FULL_HDR];
          FullHdr v;
          v.scall = callNo_; v.dcall = remoteCall_; v.ts = callMs(now); v.oseq = oseq_; v.iseq = iseq_;
          v.type = FT_IAX; v.subclass = CMD_VNAK;
          writeFull(pkt, v);
          tp_.send(pkt, FULL_HDR);  // a gap: ask for the missing frames
        }
        return;
      }
      iseq_++;
    }
  }
  switch (h.type) {
    case FT_IAX:
      handleIax(h, pl, plen, now);
      break;
    case FT_CONTROL:
      sendAck(h);
      handleControl(h, now);
      break;
    case FT_VOICE:
      sendAck(h);
      if (state_ == CallState::Connected && (h.subclass == CODEC_ULAW)) {
        rxTs_ = h.ts;
        stats_.voiceRx++;
        ev_.onVoice(h.ts, pl, plen);
      }
      break;
    case FT_TEXT: {
      sendAck(h);
      char t[400];   // the "L" link list of a busy hub runs to a few hundred bytes
      copyStr(t, sizeof(t), pl, plen);
      ev_.onText(t);
      break;
    }
    case FT_DTMF_END:
      sendAck(h);
      ev_.onDtmf((char)h.subclass);
      break;
    default:
      sendAck(h);
      break;
  }
}

void Iax2Client::handleControl(const FullHdr &h, uint32_t now)
{
  switch (h.subclass) {
    case CTL_RADIO_KEY: ev_.onRemoteKey(true); break;
    case CTL_RADIO_UNKEY: ev_.onRemoteKey(false); break;
    case CTL_HANGUP: finish("Remote hung up", state_ == CallState::Connected ? EndKind::Kicked : EndKind::Refused); break;
    case CTL_BUSY: finish("Busy"); break;
    case CTL_CONGESTION: finish("Congestion"); break;
    default: break;  // ANSWER, RINGING, PROGRESS...: ACCEPT already made the call
  }
}

void Iax2Client::sendAuthReply(const IeSet &ie, uint32_t now)
{
  uint8_t out[160];
  IeWriter w(out, sizeof(out));
  if (p_.username[0]) w.str(IE_USERNAME, p_.username);
  if (!p_.secret[0]) {
    finish("Authentication required");
    return;
  }
  if (ie.authMethods & AUTH_MD5) {
    char hex[33];
    Md5::hexOf(ie.challenge, p_.secret, hex);
    w.str(IE_MD5_RESULT, hex);
  } else if ((ie.authMethods & AUTH_PLAINTEXT) && p_.allowPlaintext) {
    w.str(IE_PASSWORD, p_.secret);
  } else {
    finish("Unsupported authentication");
    return;
  }
  sendFull(FT_IAX, CMD_AUTHREP, out, w.size(), now);
}

void Iax2Client::handleIax(const FullHdr &h, const uint8_t *pl, size_t n, uint32_t now)
{
  IeSet ie;
  parseIes(pl, n, ie);
  switch (h.subclass) {
    case CMD_CALLTOKEN:
      if (state_ == CallState::Calling && !tokenTried_ && ie.hasCallToken && ie.callTokenLen <= sizeof(token_)) {
        memcpy(token_, ie.callToken, ie.callTokenLen);
        tokenLen_ = ie.callTokenLen;
        tokenTried_ = true;
        for (auto &q : q_) q.used = false;
        oseq_ = iseq_ = 0;
        sendNew(now);
      }
      break;
    case CMD_AUTHREQ:
      sendAck(h);
      if (state_ == CallState::Calling || state_ == CallState::Authenticating) {
        setState(CallState::Authenticating);
        sendAuthReply(ie, now);
      }
      break;
    case CMD_ACCEPT:
      sendAck(h);
      if (state_ == CallState::Calling || state_ == CallState::Authenticating) {
        if (ie.hasFormat && ie.format != CODEC_ULAW) {
          char m[48];
          snprintf(m, sizeof(m), "peer chose format 0x%x, ulaw only", (unsigned)ie.format);
          log(m);
          hangup(now, "Unsupported codec");
          break;
        }
        acceptMs_ = now;
        setState(CallState::Connected);
      }
      break;
    case CMD_REJECT:
      sendAck(h);
      finish(ie.cause[0] ? ie.cause : "Rejected");
      break;
    case CMD_HANGUP:
      sendAck(h);
      if (state_ != CallState::Connected) finish(ie.cause[0] ? ie.cause : "Remote hung up", EndKind::Refused);
      else if (!ie.cause[0] && now - acceptMs_ < REFUSED_AFTER_ACCEPT_MS) finish(REASON_REFUSED_AFTER_ACCEPT, EndKind::Refused);
      else finish(ie.cause[0] ? ie.cause : "Remote hung up", EndKind::Kicked);
      break;
    case CMD_PING: {
      sendFull(FT_IAX, CMD_PONG, nullptr, 0, now, true, &h.ts);
      break;
    }
    case CMD_LAGRQ:
      sendFull(FT_IAX, CMD_LAGRP, nullptr, 0, now, true, &h.ts);
      break;
    case CMD_PONG:
      sendAck(h);
      if (pingOut_ && h.ts == pingTs_) {
        pingOut_ = false;
        stats_.rttMs = callMs(now) - pingTs_;
      }
      break;
    case CMD_ACK:
      if (state_ == CallState::Closing) {
        bool any = false;
        for (auto &q : q_) any |= q.used;
        if (!any) finish("Disconnected");
      }
      break;
    case CMD_VNAK:
      retransmit(now, true);
      break;
    case CMD_INVAL:
      finish("Call unknown to peer", EndKind::Lost);
      break;
    case CMD_TXREQ:
      sendAck(h);
      break;
    default:
      sendAck(h);
      break;
  }
}

bool Iax2Client::sendVoice(const uint8_t *ulaw, size_t n, uint32_t now)
{
  if (state_ != CallState::Connected || n == 0 || n > 160) return false;
  uint32_t wall = callMs(now);
  if (!spurtOpen_) {
    spurtOpen_ = true;
    spurtNextTs_ = wall > lastTxTs_ ? wall : lastTxTs_ + 20;
    fullSent_ = false;  // each spurt starts with a full frame
  }
  uint32_t ts = spurtNextTs_;
  spurtNextTs_ += (uint32_t)(n / 8);  // 8 samples per ms
  lastTxTs_ = ts;
  stats_.voiceTx++;
  if (!fullSent_ || (ts >> 16) != lastFullHigh_) {
    fullSent_ = true;
    lastFullHigh_ = ts >> 16;
    return sendFull(FT_VOICE, CODEC_ULAW, ulaw, n, now, true, &ts);
  }
  uint8_t pkt[MINI_HDR + 160];
  writeMini(pkt, callNo_, ts);
  memcpy(pkt + MINI_HDR, ulaw, n);
  return tp_.send(pkt, MINI_HDR + n);
}

void Iax2Client::setKey(bool keyed, uint32_t now)
{
  if (state_ != CallState::Connected) return;
  spurtOpen_ = false;
  sendFull(FT_CONTROL, keyed ? CTL_RADIO_KEY : CTL_RADIO_UNKEY, nullptr, 0, now);
}

void Iax2Client::sendDtmf(char c, uint32_t now)
{
  if (state_ != CallState::Connected) return;
  if (dtmfPending_) sendFull(FT_DTMF_END, (uint8_t)dtmfPending_, nullptr, 0, now);
  sendFull(FT_DTMF_BEGIN, (uint8_t)c, nullptr, 0, now);
  dtmfPending_ = c;
  dtmfEndAtMs_ = now + 80;
}

void Iax2Client::sendText(const char *text, uint32_t now)
{
  if (state_ != CallState::Connected) return;
  sendFull(FT_TEXT, 0, (const uint8_t *)text, strlen(text), now);
}

}  // namespace iax
