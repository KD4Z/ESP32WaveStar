#pragma once
// The list of nodes called before, with what the AllStarLink node listing says about each. Portable (no Arduino): compiled by
// the host tests.
//
// A node goes into the list when a call to it connects, at the top. Entries marked "keep" are favourites: they stay above the
// others and are never pushed out when the list is full. The same text is the storage format (NVS) and the web page's: one
// line per entry, "node<TAB>callsign<TAB>keep<TAB>server<TAB>description<TAB>location", keep being 0 or 1.
#pragma GCC diagnostic ignored "-Wformat-truncation"  // text is cut to fit on purpose
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace fav {

constexpr int MAX = 16;        // entries
constexpr int NODE_LEN = 12;   // with the terminator; node numbers are 1..8 digits
constexpr int LABEL_LEN = 16;  // the callsign (or a name the user types)
constexpr int SERVER_LEN = 24; // the listing's server name ("KD4Z-QTH"): tells one callsign's nodes apart
constexpr int DESC_LEN = 40;   // what the node is for: network / frequency and site name from the listing
constexpr int LOC_LEN = 24;    // where it is

struct Entry {
  char node[NODE_LEN] = "";
  char label[LABEL_LEN] = "";
  char server[SERVER_LEN] = "";
  char desc[DESC_LEN] = "";
  char loc[LOC_LEN] = "";
  bool keep = false;
};

inline bool validNode(const char *s)
{
  size_t n = strlen(s);
  if (n < 1 || n > 8) return false;
  for (size_t i = 0; i < n; i++)
    if (s[i] < '0' || s[i] > '9') return false;
  return true;
}

// Copies `in` to `out` keeping printable ASCII only (no tab, newline, quote or backslash), trimmed and cut to fit.
inline void cleanText(char *out, size_t cap, const char *in)
{
  size_t n = 0;
  for (; *in && n + 1 < cap; in++) {
    unsigned char ch = (unsigned char)*in;
    if (ch < 0x20 || ch > 0x7E || ch == '"' || ch == '\\') continue;
    if (ch == ' ' && (n == 0 || out[n - 1] == ' ')) continue;
    out[n++] = (char)ch;
  }
  while (n && out[n - 1] == ' ') n--;
  out[n] = 0;
}

// ---- the node listing (stats.allstarlink.org/api/stats/<node>) -----------------------------------------------------------

// Reads the JSON string value of "key" at or after `from`: unescapes \/ \" \\ and drops other escapes (non-ASCII). False when
// the key is absent, null or not terminated.
inline bool jsonString(const char *from, const char *key, char *out, size_t cap)
{
  char pat[40];
  snprintf(pat, sizeof(pat), "\"%s\":\"", key);
  const char *p = strstr(from, pat);
  if (!p) return false;
  p += strlen(pat);
  char tmp[160];
  size_t n = 0;
  while (*p && *p != '"') {
    char ch = *p++;
    if (ch == '\\') {
      char e = *p;
      if (!e) return false;
      p++;
      if (e == 'u') {  // \uXXXX: not ASCII text we keep
        for (int k = 0; k < 4 && *p; k++) p++;
        continue;
      }
      if (e == '/' || e == '"' || e == '\\') ch = e;
      else continue;
    }
    if (n + 1 < sizeof(tmp)) tmp[n++] = ch;
  }
  if (*p != '"') return false;
  tmp[n] = 0;
  cleanText(out, cap, tmp);
  return true;
}

struct NodeInfo {
  char callsign[LABEL_LEN] = "";
  char server[SERVER_LEN] = "";
  char desc[DESC_LEN] = "";
  char loc[LOC_LEN] = "";
};

// What the listing says about a node. `json` may be the start of the reply only (the node's own fields come early, after a
// possibly large "stats" part, so a few KB are enough) and need not be complete JSON. False when there is no callsign.
inline bool parseNodeInfo(const char *json, NodeInfo &out)
{
  out = NodeInfo();
  const char *at = strstr(json, "\"Node_ID\"");  // the node's own record starts here; "stats" before it is skipped
  if (!at) return false;
  if (!jsonString(at, "callsign", out.callsign, sizeof(out.callsign)) || !out.callsign[0]) return false;
  char freq[DESC_LEN] = "", site[DESC_LEN] = "";
  jsonString(at, "Server_Name", out.server, sizeof(out.server));
  jsonString(at, "node_frequency", freq, sizeof(freq));
  jsonString(at, "SiteName", site, sizeof(site));
  jsonString(at, "Location", out.loc, sizeof(out.loc));
  // "network or frequency - site name", leaving out an empty part or a repeat
  if (freq[0] && site[0] && strcmp(freq, site)) snprintf(out.desc, sizeof(out.desc), "%s - %s", freq, site);
  else snprintf(out.desc, sizeof(out.desc), "%s", freq[0] ? freq : site);
  return true;
}

// ---- the list ------------------------------------------------------------------------------------------------------------

class List {
 public:
  int count() const { return n_; }
  const Entry &at(int i) const { return e_[i]; }
  int find(const char *node) const
  {
    for (int i = 0; i < n_; i++)
      if (!strcmp(e_[i].node, node)) return i;
    return -1;
  }
  // In the list and nothing known about it yet: worth asking the listing.
  bool needsInfo(const char *node) const
  {
    int i = find(node);
    return i >= 0 && !e_[i].label[0] && !e_[i].server[0] && !e_[i].desc[0] && !e_[i].loc[0];
  }

  // A call to `node` connected: it moves to the top of its group (or joins the list there). When the list is full the oldest
  // entry that is not kept makes room; if every entry is kept, a new node is not added. True when anything changed.
  bool touch(const char *node)
  {
    if (!validNode(node)) return false;
    int i = find(node);
    bool added = false;
    if (i < 0) {
      if (n_ == MAX) {
        int drop = -1;
        for (int k = n_ - 1; k >= 0; k--)
          if (!e_[k].keep) { drop = k; break; }
        if (drop < 0) return false;
        removeAt(drop);
      }
      snprintf(e_[n_].node, sizeof(e_[n_].node), "%s", node);
      i = n_++;
      added = true;
    }
    int top = 0;  // the first position of its group
    if (!e_[i].keep) while (top < n_ && e_[top].keep) top++;
    if (i == top) return added;
    Entry t = e_[i];
    for (int k = i; k > top; k--) e_[k] = e_[k - 1];
    e_[top] = t;
    return true;
  }

  // Fills the fields of `node` that are still empty (what the user typed is never overwritten). True when anything changed.
  bool fillBlank(const char *node, const NodeInfo &info)
  {
    int i = find(node);
    if (i < 0) return false;
    Entry &e = e_[i];
    bool ch = false;
    if (!e.label[0] && info.callsign[0]) { snprintf(e.label, sizeof(e.label), "%s", info.callsign); ch = true; }
    if (!e.server[0] && info.server[0]) { snprintf(e.server, sizeof(e.server), "%s", info.server); ch = true; }
    if (!e.desc[0] && info.desc[0]) { snprintf(e.desc, sizeof(e.desc), "%s", info.desc); ch = true; }
    if (!e.loc[0] && info.loc[0]) { snprintf(e.loc, sizeof(e.loc), "%s", info.loc); ch = true; }
    return ch;
  }

  void removeAt(int i)
  {
    if (i < 0 || i >= n_) return;
    for (int k = i; k + 1 < n_; k++) e_[k] = e_[k + 1];
    n_--;
    e_[n_] = Entry();
  }

  // Replaces the list with `text` (see the format above). Bad lines and repeated nodes are skipped, whatever is beyond MAX is
  // dropped, and kept entries are moved above the others (otherwise the order is as given). Returns the number of lines skipped.
  int parse(const char *text)
  {
    List fresh;
    int skipped = 0;
    const char *p = text;
    while (*p) {
      const char *eol = strchr(p, '\n');
      size_t len = eol ? (size_t)(eol - p) : strlen(p);
      char line[200];
      size_t cl = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
      memcpy(line, p, cl);
      line[cl] = 0;
      while (cl && line[cl - 1] == '\r') line[--cl] = 0;
      p += len + (eol ? 1 : 0);
      if (!line[0]) continue;
      char *f[6] = { line, nullptr, nullptr, nullptr, nullptr, nullptr };
      int nf = 1;
      for (char *q = line; *q && nf < 6; q++)
        if (*q == '\t') { *q = 0; f[nf++] = q + 1; }
      if (!validNode(f[0]) || fresh.find(f[0]) >= 0 || fresh.n_ >= MAX) { skipped++; continue; }
      Entry &e = fresh.e_[fresh.n_++];
      snprintf(e.node, sizeof(e.node), "%s", f[0]);
      if (f[1]) cleanText(e.label, sizeof(e.label), f[1]);
      e.keep = f[2] && f[2][0] == '1';
      if (f[3]) cleanText(e.server, sizeof(e.server), f[3]);
      if (f[4]) cleanText(e.desc, sizeof(e.desc), f[4]);
      if (f[5]) cleanText(e.loc, sizeof(e.loc), f[5]);
    }
    *this = fresh;
    keepFirst();
    return skipped;
  }

  // The text form. Returns its length; the output stops at a whole line if `cap` is too small.
  size_t serialize(char *out, size_t cap) const
  {
    size_t used = 0;
    if (cap) out[0] = 0;
    for (int i = 0; i < n_; i++) {
      char line[NODE_LEN + LABEL_LEN + SERVER_LEN + DESC_LEN + LOC_LEN + 8];
      int n = snprintf(line, sizeof(line), "%s\t%s\t%d\t%s\t%s\t%s\n", e_[i].node, e_[i].label, e_[i].keep ? 1 : 0,
                       e_[i].server, e_[i].desc, e_[i].loc);
      if (used + (size_t)n + 1 > cap) break;
      memcpy(out + used, line, (size_t)n + 1);
      used += (size_t)n;
    }
    return used;
  }

 private:
  Entry e_[MAX];
  int n_ = 0;

  void keepFirst()
  {
    Entry sorted[MAX];
    int k = 0;
    for (int pass = 0; pass < 2; pass++)
      for (int i = 0; i < n_; i++)
        if (e_[i].keep == (pass == 0)) sorted[k++] = e_[i];
    for (int i = 0; i < n_; i++) e_[i] = sorted[i];
  }
};

}  // namespace fav
