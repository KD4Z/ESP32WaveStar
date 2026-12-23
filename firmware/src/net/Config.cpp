#include "Config.h"
#include <Preferences.h>
#include <WiFi.h>
#include "AppAuthProto.h"
#include "Schedule.h"
#include "Release.h"

namespace {

// fields() drops entries past this rather than overrun the caller's array (it overflowed at 32 once)
constexpr int MAX_FIELDS = 64;

enum class T : uint8_t { Str, U8, U16, Bool };

struct Field {
  const char *key;
  T type;
  void *ptr;
  size_t cap;      // Str: buffer size
  int lo, hi;      // numbers
  bool secret;
};

// One table drives NVS, the text form and validation.
void fields(Config &c, Field *f, int &n)
{
  n = 0;
  auto S = [&](const char *k, char *p, size_t cap, bool secret = false) { if (n < MAX_FIELDS) f[n++] = { k, T::Str, p, cap, 0, 0, secret }; };
  auto B = [&](const char *k, bool *p) { if (n < MAX_FIELDS) f[n++] = { k, T::Bool, p, 0, 0, 1, false }; };
  auto U8 = [&](const char *k, uint8_t *p, int lo, int hi) { if (n < MAX_FIELDS) f[n++] = { k, T::U8, p, 0, lo, hi, false }; };
  auto U16 = [&](const char *k, uint16_t *p, int lo, int hi) { if (n < MAX_FIELDS) f[n++] = { k, T::U16, p, 0, lo, hi, false }; };
  S("callsign", c.callsign, sizeof(c.callsign));
  S("node", c.node, sizeof(c.node));
  S("nodePassword", c.nodePassword, sizeof(c.nodePassword), true);
  U8("authMode", &c.authMode, 0, 1);
  S("aslUser", c.aslUser, sizeof(c.aslUser));
  S("aslPass", c.aslPass, sizeof(c.aslPass), true);
  S("clientId", c.clientId, sizeof(c.clientId));
  S("iaxUser", c.iaxUser, sizeof(c.iaxUser));
  S("iaxSecret", c.iaxSecret, sizeof(c.iaxSecret), true);
  B("legacyFallback", &c.legacyFallback);
  B("allowPlaintext", &c.allowPlaintext);
  S("hubHost", c.hubHost, sizeof(c.hubHost));
  S("defaultNode", c.defaultNode, sizeof(c.defaultNode));
  S("dirDomain", c.dirDomain, sizeof(c.dirDomain));
  B("registerAsl", &c.registerAsl);
  U8("volume", &c.volume, 0, 100);
  U8("micGain", &c.micGain, 0, 100);
  U8("micChannel", &c.micChannel, 0, 3);
  U8("micTrim", &c.micTrim, 0, 100);
  B("pttLatch", &c.pttLatch);
  B("keyBeeps", &c.keyBeeps);
  B("pttLock", &c.pttLock);
  B("autoReconnect", &c.autoReconnect);
  B("macroKeep", &c.macroKeep);
  U8("eq1", &c.eq[0], 0, 100);
  U8("eq2", &c.eq[1], 0, 100);
  U8("eq3", &c.eq[2], 0, 100);
  U8("eq4", &c.eq[3], 0, 100);
  U8("eq5", &c.eq[4], 0, 100);
  U16("txTimeoutS", &c.txTimeoutS, 0, 3600);
  U8("jitterMin", &c.jitterMin, 1, 8);
  U8("jitterMax", &c.jitterMax, 1, 12);
  U8("brightness", &c.brightness, 5, 100);
  U8("orient", &c.orient, 0, 4);
  U8("imuRot", &c.imuRot, 0, 3);
  U8("saverMin", &c.saverMin, 0, 240);
  S("tz", c.tz, sizeof(c.tz));
  S("ev1", c.ev[0], sizeof(c.ev[0]));
  S("ev2", c.ev[1], sizeof(c.ev[1]));
  S("ev3", c.ev[2], sizeof(c.ev[2]));
  S("ev4", c.ev[3], sizeof(c.ev[3]));
  S("ev5", c.ev[4], sizeof(c.ev[4]));
  S("ev6", c.ev[5], sizeof(c.ev[5]));
  U16("dimSeconds", &c.dimSeconds, 0, 3600);
  S("hostname", c.hostname, sizeof(c.hostname));
  S("updUrl", c.updUrl, sizeof(c.updUrl));
  B("updPre", &c.updPre);
  B("updUnsigned", &c.updUnsigned);
  S("adminPass", c.adminPass, sizeof(c.adminPass), true);
}


bool validHost(const char *s)
{
  for (; *s; s++)
    if (!isalnum((unsigned char)*s) && *s != '.' && *s != '-' && *s != ':') return false;
  return true;
}

}  // namespace

bool Config::validNode(const char *s)
{
  size_t n = strlen(s);
  if (n < 1 || n > 8) return false;
  for (; *s; s++)
    if (!isdigit((unsigned char)*s)) return false;
  return true;
}

String Config::effectiveHostname() const
{
  if (hostname[0]) return String(hostname);
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char b[32];
  snprintf(b, sizeof(b), "espwavestar-%02x%02x", mac[4], mac[5]);
  return String(b);
}

void Config::load()
{
  Preferences p;
  p.begin("wavestar", true);
  Field f[MAX_FIELDS];
  int n;
  fields(*this, f, n);
  for (int i = 0; i < n; i++) {
    if (!p.isKey(f[i].key)) continue;
    switch (f[i].type) {
      case T::Str: {
        String v = p.getString(f[i].key, (char *)f[i].ptr);
        snprintf((char *)f[i].ptr, f[i].cap, "%s", v.c_str());
        break;
      }
      case T::U8: *(uint8_t *)f[i].ptr = (uint8_t)constrain(p.getUChar(f[i].key, *(uint8_t *)f[i].ptr), f[i].lo, f[i].hi); break;
      case T::U16: *(uint16_t *)f[i].ptr = (uint16_t)constrain(p.getUShort(f[i].key, *(uint16_t *)f[i].ptr), f[i].lo, f[i].hi); break;
      case T::Bool: *(bool *)f[i].ptr = p.getBool(f[i].key, *(bool *)f[i].ptr); break;
    }
  }
  p.end();
  if (!strcmp(tz, "UTC0")) snprintf(tz, sizeof(tz), "%s", Config().tz);  // saved by an early build before the zone could be chosen: use the default (UTC itself is "GMT0")
}

void Config::save() const
{
  Preferences p;
  p.begin("wavestar", false);
  Field f[MAX_FIELDS];
  int n;
  fields(const_cast<Config &>(*this), f, n);
  for (int i = 0; i < n; i++) {
    // putX only writes flash when the value changed
    switch (f[i].type) {
      case T::Str: if (p.getString(f[i].key, "\x01") != (char *)f[i].ptr) p.putString(f[i].key, (char *)f[i].ptr); break;
      case T::U8: p.putUChar(f[i].key, *(uint8_t *)f[i].ptr); break;
      case T::U16: p.putUShort(f[i].key, *(uint16_t *)f[i].ptr); break;
      case T::Bool: p.putBool(f[i].key, *(bool *)f[i].ptr); break;
    }
  }
  p.end();
}

String Config::toText(bool masked) const
{
  Field f[MAX_FIELDS];
  int n;
  fields(const_cast<Config &>(*this), f, n);
  String out;
  for (int i = 0; i < n; i++) {
    if (f[i].secret && masked) {
      out += String(f[i].key) + "_set=" + (((char *)f[i].ptr)[0] ? "1" : "0") + "\n";
      continue;
    }
    out += String(f[i].key) + "=";
    switch (f[i].type) {
      case T::Str: out += (char *)f[i].ptr; break;
      case T::U8: out += String(*(uint8_t *)f[i].ptr); break;
      case T::U16: out += String(*(uint16_t *)f[i].ptr); break;
      case T::Bool: out += *(bool *)f[i].ptr ? "1" : "0"; break;
    }
    out += "\n";
  }
  return out;
}

bool Config::apply(const String &text, String &err)
{
  Config next = *this;
  Field f[MAX_FIELDS];
  int n;
  fields(next, f, n);
  int pos = 0;
  while (pos < (int)text.length()) {
    int eol = text.indexOf('\n', pos);
    if (eol < 0) eol = text.length();
    String line = text.substring(pos, eol);
    pos = eol + 1;
    line.trim();
    int eq = line.indexOf('=');
    if (eq <= 0) continue;
    String key = line.substring(0, eq), val = line.substring(eq + 1);
    // "<secret>_clear=1" wipes a secret
    if (key.endsWith("_clear")) {
      String base = key.substring(0, key.length() - 6);
      for (int i = 0; i < n; i++)
        if (f[i].secret && base == f[i].key && val == "1") ((char *)f[i].ptr)[0] = 0;
      continue;
    }
    for (int i = 0; i < n; i++) {
      if (key != f[i].key) continue;
      switch (f[i].type) {
        case T::Str:
          if (f[i].secret && val.length() == 0) break;  // keep
          if (val.length() >= f[i].cap) {
            err = key + " is too long";
            return false;
          }
          snprintf((char *)f[i].ptr, f[i].cap, "%s", val.c_str());
          break;
        case T::U8:
        case T::U16: {
          int v = val.toInt();
          if (v < f[i].lo || v > f[i].hi) {
            err = key + " must be " + f[i].lo + ".." + f[i].hi;
            return false;
          }
          if (f[i].type == T::U8) *(uint8_t *)f[i].ptr = (uint8_t)v;
          else *(uint16_t *)f[i].ptr = (uint16_t)v;
          break;
        }
        case T::Bool: *(bool *)f[i].ptr = (val == "1" || val == "true" || val == "on"); break;
      }
    }
  }
  if (next.node[0] && !validNode(next.node)) { err = "node must be 1-8 digits"; return false; }
  if (next.defaultNode[0] && !validNode(next.defaultNode)) { err = "default node must be 1-8 digits"; return false; }
  if (!validHost(next.hubHost) || !validHost(next.dirDomain) || !validHost(next.hostname)) { err = "host names may only contain letters, digits, '.', '-' and ':'"; return false; }
  if (next.aslUser[0] && !appauth::validUser(next.aslUser)) { err = "portal callsign may only contain letters and digits"; return false; }
  if (next.clientId[0] && !appauth::validUuid(next.clientId)) { err = "clientId must be a UUID"; return false; }
  if (next.authMode == AUTH_APP && (!next.aslUser[0] || !next.aslPass[0])) { err = "App Authentication mode needs the AllStarLink portal callsign and password"; return false; }
  if (next.updUrl[0] && !rel::validUrl(next.updUrl)) { err = "update URL must be an http:// or https:// address"; return false; }
  for (int i = 0; i < 6; i++)
    if (!sched::valid(next.ev[i])) { err = "schedule event " + String(i + 1) + " is not valid (on,HH:MM,c|r,node,minutes)"; return false; }
  if (next.jitterMax < next.jitterMin) { err = "jitterMax must not be below jitterMin"; return false; }
  if (next.registerAsl && (!next.node[0] || !next.nodePassword[0])) { err = "registration needs the node number and its password"; return false; }
  *this = next;
  return true;
}
