#pragma once
// Macros: a description and a string of DTMF digits to send to the node we are linked to. Portable (no Arduino): compiled by the
// host tests. The text form is the storage format (NVS) and the web page's: one line per macro, "description<TAB>digits".
#pragma GCC diagnostic ignored "-Wformat-truncation"  // text is cut to fit on purpose
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace macro {

constexpr int MAX = 16;        // macros
constexpr int DESC_LEN = 21;   // 20 characters and the terminator
constexpr int DIGITS_LEN = 21; // 20 DTMF digits and the terminator

struct Entry {
  char desc[DESC_LEN] = "";
  char digits[DIGITS_LEN] = "";
  bool empty() const { return !desc[0] && !digits[0]; }
};

// A DTMF digit: 0-9 * # A-D (letters are kept upper case).
inline bool validDigit(char c) { return (c >= '0' && c <= '9') || c == '*' || c == '#' || (c >= 'A' && c <= 'D'); }

// `in` as DTMF digits: spaces and dashes are dropped, a-d become A-D, anything else makes it invalid (false; `out` is not valid then).
inline bool cleanDigits(char *out, size_t cap, const char *in)
{
  size_t n = 0;
  for (; *in; in++) {
    char c = *in;
    if (c == ' ' || c == '-') continue;
    if (c >= 'a' && c <= 'd') c = (char)(c - 'a' + 'A');
    if (!validDigit(c)) { if (cap) out[0] = 0; return false; }
    if (n + 1 >= cap) break;  // too long: cut
    out[n++] = c;
  }
  if (cap) out[n] = 0;
  return true;
}

// printable ASCII only (no tab, newline, quote or backslash), trimmed, cut to fit
inline void cleanDesc(char *out, size_t cap, const char *in)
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

class List {
 public:
  int count() const { return n_; }
  const Entry &at(int i) const { return e_[i]; }
  Entry &at(int i) { return e_[i]; }

  // Appends an empty macro and returns its index, or -1 when the list is full.
  int add()
  {
    if (n_ >= MAX) return -1;
    e_[n_] = Entry();
    return n_++;
  }
  void removeAt(int i)
  {
    if (i < 0 || i >= n_) return;
    for (int k = i; k + 1 < n_; k++) e_[k] = e_[k + 1];
    n_--;
    e_[n_] = Entry();
  }

  // Replaces the list with `text`. Lines without digits, with invalid digits or past MAX are skipped (count returned); a line
  // with digits and no description is kept, the digits standing in for it.
  int parse(const char *text)
  {
    List fresh;
    int skipped = 0;
    const char *p = text;
    while (*p) {
      const char *eol = strchr(p, '\n');
      size_t len = eol ? (size_t)(eol - p) : strlen(p);
      char line[120];
      size_t cl = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
      memcpy(line, p, cl);
      line[cl] = 0;
      while (cl && line[cl - 1] == '\r') line[--cl] = 0;
      p += len + (eol ? 1 : 0);
      if (!line[0]) continue;
      char *tab = strchr(line, '\t');
      const char *dg = "";
      if (tab) { *tab = 0; dg = tab + 1; }
      Entry e;
      cleanDesc(e.desc, sizeof(e.desc), line);
      if (!cleanDigits(e.digits, sizeof(e.digits), dg) || !e.digits[0] || fresh.n_ >= MAX) { skipped++; continue; }
      fresh.e_[fresh.n_++] = e;
    }
    *this = fresh;
    return skipped;
  }

  // The text form. Macros with no digits are left out (nothing to send). Returns the length; stops at a whole line if `cap` is small.
  size_t serialize(char *out, size_t cap) const
  {
    size_t used = 0;
    if (cap) out[0] = 0;
    for (int i = 0; i < n_; i++) {
      if (!e_[i].digits[0]) continue;
      char line[DESC_LEN + DIGITS_LEN + 4];
      int n = snprintf(line, sizeof(line), "%s\t%s\n", e_[i].desc, e_[i].digits);
      if (used + (size_t)n + 1 > cap) break;
      memcpy(out + used, line, (size_t)n + 1);
      used += (size_t)n;
    }
    return used;
  }

 private:
  Entry e_[MAX];
  int n_ = 0;
};

// Sends macro digits one at a time: a tone and a gap each. Portable: the app calls next() with the clock and sends what it returns.
// Macros picked in quick succession queue up behind each other.
class Sender {
 public:
  static constexpr uint32_t STEP_MS = 180;  // one digit every 180 ms: a tone of 80 ms (see Iax2Client::sendDtmf) and a gap
  static constexpr int CAP = 64;
  // Queues `digits`. False (nothing queued) when they do not fit behind what is still waiting.
  bool add(const char *digits, uint32_t nowMs)
  {
    if (pos_ == len_) { pos_ = len_ = 0; at_ = nowMs; }  // idle: start now
    int n = (int)strlen(digits);
    if (len_ + n >= CAP) {
      if (pos_ == 0 || len_ - pos_ + n >= CAP) return false;
      memmove(q_, q_ + pos_, (size_t)(len_ - pos_));  // make room by dropping what was already sent
      len_ -= pos_;
      pos_ = 0;
    }
    memcpy(q_ + len_, digits, (size_t)n);
    len_ += n;
    q_[len_] = 0;
    return true;
  }
  void cancel() { pos_ = len_ = 0; q_[0] = 0; }
  bool busy() const { return pos_ < len_; }
  // The next digit to send now, or 0 when none is due.
  char next(uint32_t nowMs)
  {
    if (pos_ >= len_ || (int32_t)(nowMs - at_) < 0) return 0;
    at_ = nowMs + STEP_MS;
    return q_[pos_++];
  }

 private:
  char q_[CAP + 1] = "";
  int pos_ = 0, len_ = 0;
  uint32_t at_ = 0;
};

}  // namespace macro
