#pragma once
// IAX2 wire format (RFC 5456): frame headers, information elements, constants. No I/O and no Arduino here.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace iax {

enum FrameType : uint8_t {
  FT_DTMF_END = 1, FT_VOICE = 2, FT_VIDEO = 3, FT_CONTROL = 4, FT_NULL = 5, FT_IAX = 6, FT_TEXT = 7,
  FT_IMAGE = 8, FT_HTML = 9, FT_CNG = 10, FT_MODEM = 11, FT_DTMF_BEGIN = 12,
};

// Subclasses of FT_IAX
enum Cmd : uint8_t {
  CMD_NEW = 1, CMD_PING = 2, CMD_PONG = 3, CMD_ACK = 4, CMD_HANGUP = 5, CMD_REJECT = 6, CMD_ACCEPT = 7,
  CMD_AUTHREQ = 8, CMD_AUTHREP = 9, CMD_INVAL = 10, CMD_LAGRQ = 11, CMD_LAGRP = 12, CMD_REGREQ = 13,
  CMD_REGAUTH = 14, CMD_REGACK = 15, CMD_REGREJ = 16, CMD_REGREL = 17, CMD_VNAK = 18, CMD_DPREQ = 19,
  CMD_DPREP = 20, CMD_DIAL = 21, CMD_TXREQ = 22, CMD_TXCNT = 23, CMD_TXACC = 24, CMD_TXREADY = 25,
  CMD_TXREL = 26, CMD_TXREJ = 27, CMD_QUELCH = 28, CMD_UNQUELCH = 29, CMD_POKE = 30, CMD_MWI = 32,
  CMD_UNSUPPORT = 33, CMD_TRANSFER = 34, CMD_CALLTOKEN = 40,
};

// Subclasses of FT_CONTROL (Asterisk AST_CONTROL_*). app_rpt carries the remote's COS as RADIO_KEY / RADIO_UNKEY.
enum Control : uint8_t {
  CTL_HANGUP = 1, CTL_RING = 2, CTL_RINGING = 3, CTL_ANSWER = 4, CTL_BUSY = 5, CTL_CONGESTION = 8,
  CTL_RADIO_KEY = 12, CTL_RADIO_UNKEY = 13, CTL_PROGRESS = 14, CTL_PROCEEDING = 15,
};

enum Ie : uint8_t {
  IE_CALLED_NUMBER = 1, IE_CALLING_NUMBER = 2, IE_CALLING_ANI = 3, IE_CALLING_NAME = 4, IE_CALLED_CONTEXT = 5,
  IE_USERNAME = 6, IE_PASSWORD = 7, IE_CAPABILITY = 8, IE_FORMAT = 9, IE_LANGUAGE = 10, IE_VERSION = 11,
  IE_DNID = 13, IE_AUTHMETHODS = 14, IE_CHALLENGE = 15, IE_MD5_RESULT = 16, IE_APPARENT_ADDR = 18,
  IE_REFRESH = 19, IE_CALLNO = 21, IE_CAUSE = 22, IE_IAX_UNKNOWN = 23, IE_AUTOANSWER = 25,
  IE_CALLINGPRES = 35, IE_CALLINGTON = 36, IE_CALLINGTNS = 37, IE_SAMPLINGRATE = 38, IE_CAUSECODE = 39,
  IE_CODEC_PREFS = 42, IE_CALLTOKEN = 54,
};

enum AuthMethod : uint16_t { AUTH_PLAINTEXT = 1, AUTH_MD5 = 2, AUTH_RSA = 4 };

// Media format bit masks (IAX_FORMAT_* / AST_FORMAT_*); ulaw is the AllStarLink baseline.
enum Codec : uint32_t { CODEC_GSM = 1u << 1, CODEC_ULAW = 1u << 2, CODEC_ALAW = 1u << 3, CODEC_SLIN = 1u << 6 };

constexpr uint16_t IAX_VERSION = 2;
constexpr uint16_t FLAG_FULL = 0x8000;
constexpr uint16_t FLAG_RETRANS = 0x8000;
constexpr size_t FULL_HDR = 12, MINI_HDR = 4;

struct FullHdr {
  uint16_t scall = 0, dcall = 0;  // 15-bit call numbers
  bool retrans = false;
  uint32_t ts = 0;
  uint8_t oseq = 0, iseq = 0;
  uint8_t type = 0;
  uint32_t subclass = 0;
};

// Subclass byte: values below 0x80 as they are; larger powers of two as 0x80 | log2 (Asterisk's "C" bit). 0xFF = -1.
inline uint8_t packSubclass(uint32_t sc)
{
  if (sc < 0x80) return (uint8_t)sc;
  for (int i = 0; i < 32; i++)
    if (sc == (1u << i)) return (uint8_t)(0x80 | i);
  return 0;
}
inline uint32_t unpackSubclass(uint8_t b)
{
  if (!(b & 0x80)) return b;
  if (b == 0xFF) return 0xFFFFFFFFu;
  return 1u << (b & 0x1F);
}

inline void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
inline void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)(v >> 16)); put16(p + 2, (uint16_t)v); }
inline uint16_t get16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
inline uint32_t get32(const uint8_t *p) { return ((uint32_t)get16(p) << 16) | get16(p + 2); }

inline bool isFull(const uint8_t *p, size_t n) { return n >= 2 && (p[0] & 0x80); }
inline bool isMeta(const uint8_t *p, size_t n) { return n >= 2 && p[0] == 0 && p[1] == 0; }

inline bool parseFull(const uint8_t *p, size_t n, FullHdr &h)
{
  if (n < FULL_HDR || !(p[0] & 0x80)) return false;
  h.scall = get16(p) & 0x7FFF;
  uint16_t d = get16(p + 2);
  h.retrans = (d & FLAG_RETRANS) != 0;
  h.dcall = d & 0x7FFF;
  h.ts = get32(p + 4);
  h.oseq = p[8];
  h.iseq = p[9];
  h.type = p[10];
  h.subclass = unpackSubclass(p[11]);
  return true;
}

inline size_t writeFull(uint8_t *p, const FullHdr &h)
{
  put16(p, FLAG_FULL | (h.scall & 0x7FFF));
  put16(p + 2, (h.retrans ? FLAG_RETRANS : 0) | (h.dcall & 0x7FFF));
  put32(p + 4, h.ts);
  p[8] = h.oseq;
  p[9] = h.iseq;
  p[10] = h.type;
  p[11] = packSubclass(h.subclass);
  return FULL_HDR;
}

inline size_t writeMini(uint8_t *p, uint16_t scall, uint32_t ts)
{
  put16(p, scall & 0x7FFF);
  put16(p + 2, (uint16_t)ts);
  return MINI_HDR;
}

// Builds a run of information elements (1 byte id, 1 byte length, data).
class IeWriter {
 public:
  IeWriter(uint8_t *buf, size_t cap) : buf_(buf), cap_(cap) {}
  bool raw(uint8_t id, const void *data, size_t n)
  {
    if (n > 255 || len_ + 2 + n > cap_) { ok_ = false; return false; }
    buf_[len_++] = id;
    buf_[len_++] = (uint8_t)n;
    if (n) memcpy(buf_ + len_, data, n);
    len_ += n;
    return true;
  }
  bool str(uint8_t id, const char *s) { return raw(id, s, strlen(s)); }
  bool u8(uint8_t id, uint8_t v) { return raw(id, &v, 1); }
  bool u16(uint8_t id, uint16_t v) { uint8_t b[2]; put16(b, v); return raw(id, b, 2); }
  bool u32(uint8_t id, uint32_t v) { uint8_t b[4]; put32(b, v); return raw(id, b, 4); }
  size_t size() const { return len_; }
  bool ok() const { return ok_; }

 private:
  uint8_t *buf_;
  size_t cap_, len_ = 0;
  bool ok_ = true;
};

// What the client cares about from a frame's elements; pointers refer into the packet.
struct IeSet {
  bool hasFormat = false, hasCapability = false, hasAuthMethods = false, hasRefresh = false, hasCauseCode = false;
  uint32_t format = 0, capability = 0;
  uint16_t authMethods = 0, refresh = 0, causeCode = 0;
  char challenge[40] = "", username[40] = "", cause[64] = "", calledNumber[24] = "", callingNumber[24] = "";
  const uint8_t *callToken = nullptr;
  size_t callTokenLen = 0;
  bool hasCallToken = false;
};

inline void copyStr(char *dst, size_t cap, const uint8_t *src, size_t n)
{
  size_t m = n < cap - 1 ? n : cap - 1;
  memcpy(dst, src, m);
  dst[m] = 0;
}

inline bool parseIes(const uint8_t *p, size_t n, IeSet &s)
{
  size_t i = 0;
  while (i + 2 <= n) {
    uint8_t id = p[i], len = p[i + 1];
    if (i + 2 + len > n) return false;
    const uint8_t *d = p + i + 2;
    switch (id) {
      case IE_FORMAT: if (len == 4) { s.format = get32(d); s.hasFormat = true; } break;
      case IE_CAPABILITY: if (len == 4) { s.capability = get32(d); s.hasCapability = true; } break;
      case IE_AUTHMETHODS: if (len == 2) { s.authMethods = get16(d); s.hasAuthMethods = true; } break;
      case IE_REFRESH: if (len == 2) { s.refresh = get16(d); s.hasRefresh = true; } break;
      case IE_CAUSECODE: if (len == 1) { s.causeCode = d[0]; s.hasCauseCode = true; } break;
      case IE_CHALLENGE: copyStr(s.challenge, sizeof(s.challenge), d, len); break;
      case IE_USERNAME: copyStr(s.username, sizeof(s.username), d, len); break;
      case IE_CAUSE: copyStr(s.cause, sizeof(s.cause), d, len); break;
      case IE_CALLED_NUMBER: copyStr(s.calledNumber, sizeof(s.calledNumber), d, len); break;
      case IE_CALLING_NUMBER: copyStr(s.callingNumber, sizeof(s.callingNumber), d, len); break;
      case IE_CALLTOKEN: s.callToken = d; s.callTokenLen = len; s.hasCallToken = true; break;
      default: break;
    }
    i += 2 + len;
  }
  return i == n;
}

// One-line text for the device log of a signalling frame ("tx NEW ver=2 called=29933 name=ab12..../KD4Z"): what we sent and
// what the node answered, so a refusal can be read without the node's logs. Secrets are never printed: PASSWORD and
// MD5_RESULT are left out, and the part of CALLING_NAME before a '/' (the App Authentication token) is cut to 4 characters.
inline const char *frameName(uint8_t type, uint32_t sub)
{
  if (type == FT_IAX) {
    switch (sub) {
      case CMD_NEW: return "NEW"; case CMD_PING: return "PING"; case CMD_PONG: return "PONG"; case CMD_ACK: return "ACK";
      case CMD_HANGUP: return "HANGUP"; case CMD_REJECT: return "REJECT"; case CMD_ACCEPT: return "ACCEPT";
      case CMD_AUTHREQ: return "AUTHREQ"; case CMD_AUTHREP: return "AUTHREP"; case CMD_INVAL: return "INVAL";
      case CMD_LAGRQ: return "LAGRQ"; case CMD_LAGRP: return "LAGRP"; case CMD_VNAK: return "VNAK";
      case CMD_UNSUPPORT: return "UNSUPPORT"; case CMD_CALLTOKEN: return "CALLTOKEN"; case CMD_POKE: return "POKE";
      default: return "IAX?";
    }
  }
  if (type == FT_CONTROL) {
    switch (sub) {
      case 1: return "HANGUP-C"; case 2: return "RING"; case 3: return "RINGING"; case 4: return "ANSWER";
      case 5: return "BUSY"; case 8: return "CONGESTION"; case 14: return "PROCEEDING"; case 15: return "HOLD";
      case 16: return "UNHOLD"; case 12: return "KEY"; case 13: return "UNKEY"; default: return "CTL?";
    }
  }
  return "";
}

// Frames worth logging: everything that sets up or ends a call; not the keep-alives, acks, voice, text or DTMF.
inline bool frameLoggable(uint8_t type, uint32_t sub)
{
  if (type == FT_IAX) return !(sub == CMD_PING || sub == CMD_PONG || sub == CMD_ACK || sub == CMD_LAGRQ || sub == CMD_LAGRP);
  return type == FT_CONTROL && sub != 12 && sub != 13;
}

inline void describeFrame(const char *dir, uint8_t type, uint32_t sub, const uint8_t *pl, size_t n, char *out, size_t cap)
{
  size_t o = 0;
  int w = snprintf(out, cap, "%s %s", dir, frameName(type, sub));
  if (w < 0) { if (cap) out[0] = 0; return; }
  o = (size_t)w < cap ? (size_t)w : cap - 1;
  if (type != FT_IAX) return;
  size_t i = 0;
  while (i + 2 <= n) {
    uint8_t id = pl[i], len = pl[i + 1];
    if (i + 2 + len > n) break;
    const uint8_t *d = pl + i + 2;
    i += 2 + len;
    if (id == IE_PASSWORD || id == IE_MD5_RESULT || id == IE_CALLTOKEN || id == IE_CODEC_PREFS) continue;
    const char *key = nullptr;
    switch (id) {
      case IE_CALLED_NUMBER: key = "called"; break; case IE_CALLING_NUMBER: key = "calling"; break;
      case IE_CALLING_NAME: key = "name"; break; case IE_CALLED_CONTEXT: key = "ctx"; break;
      case IE_USERNAME: key = "user"; break; case IE_CAUSE: key = "cause"; break; case IE_CHALLENGE: key = "chal"; break;
      case IE_DNID: key = "dnid"; break;
      case IE_CAUSECODE: key = "code"; break; case IE_AUTHMETHODS: key = "auth"; break; case IE_VERSION: key = "ver"; break;
      case IE_FORMAT: key = "fmt"; break; case IE_CAPABILITY: key = "cap"; break; case IE_REFRESH: key = "refresh"; break;
      case IE_IAX_UNKNOWN: key = "unknown-cmd"; break;
      default: continue;
    }
    char v[40];
    bool numeric = id == IE_CAUSECODE || id == IE_AUTHMETHODS || id == IE_VERSION || id == IE_REFRESH;  // others are text, even one character long
    if (numeric && len == 1) snprintf(v, sizeof(v), "%u", d[0]);
    else if (numeric && len == 2) snprintf(v, sizeof(v), "%u", (unsigned)((d[0] << 8) | d[1]));
    else if (len == 4 && (id == IE_FORMAT || id == IE_CAPABILITY)) snprintf(v, sizeof(v), "0x%x", (unsigned)get32(d));
    else {
      size_t k = 0;
      auto ch = [&](uint8_t c) { if (k < sizeof(v) - 1) v[k++] = c >= 32 && c < 127 ? (char)c : '?'; };
      if (id == IE_CALLING_NAME) {
        // never print a token whole: first 4 characters, then a dot, then whatever follows a '/' (the callsign)
        size_t slash = len;
        for (size_t j = 0; j < len; j++) if (d[j] == '/') { slash = j; break; }
        for (size_t j = 0; j < len && j < 4 && j < slash; j++) ch(d[j]);
        if (slash > 4) ch('.');
        for (size_t j = slash; j < len; j++) ch(d[j]);
      } else {
        for (size_t j = 0; j < len; j++) ch(d[j]);
      }
      v[k] = 0;
    }
    if (o + 1 < cap) { int w = snprintf(out + o, cap - o, " %s=%s", key, v); if (w > 0) o += (size_t)w < cap - o ? (size_t)w : cap - o - 1; }
  }
}

}  // namespace iax
