#pragma once
// Release list reader for the self-updater. Portable: no Arduino headers (compiled by the host tests).
//
// Reads the reply of a "list releases" call. GitHub (`/repos/<o>/<r>/releases`) and Gitea (`/api/v1/repos/<o>/<r>/releases`) answer with the
// same fields, so one reader serves both. Only these are kept, everything else (release notes, authors, ...) is skipped without being stored:
//   [ { "tag_name", "name", "prerelease", "draft", "assets": [ { "name", "browser_download_url", "size" } ] } ]
// A release carries one firmware file per board, named  espwavestar-<board>-<version>.bin  (<board> is BOARD_ID).
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace rel {

constexpr const char *BOARD_ID = "ws349";  // Waveshare ESP32-S3-Touch-LCD-3.49; a second board gets its own id, so its images never match

struct Ver {
  int v[3] = { 0, 0, 0 };
  bool ok = false;
};

// "1.1.104", "v1.1.104", "1.2" (build 0). Anything after the third number ("-rc1") is ignored. Not a version: ok = false.
inline Ver parseVer(const char *s)
{
  Ver r;
  if (!s) return r;
  if (*s == 'v' || *s == 'V') s++;
  int n = 0;
  while (n < 3) {
    if (*s < '0' || *s > '9') return Ver();
    long x = 0;
    while (*s >= '0' && *s <= '9') {
      x = x * 10 + (*s++ - '0');
      if (x > 100000) return Ver();
    }
    r.v[n++] = (int)x;
    if (*s != '.') break;
    s++;
  }
  r.ok = true;
  return r;
}

inline int cmp(const Ver &a, const Ver &b)
{
  for (int i = 0; i < 3; i++)
    if (a.v[i] != b.v[i]) return a.v[i] < b.v[i] ? -1 : 1;
  return 0;
}

struct Asset {
  std::string name, url;
  long size = 0;
};

struct Release {
  std::string tag, name;
  bool prerelease = false, draft = false;
  std::vector<Asset> assets;
};

namespace detail {

struct Rd {
  const char *p, *e;
  bool ok = true;

  void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
  bool eat(char c)
  {
    ws();
    if (p < e && *p == c) { p++; return true; }
    return false;
  }
  // a string; out == nullptr skips it
  bool str(std::string *out)
  {
    ws();
    if (p >= e || *p != '"') return ok = false;
    p++;
    while (p < e && *p != '"') {
      if (*p == '\\') {
        p++;
        if (p >= e) break;
        char c = *p++;
        if (c == 'u') {  // \uXXXX: kept as '?' (names and URLs are ASCII in practice)
          for (int i = 0; i < 4 && p < e; i++) p++;
          c = '?';
        } else if (c == 'n') c = '\n';
        else if (c == 't') c = '\t';
        else if (c == 'r') c = '\r';
        else if (c == 'b') c = '\b';
        else if (c == 'f') c = '\f';
        if (out) out->push_back(c);
      } else {
        if (out) out->push_back(*p);
        p++;
      }
    }
    if (p >= e) return ok = false;
    p++;
    return true;
  }
  bool skip(int depth = 0)
  {
    ws();
    if (p >= e || depth > 24) return ok = false;
    if (*p == '"') return str(nullptr);
    if (*p == '{' || *p == '[') {
      char close = *p == '{' ? '}' : ']';
      bool obj = *p == '{';
      p++;
      if (eat(close)) return true;
      for (;;) {
        if (obj && (!str(nullptr) || !eat(':'))) return ok = false;
        if (!skip(depth + 1)) return false;
        if (eat(',')) continue;
        if (eat(close)) return true;
        return ok = false;
      }
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;  // number, true, false, null
    return true;
  }
  bool boolean(bool &out)
  {
    ws();
    if (e - p >= 4 && !strncmp(p, "true", 4)) { out = true; p += 4; return true; }
    if (e - p >= 5 && !strncmp(p, "false", 5)) { out = false; p += 5; return true; }
    return skip();  // null
  }
  bool num(long &out)
  {
    ws();
    char *end;
    out = strtol(p, &end, 10);
    if (end == p) return skip();
    p = end;
    while (p < e && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) p++;  // a fraction: dropped
    return true;
  }
};

inline bool asset(Rd &r, Asset &a)
{
  if (!r.eat('{')) return r.ok = false;
  if (r.eat('}')) return true;
  for (;;) {
    std::string k;
    if (!r.str(&k) || !r.eat(':')) return r.ok = false;
    bool good;
    if (k == "name") good = r.str(&a.name);
    else if (k == "browser_download_url") good = r.str(&a.url);
    else if (k == "size") good = r.num(a.size);
    else good = r.skip();
    if (!good) return false;
    if (r.eat(',')) continue;
    if (r.eat('}')) return true;
    return r.ok = false;
  }
}

inline bool release(Rd &r, Release &x)
{
  if (!r.eat('{')) return r.ok = false;
  if (r.eat('}')) return true;
  for (;;) {
    std::string k;
    if (!r.str(&k) || !r.eat(':')) return r.ok = false;
    bool good;
    if (k == "tag_name") good = r.str(&x.tag);
    else if (k == "name") good = r.str(&x.name);
    else if (k == "prerelease") good = r.boolean(x.prerelease);
    else if (k == "draft") good = r.boolean(x.draft);
    else if (k == "assets") {
      good = true;
      r.ws();
      if (r.p < r.e && *r.p == '[') {
        r.p++;
        if (!r.eat(']')) {
          for (;;) {
            Asset a;
            if (!asset(r, a)) return false;
            x.assets.push_back(a);
            if (r.eat(',')) continue;
            if (r.eat(']')) break;
            return r.ok = false;
          }
        }
      } else good = r.skip();  // "assets": null
    } else good = r.skip();
    if (!good) return false;
    if (r.eat(',')) continue;
    if (r.eat('}')) return true;
    return r.ok = false;
  }
}

}  // namespace detail

// False when the reply is not a release list at all (a login page, an error object, cut off). Drafts are left out.
inline bool parse(const char *json, size_t n, std::vector<Release> &out)
{
  out.clear();
  detail::Rd r{ json, json + n };
  if (!r.eat('[')) return false;
  if (r.eat(']')) return true;
  for (;;) {
    Release x;
    if (!detail::release(r, x)) { out.clear(); return false; }
    if (!x.draft && x.tag.size()) out.push_back(x);
    if (r.eat(',')) continue;
    if (r.eat(']')) return true;
    out.clear();
    return false;
  }
}
inline bool parse(const std::string &json, std::vector<Release> &out) { return parse(json.data(), json.size(), out); }

// The firmware file of this board in a release, or null: espwavestar-<board>-<anything>.bin with a URL.
inline const Asset *pickAsset(const Release &r, const char *board = BOARD_ID)
{
  std::string pre = std::string("espwavestar-") + board + "-";
  for (const Asset &a : r.assets) {
    if (a.url.empty() || a.name.size() <= pre.size() + 4) continue;
    if (a.name.compare(0, pre.size(), pre) != 0) continue;
    if (a.name.compare(a.name.size() - 4, 4, ".bin") != 0) continue;
    return &a;
  }
  return nullptr;
}

// The checksum file of an image: the same name plus ".sha256" (what build.sh writes, `sha256sum` format: 64 hex digits, then the file name).
inline const Asset *pickSum(const Release &r, const Asset &image)
{
  std::string want = image.name + ".sha256";
  for (const Asset &a : r.assets)
    if (a.name == want && !a.url.empty()) return &a;
  return nullptr;
}

// The first token of a checksum file as 32 bytes. False unless it is exactly 64 hex digits (what follows, the file name, is ignored).
inline bool parseSha256(const char *s, size_t n, uint8_t out[32])
{
  size_t i = 0;
  while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
  if (i + 64 > n) return false;
  if (i + 64 < n && !(s[i + 64] == ' ' || s[i + 64] == '\t' || s[i + 64] == '\r' || s[i + 64] == '\n' || s[i + 64] == '*')) return false;
  for (int k = 0; k < 32; k++) {
    int v = 0;
    for (int h = 0; h < 2; h++) {
      char c = s[i + 2 * k + h];
      int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = v * 16 + d;
    }
    out[k] = (uint8_t)v;
  }
  return true;
}

// The newest release that has an image for this board (prereleases only when asked). Null when there is none.
inline const Release *newest(const std::vector<Release> &all, bool withPre, const char *board = BOARD_ID)
{
  const Release *best = nullptr;
  Ver bv;
  for (const Release &r : all) {
    Ver v = parseVer(r.tag.c_str());
    if (!v.ok || (r.prerelease && !withPre) || !pickAsset(r, board)) continue;
    if (!best || cmp(v, bv) > 0) { best = &r; bv = v; }
  }
  return best;
}

// Only http and https locations are followed; the URL comes from a reply, so it is checked before it is used.
inline bool validUrl(const char *u)
{
  if (!u) return false;
  size_t n = strlen(u);
  if (n < 10 || n > 400) return false;
  if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) return false;
  for (; *u; u++)
    if ((unsigned char)*u <= ' ' || *u == '"' || *u == '<' || *u == '>' || *u == '\\' || (unsigned char)*u >= 0x7f) return false;
  return true;
}

// A Gitea server writes asset links with its configured public name (ROOT_URL), which a device on the LAN may not be able to reach. For a Gitea list
// (its URL has /api/v1/) the asset is fetched from the same scheme, host and port the list came from; the path is kept. GitHub lists are left alone.
inline std::string rebaseUrl(const std::string &listUrl, const std::string &assetUrl)
{
  if (listUrl.find("/api/v1/") == std::string::npos) return assetUrl;
  size_t ls = listUrl.find("://"), as = assetUrl.find("://");
  if (ls == std::string::npos || as == std::string::npos) return assetUrl;
  size_t lp = listUrl.find('/', ls + 3), ap = assetUrl.find('/', as + 3);
  if (ap == std::string::npos) return assetUrl;
  return listUrl.substr(0, lp == std::string::npos ? listUrl.size() : lp) + assetUrl.substr(ap);
}

}  // namespace rel
