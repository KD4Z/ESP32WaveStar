#pragma once
// Just enough DNS for AllStarLink node lookups (portable, no sockets): build an A or TXT query, read the answer, and pick the
// node's address and port out of the ASL registry record. The registry publishes each registered node at
// <node>.nodes.allstarlink.org as a TXT record of NAME=value strings ("NN=1999" "RT=..." "IP=1.2.3.4" "PORT=4569" ...).
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace dns {

constexpr uint16_t TYPE_A = 1, TYPE_TXT = 16;

// Query for `name` (a dotted host name). Returns the packet length, or 0 if it does not fit.
inline size_t buildQuery(uint8_t *buf, size_t cap, const char *name, uint16_t qtype, uint16_t id)
{
  size_t n = strlen(name);
  if (cap < 12 + n + 2 + 4) return 0;
  buf[0] = id >> 8; buf[1] = (uint8_t)id;
  buf[2] = 0x01; buf[3] = 0x00;  // recursion desired
  buf[4] = 0; buf[5] = 1;        // one question
  memset(buf + 6, 0, 6);
  size_t pos = 12;
  const char *p = name;
  while (*p) {
    const char *dot = strchr(p, '.');
    size_t len = dot ? (size_t)(dot - p) : strlen(p);
    if (len == 0 || len > 63) return 0;
    buf[pos++] = (uint8_t)len;
    memcpy(buf + pos, p, len);
    pos += len;
    p += len + (dot ? 1 : 0);
  }
  buf[pos++] = 0;
  buf[pos++] = qtype >> 8; buf[pos++] = (uint8_t)qtype;
  buf[pos++] = 0; buf[pos++] = 1;  // class IN
  return pos;
}

inline bool skipName(const uint8_t *p, size_t n, size_t &pos)
{
  while (pos < n) {
    uint8_t l = p[pos];
    if (l == 0) { pos++; return true; }
    if ((l & 0xC0) == 0xC0) { pos += 2; return pos <= n; }
    pos += 1 + l;
  }
  return false;
}

// Reads the answer section. TXT: all character-strings of all TXT records are appended to txtOut (space separated).
// A: ip4 gets the first address. Returns true if the response matches `id`, is not an error and held a matching record.
inline bool parseResponse(const uint8_t *p, size_t n, uint16_t id, uint16_t qtype, char *txtOut, size_t txtCap, uint8_t ip4[4])
{
  if (n < 12 || (uint16_t)((p[0] << 8) | p[1]) != id || !(p[2] & 0x80) || (p[3] & 0x0F) != 0) return false;
  int qd = (p[4] << 8) | p[5], an = (p[6] << 8) | p[7];
  size_t pos = 12;
  for (int i = 0; i < qd; i++) {
    if (!skipName(p, n, pos)) return false;
    pos += 4;
  }
  bool found = false;
  size_t used = 0;
  if (txtOut && txtCap) txtOut[0] = 0;
  for (int i = 0; i < an; i++) {
    if (!skipName(p, n, pos) || pos + 10 > n) break;
    uint16_t type = (p[pos] << 8) | p[pos + 1], rdlen = (p[pos + 8] << 8) | p[pos + 9];
    pos += 10;
    if (pos + rdlen > n) break;
    if (type == qtype && type == TYPE_A && rdlen == 4 && ip4) {
      memcpy(ip4, p + pos, 4);
      found = true;
    } else if (type == qtype && type == TYPE_TXT && txtOut) {
      size_t q = pos;
      while (q < pos + rdlen) {
        size_t l = p[q++];
        if (q + l > pos + rdlen) break;
        if (used + l + 2 < txtCap) {
          if (used) txtOut[used++] = ' ';
          memcpy(txtOut + used, p + q, l);
          used += l;
          txtOut[used] = 0;
        }
        q += l;
      }
      found = true;
    }
    pos += rdlen;
  }
  return found;
}

// Finds IP=a.b.c.d and PORT=n (or PT=n) among tokens separated by spaces, '|', ',' or quotes. False without a usable IP.
inline bool parseAslTxt(const char *txt, char *ip, size_t ipCap, int &port)
{
  port = 4569;
  ip[0] = 0;
  const char *p = txt;
  while (*p) {
    while (*p == ' ' || *p == '|' || *p == ',' || *p == '"') p++;
    const char *e = p;
    while (*e && *e != ' ' && *e != '|' && *e != ',' && *e != '"') e++;
    size_t len = (size_t)(e - p);
    if (len > 3 && strncmp(p, "IP=", 3) == 0 && len - 3 < ipCap) {
      memcpy(ip, p + 3, len - 3);
      ip[len - 3] = 0;
    } else if ((len > 5 && strncmp(p, "PORT=", 5) == 0) || (len > 3 && strncmp(p, "PT=", 3) == 0)) {  // the live records say PT=
      int v = atoi(p + (p[1] == 'T' ? 3 : 5));
      if (v > 0 && v < 65536) port = v;
    }
    p = e;
  }
  unsigned a, b, c, d;
  char tail;
  return ip[0] && sscanf(ip, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) == 4 && a < 256 && b < 256 && c < 256 && d < 256;
}

}  // namespace dns
