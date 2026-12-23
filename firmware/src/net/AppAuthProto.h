#pragma once
// AllStarLink App Authentication (ASL002, replaces the legacy "Web Transceiver" / WT login; this is the RV1 form, TOKEN/CALLSIGN): the parts that need no network
// and no Arduino, so the host tests compile them.
//
//   1. POST https://api.allstarlink.org/v1/appauth/request   {"username","password","client-id"}  (portal callsign + website password)
//   2. reply {"status":true,"auth-token":"<sha256 hex, one use>"}
//   3. IAX2 NEW to the node with no IAX user and CALLING_NAME = "TOKEN/CALLSIGN" (callsign upper case). The node asks
//      api.allstarlink.org/v1/appauth/validate and lets the call into its [allstar-public] context.
// The token is single use: ask for a new one before every call. Spec: https://github.com/AllStarLink/Standards (ASL002).
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace appauth {

constexpr const char *REQUEST_URL = "https://api.allstarlink.org/v1/appauth/request";
constexpr size_t MAX_STR = 64;  // every string in the spec is at most 64 characters

inline bool isAlnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// The portal "username" is the account's callsign: 1..64 letters and digits.
inline bool validUser(const char *s)
{
  size_t n = strlen(s);
  if (n < 1 || n > MAX_STR) return false;
  for (; *s; s++)
    if (!isAlnum(*s)) return false;
  return true;
}

// UUIDv4 from 16 random bytes (made once per installation, kept in the config).
inline void makeUuid(const uint8_t r[16], char out[37])
{
  uint8_t b[16];
  memcpy(b, r, 16);
  b[6] = (b[6] & 0x0F) | 0x40;
  b[8] = (b[8] & 0x3F) | 0x80;
  static const char *hex = "0123456789abcdef";
  size_t o = 0;
  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10) out[o++] = '-';
    out[o++] = hex[b[i] >> 4];
    out[o++] = hex[b[i] & 15];
  }
  out[o] = 0;
}

inline bool validUuid(const char *s)
{
  if (strlen(s) != 36) return false;
  for (int i = 0; i < 36; i++) {
    bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    char c = s[i];
    if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

// JSON string body with the escapes a password may need. Returns the new write position, or 0 when it does not fit.
inline size_t putJsonString(char *out, size_t cap, size_t pos, const char *s)
{
  auto put = [&](char c) { if (pos + 1 < cap) out[pos] = c; pos++; };
  put('"');
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { put('\\'); put((char)c); }
    else if (c < 0x20) {
      static const char *hex = "0123456789abcdef";
      put('\\'); put('u'); put('0'); put('0'); put(hex[c >> 4]); put(hex[c & 15]);
    } else put((char)c);
  }
  put('"');
  return pos + 1 <= cap ? pos : 0;
}

// The request body. Returns its length, or 0 when the output buffer is too small.
inline size_t buildRequest(char *out, size_t cap, const char *user, const char *password, const char *clientId)
{
  size_t pos = 0;
  auto lit = [&](const char *s) { for (; *s && pos < cap; s++) out[pos++] = *s; };
  lit("{\"username\":");
  pos = putJsonString(out, cap, pos, user);
  if (!pos) return 0;
  lit(",\"password\":");
  pos = putJsonString(out, cap, pos, password);
  if (!pos) return 0;
  lit(",\"client-id\":");
  pos = putJsonString(out, cap, pos, clientId);
  if (!pos) return 0;
  lit("}");
  if (pos >= cap) return 0;
  out[pos] = 0;
  return pos;
}

// Pacing for token requests (ASL002: 1 per second per client-id; a persistent overrun earns a block of 5 minutes or more).
// Time comes in as `nowMs`. Keep callers from hammering the API: a minimum gap between requests, and a growing back-off after
// an HTTP 429.
struct Throttle {
  static constexpr uint32_t MIN_GAP_MS = 1100, BACKOFF_FIRST_MS = 10000, BACKOFF_MAX_MS = 300000;
  bool armed = false;
  uint32_t notBeforeMs = 0, backoffMs = 0;
  // 0 = go ahead, otherwise how many ms until the next request may be sent
  uint32_t waitMs(uint32_t nowMs) const
  {
    if (!armed) return 0;
    int32_t d = (int32_t)(notBeforeMs - nowMs);
    return d > 0 ? (uint32_t)d : 0;
  }
  void onSent(uint32_t nowMs) { armed = true; uint32_t t = nowMs + MIN_GAP_MS; if (!waitMs(nowMs) || (int32_t)(t - notBeforeMs) > 0) notBeforeMs = t; }
  void onRateLimited(uint32_t nowMs)
  {
    backoffMs = backoffMs ? (backoffMs * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : backoffMs * 2) : BACKOFF_FIRST_MS;
    armed = true;
    notBeforeMs = nowMs + backoffMs;
  }
  void onAnswered() { backoffMs = 0; }  // any reply other than 429 ends the back-off growth
};

// Legacy Web Transceiver login, the fallback for nodes that cannot do AppAuth yet (AllStarLink retires it about 2027-06-03):
//   POST https://www.allstarlink.org/api/v2/auth-wt-legacy.php  {"username","password"}
//   reply {"status":"OK","auth":1,"token":"<12 characters>"}   (failure: HTTP 401, {"status":"ERR","auth":0,"token":"","msg":...})
// The token then goes alone in CALLING_NAME (no "/CALLSIGN": a name longer than 12 characters is read as the AppAuth form).
constexpr const char *LEGACY_URL = "https://www.allstarlink.org/api/v2/auth-wt-legacy.php";

inline size_t buildLegacyRequest(char *out, size_t cap, const char *user, const char *password)
{
  size_t pos = 0;
  auto lit = [&](const char *s) { for (; *s && pos < cap; s++) out[pos++] = *s; };
  lit("{\"username\":");
  pos = putJsonString(out, cap, pos, user);
  if (!pos) return 0;
  lit(",\"password\":");
  pos = putJsonString(out, cap, pos, password);
  if (!pos) return 0;
  lit("}");
  if (pos >= cap) return 0;
  out[pos] = 0;
  return pos;
}

enum class Reply : uint8_t { Ok, Refused, Malformed };

// Reads {"status":true|false,"auth-token":"..."|null}. Not a general JSON parser: the reply has two fixed keys.
inline const char *skipTo(const char *body, const char *key)
{
  char pat[24];
  size_t kl = strlen(key);
  if (kl + 3 > sizeof(pat)) return nullptr;
  pat[0] = '"';
  memcpy(pat + 1, key, kl);
  pat[kl + 1] = '"';
  pat[kl + 2] = 0;
  const char *p = strstr(body, pat);
  if (!p) return nullptr;
  p += kl + 2;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  if (*p != ':') return nullptr;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  return p;
}

inline Reply parseReply(const char *body, char *token, size_t cap)
{
  if (cap) token[0] = 0;
  const char *s = skipTo(body, "status");
  if (!s) return Reply::Malformed;
  if (strncmp(s, "false", 5) == 0) return Reply::Refused;
  if (strncmp(s, "true", 4) != 0) return Reply::Malformed;
  const char *t = skipTo(body, "auth-token");
  if (!t || *t != '"') return Reply::Malformed;
  t++;
  size_t n = 0;
  while (t[n] && t[n] != '"') {
    if (!isAlnum(t[n])) return Reply::Malformed;  // a SHA-256 hex digest: no escapes, no '/'
    n++;
  }
  if (t[n] != '"' || n == 0 || n > MAX_STR || n >= cap) return Reply::Malformed;
  memcpy(token, t, n);
  token[n] = 0;
  return Reply::Ok;
}

// Reads {"status":"OK","auth":1,"token":"..."}; anything but auth 1 with a plain token is a refusal or malformed.
inline Reply parseLegacyReply(const char *body, char *token, size_t cap)
{
  if (cap) token[0] = 0;
  const char *a = skipTo(body, "auth");
  if (!a) return Reply::Malformed;
  if (*a != '1') return Reply::Refused;
  const char *t = skipTo(body, "token");
  if (!t || *t != '"') return Reply::Malformed;
  t++;
  size_t n = 0;
  while (t[n] && t[n] != '"') {
    if (!isAlnum(t[n])) return Reply::Malformed;
    n++;
  }
  if (t[n] != '"' || n == 0 || n > MAX_STR || n >= cap) return Reply::Malformed;
  memcpy(token, t, n);
  token[n] = 0;
  return Reply::Ok;
}

// Should a call that failed be tried again with the legacy login? Yes when the far end refused it (the client calls it a refusal:
// a hang-up or reject before the call came up, or a hang-up with no reason within seconds of ACCEPT) and gave no reason of its
// own (busy, no such node...). No for no answer at all, for a call we ended ourselves, and for the legacy attempt itself.
inline bool legacyFallbackWanted(bool userEnded, bool alreadyLegacy, bool refused, const char *detail)
{
  if (userEnded || alreadyLegacy || !refused) return false;
  return !strcmp(detail, "Refused after accept") || !strcmp(detail, "Remote hung up") || !strcmp(detail, "Rejected");
}

// CALLERID(name) the node expects: TOKEN/CALLSIGN, callsign in upper case. False when it does not fit.
inline bool makeCallingName(const char *token, const char *callsign, char *out, size_t cap)
{
  size_t tl = strlen(token), cl = strlen(callsign);
  if (!tl || !cl || tl + 1 + cl + 1 > cap) return false;
  memcpy(out, token, tl);
  out[tl] = '/';
  for (size_t i = 0; i < cl; i++) out[tl + 1 + i] = (callsign[i] >= 'a' && callsign[i] <= 'z') ? (char)(callsign[i] - 32) : callsign[i];
  out[tl + 1 + cl] = 0;
  return true;
}

}  // namespace appauth
