#pragma once
// The Wi-Fi networks the board may join: up to four SSID/password pairs, each with an enabled flag. The order is the order they
// are tried in. Portable (no Arduino): compiled by the host tests; the NVS side is in WifiNvs.cpp, the connecting in
// app/WifiLink.cpp, the set-up page in WifiPortal.cpp.
//
// The web page's text form (GET and POST /api/wifi), one line per network:
//   out:  ssid<TAB>pass_set<TAB>enabled          (passwords never leave the board: pass_set is 0 or 1)
//   in:   ssid<TAB>pass<TAB>keep|clear<TAB>enabled
// An empty pass with "keep" keeps the stored password of the network with that SSID; with "clear" the network is open.
// A POST replaces the whole ordered list, so edit, delete, reorder and enable/disable are all one save.
#pragma GCC diagnostic ignored "-Wformat-truncation"  // text is cut to fit on purpose
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace wifi {

constexpr int MAX_SLOTS = 4;
constexpr int SSID_MAX = 32;  // bytes
constexpr int PASS_MAX = 63;  // WPA2 pass-phrase; an open network has none
constexpr int ROUNDS = 6;     // passes through the list before giving up

struct Slot {
  char ssid[SSID_MAX + 1] = "";
  char pass[PASS_MAX + 1] = "";
  bool enabled = true;
  bool empty() const { return !ssid[0]; }
};

// 1 to 32 bytes, no control characters (the text form uses tab and newline).
inline bool validSsid(const char *s)
{
  size_t n = strlen(s);
  if (n < 1 || n > (size_t)SSID_MAX) return false;
  for (size_t i = 0; i < n; i++)
    if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
  return true;
}

// Empty (open network) or 8 to 63 printable ASCII characters.
inline bool validPass(const char *p)
{
  size_t n = strlen(p);
  if (n == 0) return true;
  if (n < 8 || n > (size_t)PASS_MAX) return false;
  for (size_t i = 0; i < n; i++)
    if ((unsigned char)p[i] < 0x20 || (unsigned char)p[i] > 0x7E) return false;
  return true;
}

class Store {
 public:
  int count() const { return n_; }  // filled slots; they are always the first ones
  const Slot &at(int i) const { return s_[i]; }
  bool full() const { return n_ == MAX_SLOTS; }
  int find(const char *ssid) const
  {
    for (int i = 0; i < n_; i++)
      if (!strcmp(s_[i].ssid, ssid)) return i;
    return -1;
  }
  int usable() const  // networks that are filled and enabled: the ones tried
  {
    int k = 0;
    for (int i = 0; i < n_; i++)
      if (s_[i].enabled) k++;
    return k;
  }
  bool anyEnabled() const { return usable() > 0; }

  // A network typed into the set-up page. A known SSID gets its password updated in place (no duplicate); a new one takes the
  // first empty slot, or replaces slot 4 when all are taken. The slot is enabled. Returns its index, or -1 for bad input.
  int saveFromPortal(const char *ssid, const char *pass)
  {
    if (!validSsid(ssid) || !validPass(pass)) return -1;
    int i = find(ssid);
    if (i < 0) i = n_ < MAX_SLOTS ? n_++ : MAX_SLOTS - 1;
    fill(s_[i], ssid, pass, true);
    return i;
  }

  // Raw store of slot i (used when reading NVS); false when the values are bad. Call compact() after loading all slots.
  bool set(int i, const char *ssid, const char *pass, bool enabled)
  {
    if (i < 0 || i >= MAX_SLOTS || !validSsid(ssid) || !validPass(pass)) return false;
    fill(s_[i], ssid, pass, enabled);
    if (i >= n_) n_ = i + 1;
    return true;
  }
  // Closes gaps so the filled slots come first.
  void compact()
  {
    int k = 0;
    for (int i = 0; i < MAX_SLOTS; i++)
      if (!s_[i].empty()) {
        if (k != i) { s_[k] = s_[i]; s_[i] = Slot(); }
        k++;
      }
    n_ = k;
  }
  void remove(int i)
  {
    if (i < 0 || i >= n_) return;
    for (int k = i; k + 1 < MAX_SLOTS; k++) s_[k] = s_[k + 1];
    s_[MAX_SLOTS - 1] = Slot();
    n_--;
  }
  bool move(int i, int dir)
  {
    int j = i + dir;
    if (i < 0 || i >= n_ || j < 0 || j >= n_) return false;
    Slot t = s_[i];
    s_[i] = s_[j];
    s_[j] = t;
    return true;
  }
  void clear() { *this = Store(); }

  // The text form for the page (passwords left out).
  std::string serializeApi() const
  {
    std::string o;
    for (int i = 0; i < n_; i++) {
      o += s_[i].ssid;
      o += s_[i].pass[0] ? "\t1" : "\t0";
      o += s_[i].enabled ? "\t1\n" : "\t0\n";
    }
    return o;
  }

  // Replaces the list with `text` (see the top). All or nothing: on a problem `err` says what and the list is unchanged.
  bool parseApi(const char *text, std::string &err)
  {
    Store fresh;
    const char *p = text;
    while (*p) {
      const char *eol = strchr(p, '\n');
      size_t len = eol ? (size_t)(eol - p) : strlen(p);
      std::string line(p, len);
      p += len + (eol ? 1 : 0);
      while (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty()) continue;
      std::string f[4];
      int nf = 0;
      size_t start = 0;
      for (;;) {
        size_t t = line.find('\t', start);
        if (nf == 3 || t == std::string::npos) { f[nf++] = line.substr(start); break; }
        f[nf++] = line.substr(start, t - start);
        start = t + 1;
      }
      const std::string &ssid = f[0];
      if (fresh.n_ >= MAX_SLOTS) { err = "at most 4 networks"; return false; }
      if (!validSsid(ssid.c_str())) { err = "network names are 1 to 32 characters"; return false; }
      if (fresh.find(ssid.c_str()) >= 0) { err = "\"" + ssid + "\" is listed twice"; return false; }
      std::string pass = f[1];
      if (pass.empty() && f[2] != "clear") {  // keep what is stored for this network
        int old = find(ssid.c_str());
        if (old < 0) { err = "enter the password for \"" + ssid + "\" (or mark it open)"; return false; }
        pass = s_[old].pass;
      }
      if (!validPass(pass.c_str())) { err = "passwords are 8 to 63 characters: \"" + ssid + "\""; return false; }
      fill(fresh.s_[fresh.n_], ssid.c_str(), pass.c_str(), nf < 4 || f[3] != "0");
      fresh.n_++;
    }
    if (!fresh.anyEnabled()) { err = "keep at least one network enabled"; return false; }
    *this = fresh;
    return true;
  }

 private:
  Slot s_[MAX_SLOTS];
  int n_ = 0;
  static void fill(Slot &s, const char *ssid, const char *pass, bool en)
  {
    snprintf(s.ssid, sizeof(s.ssid), "%s", ssid);
    snprintf(s.pass, sizeof(s.pass), "%s", pass);
    s.enabled = en;
  }
};

// The order networks are tried in: the enabled ones, starting at slot `first` (or the next enabled one after it), wrapping, for
// `rounds` passes. Time-free: the caller says when an attempt has failed.
class Rotation {
 public:
  void begin(const Store &st, int first, int rounds = ROUNDS)
  {
    n_ = 0;
    k_ = 0;
    rounds_ = rounds;
    for (int d = 0; d < st.count(); d++) {
      int i = (first + d) % st.count();
      if (st.at(i).enabled) order_[n_++] = i;
    }
  }
  bool done() const { return n_ == 0 || k_ >= n_ * rounds_; }
  int current() const { return done() ? -1 : order_[k_ % n_]; }  // the slot to try now
  int round() const { return n_ ? k_ / n_ : 0; }                // 0-based pass
  int position() const { return n_ ? k_ % n_ : 0; }             // 0-based place in this pass
  int size() const { return n_; }
  void advance() { if (!done()) k_++; }

 private:
  int order_[MAX_SLOTS] = {};
  int n_ = 0, k_ = 0, rounds_ = ROUNDS;
};

}  // namespace wifi
