#pragma once
// Streaming reader for the AllStarLink node listing reply (stats.allstarlink.org/api/stats/<node>). Portable: no Arduino headers.
// A busy hub's reply runs to 100 KB or more, so it is scanned as it arrives and only what the link map needs is kept:
//   stats.data.links[]                        the node numbers this node is linked to
//   stats.data.linkedNodes[].name / .callsign callsigns of those nodes
//   node.callsign                             this node's own callsign
// Chunk boundaries may fall anywhere. toJson() turns the result into the small reply the web page's map reads.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace stats {

constexpr int MAX_LINKS = 160;
constexpr int MAX_NAMES = 160;

struct Result {
  char callsign[16] = "";
  int nLinks = 0, nNames = 0;
  uint32_t links[MAX_LINKS];
  struct Name {
    uint32_t node;
    char call[16];
  } names[MAX_NAMES];
  bool sawStats = false;  // the reply had a "stats" part at all (a node that never reports has "stats":null)
};

class Scanner {
 public:
  explicit Scanner(Result &r) : r_(r) {}

  void feed(const char *p, size_t n)
  {
    for (size_t i = 0; i < n; i++) step(p[i]);
  }
  void finish() { flushNum(); }

 private:
  struct Frame {
    bool arr;
    char key[16];  // the key this container sits under; empty for the root and for array elements
  };
  Result &r_;
  Frame st_[10];
  int depth_ = 0;
  bool inStr_ = false, esc_ = false, wantKey_ = false;
  int skipU_ = 0;
  char s_[48];
  size_t sn_ = 0;
  char key_[16] = "";
  char num_[16];
  size_t nn_ = 0;
  uint32_t curName_ = 0;
  char curCall_[16] = "";

  static uint32_t toNode(const char *v)
  {
    while (*v && !(*v >= '0' && *v <= '9')) v++;  // a mode letter in front is not part of the number
    if (!*v) return 0;
    uint32_t n = 0;
    int digits = 0;
    for (; *v; v++) {
      if (*v < '0' || *v > '9') return 0;
      n = n * 10 + (uint32_t)(*v - '0');
      if (++digits > 8) return 0;
    }
    return n;
  }
  static void cleanCall(char *out, size_t cap, const char *in)
  {
    size_t n = 0;
    for (; *in && n + 1 < cap; in++)
      if ((*in >= '0' && *in <= '9') || (*in >= 'A' && *in <= 'Z') || (*in >= 'a' && *in <= 'z') || *in == '/' || *in == '-' || *in == '*' ||
          *in == '.' || *in == '+' || *in == ' ')
        out[n++] = *in;
    out[n] = 0;
  }
  bool top(bool arr, const char *key) const { return depth_ > 0 && st_[depth_ - 1].arr == arr && !strcmp(st_[depth_ - 1].key, key); }

  void value(const char *v)
  {
    // stats.data.links[]: frames root, "stats", "data", "links" (array)
    if (depth_ == 4 && top(true, "links") && !strcmp(st_[2].key, "data") && !strcmp(st_[1].key, "stats")) {
      uint32_t n = toNode(v);
      if (n && r_.nLinks < MAX_LINKS) r_.links[r_.nLinks++] = n;
    // stats.data.linkedNodes[] element: root, "stats", "data", "linkedNodes" (array), the element (object)
    } else if (depth_ == 5 && top(false, "") && !strcmp(st_[3].key, "linkedNodes") && st_[3].arr) {
      if (!strcmp(key_, "name")) curName_ = toNode(v);
      else if (!strcmp(key_, "callsign")) cleanCall(curCall_, sizeof(curCall_), v);
    // node.callsign
    } else if (depth_ == 2 && top(false, "node") && !strcmp(key_, "callsign")) {
      cleanCall(r_.callsign, sizeof(r_.callsign), v);
    }
  }
  void flushNum()
  {
    if (!nn_) return;
    num_[nn_] = 0;
    nn_ = 0;
    value(num_);
  }
  void endString()
  {
    s_[sn_] = 0;
    if (depth_ > 0 && !st_[depth_ - 1].arr && wantKey_) {
      snprintf(key_, sizeof(key_), "%s", s_);
      return;
    }
    value(s_);
  }
  void open(bool arr)
  {
    if (depth_ >= 10) {
      depth_ = 10;  // too deep to be what we want; count it so the closes balance
      deep_++;
      return;
    }
    Frame &f = st_[depth_];
    f.arr = arr;
    if (depth_ > 0 && !st_[depth_ - 1].arr) snprintf(f.key, sizeof(f.key), "%s", key_);
    else f.key[0] = 0;
    depth_++;
    if (!arr) wantKey_ = true;
    if (depth_ == 3 && arr == false && !strcmp(f.key, "data") && !strcmp(st_[1].key, "stats")) r_.sawStats = true;
    if (depth_ == 5 && !arr && st_[3].arr && !strcmp(st_[3].key, "linkedNodes")) {
      curName_ = 0;
      curCall_[0] = 0;
    }
  }
  void close()
  {
    if (deep_) {
      deep_--;
      return;
    }
    if (depth_ == 5 && !st_[4].arr && st_[3].arr && !strcmp(st_[3].key, "linkedNodes") && curName_ && curCall_[0] && r_.nNames < MAX_NAMES) {
      r_.names[r_.nNames].node = curName_;
      snprintf(r_.names[r_.nNames].call, sizeof(r_.names[r_.nNames].call), "%s", curCall_);
      r_.nNames++;
    }
    if (depth_ > 0) depth_--;
    // back in the parent: after an object closes inside an object the next token is a "," or "}"
    wantKey_ = false;
    key_[0] = 0;
  }
  int deep_ = 0;

  void step(char c)
  {
    if (inStr_) {
      if (skipU_) {
        skipU_--;
        return;
      }
      if (esc_) {
        esc_ = false;
        if (c == 'u') skipU_ = 4;
        else if (c == '"' || c == '\\' || c == '/') {
          if (sn_ + 1 < sizeof(s_)) s_[sn_++] = c;
        }
        return;
      }
      if (c == '\\') esc_ = true;
      else if (c == '"') {
        inStr_ = false;
        endString();
      } else if (sn_ + 1 < sizeof(s_))
        s_[sn_++] = c;
      return;
    }
    if ((c >= '0' && c <= '9') || c == '-') {
      if (nn_ + 1 < sizeof(num_)) num_[nn_++] = c;
      return;
    }
    if (c == '.' || c == 'e' || c == 'E' || c == '+') {  // part of a number (not one we want as a node number)
      if (nn_) {
        if (nn_ + 1 < sizeof(num_)) num_[nn_++] = c;
        return;
      }
    }
    flushNum();
    switch (c) {
      case '"': inStr_ = true; sn_ = 0; break;
      case '{': open(false); break;
      case '[': open(true); break;
      case '}':
      case ']': close(); break;
      case ',': wantKey_ = depth_ > 0 && !st_[depth_ - 1].arr; break;
      case ':': wantKey_ = false; break;
      default: break;
    }
  }
};

// {"node":"29931","callsign":"K5TEX","links":["41170",...],"names":{"41170":"N5XYZ",...}}
inline std::string toJson(const char *node, const Result &r)
{
  std::string o = "{\"node\":\"";
  o += node;
  o += "\",\"callsign\":\"";
  o += r.callsign;
  o += "\",\"stats\":";
  o += r.sawStats ? "true" : "false";
  o += ",\"links\":[";
  char b[40];
  for (int i = 0; i < r.nLinks; i++) {
    snprintf(b, sizeof(b), "%s\"%u\"", i ? "," : "", (unsigned)r.links[i]);
    o += b;
  }
  o += "],\"names\":{";
  for (int i = 0; i < r.nNames; i++) {
    snprintf(b, sizeof(b), "%s\"%u\":\"", i ? "," : "", (unsigned)r.names[i].node);
    o += b;
    o += r.names[i].call;
    o += "\"";
  }
  o += "}}";
  return o;
}

}  // namespace stats
