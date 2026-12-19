#pragma once
// AllStarLink App Authentication (ASL002, the replacement for "Web Transceiver" / WT logins): the parts that need no network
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
