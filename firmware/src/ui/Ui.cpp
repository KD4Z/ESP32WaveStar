#include "Ui.h"
#pragma GCC diagnostic ignored "-Wformat-truncation"  // text is cut to fit on purpose
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui {
using namespace gfx;

namespace {

// ---- palette -------------------------------------------------------------------------------------------------------
constexpr Color BG = hex(0x0A0E13), CARD = hex(0x131A22), CARD2 = hex(0x1C2632), EDGE = hex(0x2A3647);
constexpr Color TEXT = hex(0xE8EEF4), DIM = hex(0x8896A8), FAINT = hex(0x4A596B);
constexpr Color TEAL = hex(0x2DD4BF), TEAL_D = hex(0x0E7C70), GREEN = hex(0x22C55E), GREEN_D = hex(0x15803D);
constexpr Color RED = hex(0xEF4444), RED_D = hex(0xA61B1B), AMBER = hex(0xF59E0B), AMBER_D = hex(0x92580A);
constexpr Color BLUE = hex(0x60A5FA);

// ---- helpers -------------------------------------------------------------------------------------------------------
bool isPressed(const Model &m, Act a, int arg = 0)
{
  bool keyed = a == Act::Key || a == Act::SchedOpen || a == Act::SchedToggle || a == Act::SchedKey || a == Act::SchedAction ||
               a == Act::MacPick || a == Act::MacOpen || a == Act::MacKey || a == Act::MacField;
  return m.pressed.act == a && (!keyed || m.pressed.arg == arg);
}

void ellipsize(char *out, size_t cap, const char *in, const Font &f, int maxW)
{
  snprintf(out, cap, "%s", in);
  if (Canvas::textWidth(out, f) <= maxW) return;
  size_t n = strlen(out);
  while (n > 1) {
    n--;
    out[n] = 0;
    char tmp[80];
    snprintf(tmp, sizeof(tmp), "%s\u2026", out);
    if (Canvas::textWidth(tmp, f) <= maxW) {
      snprintf(out, cap, "%s", tmp);
      return;
    }
  }
}

// Greedy word wrap into at most two lines (the second is ellipsized by the caller if it is still too long).
void wrap2(const char *in, const Font &f, int maxW, char *l1, char *l2)
{
  l1[0] = l2[0] = 0;
  bool second = false;
  const char *p = in;
  while (*p) {
    char word[40];
    int n = 0;
    while (*p && *p != ' ' && n < 38) word[n++] = *p++;
    word[n] = 0;
    while (*p == ' ') p++;
    char *dst = second ? l2 : l1;
    char trial[100];
    snprintf(trial, sizeof(trial), "%s%s%s", dst, dst[0] ? " " : "", word);
    if (!second && l1[0] && Canvas::textWidth(trial, f) > maxW) {
      second = true;
      snprintf(l2, 56, "%s", word);
    } else {
      snprintf(dst, 56, "%s", trial);
    }
  }
}

void arc(Canvas &c, float cx, float cy, float r, float a0, float a1, float thick, Color col, int alpha = 255)
{
  const int N = 10;
  float px = cx + r * cosf(a0), py = cy + r * sinf(a0);
  for (int i = 1; i <= N; i++) {
    float a = a0 + (a1 - a0) * i / N;
    float x = cx + r * cosf(a), y = cy + r * sinf(a);
    c.line(px, py, x, y, thick, col, alpha);
    px = x;
    py = y;
  }
}

// ---- icons (drawn from primitives, size ~16-22 px) -------------------------------------------------------------------
void iconWifi(Canvas &c, int x, int y, int bars)  // 18 x 14
{
  for (int i = 0; i < 4; i++) {
    int h = 4 + i * 3;
    Color col = bars < 0 ? FAINT : (i < bars ? TEXT : FAINT);
    c.fillRoundRect(x + i * 5, y + 14 - h, 3, h, 1, col);
  }
  if (bars < 0) c.line(x, y + 13, x + 17, y + 1, 1.6f, RED);
}

void iconBattery(Canvas &c, int x, int y, int pct, bool charging)  // 26 x 12
{
  c.strokeRoundRect(x, y, 22, 12, 3, 1.4f, DIM);
  c.fillRoundRect(x + 22, y + 4, 3, 4, 1, DIM);
  if (pct >= 0) {
    Color col = charging ? TEAL : (pct < 15 ? RED : (pct < 35 ? AMBER : GREEN));
    int w = pct * 16 / 100;
    if (w < 2) w = 2;
    c.fillRoundRect(x + 3, y + 3, w, 6, 1, col);
  }
}

void iconGear(Canvas &c, float cx, float cy, Color col, Color hole)
{
  for (int i = 0; i < 8; i++) {
    float a = i * (float)M_PI / 4;
    c.line(cx + 6 * cosf(a), cy + 6 * sinf(a), cx + 9.5f * cosf(a), cy + 9.5f * sinf(a), 3.2f, col);
  }
  c.fillCircle(cx, cy, 7.5f, col);
  c.fillCircle(cx, cy, 3.2f, hole);
}

void iconLock(Canvas &c, int x, int y, Color col, bool locked)  // padlock, 14 x 18
{
  c.fillRoundRect(x, y + 8, 14, 10, 2, col);
  if (locked) {
    arc(c, x + 7.0f, y + 6.0f, 4.5f, (float)M_PI, 2.0f * (float)M_PI, 1.8f, col);
    c.line(x + 2.5f, y + 6, x + 2.5f, y + 9, 1.8f, col);
    c.line(x + 11.5f, y + 6, x + 11.5f, y + 9, 1.8f, col);
  } else {  // shackle swung open on the right
    arc(c, x + 7.0f, y + 4.0f, 4.5f, (float)M_PI, 2.0f * (float)M_PI, 1.8f, col);
    c.line(x + 2.5f, y + 4, x + 2.5f, y + 9, 1.8f, col);
  }
}

void iconMic(Canvas &c, int cx, int y, Color col)  // ~14 x 22, centred on cx  // ~14 x 22, centred on cx
{
  c.fillRoundRect(cx - 4, y, 8, 13, 4, col);
  arc(c, (float)cx, y + 9.0f, 7.0f, 0.0f, (float)M_PI, 1.8f, col);
  c.line((float)cx, y + 16, (float)cx, y + 20, 1.8f, col);
  c.line((float)cx - 4, y + 20.5f, (float)cx + 4, y + 20.5f, 1.8f, col);
}

void iconBackspace(Canvas &c, int cx, int cy, Color col)  // ~22 x 14
{
  c.fillTriangle(cx - 11.0f, (float)cy, cx - 4.0f, cy - 7.0f, cx - 4.0f, cy + 7.0f, col);
  c.fillRoundRect(cx - 5, cy - 7, 16, 14, 2, col);
  c.line(cx - 0.5f, cy - 3, cx + 5.5f, cy + 3, 1.6f, CARD2);
  c.line(cx + 5.5f, cy - 3, cx - 0.5f, cy + 3, 1.6f, CARD2);
}

void iconChevron(Canvas &c, int x, int cy, Color col)
{
  c.line((float)x + 8, cy - 8.0f, (float)x, (float)cy, 2.4f, col);
  c.line((float)x, (float)cy, (float)x + 8, cy + 8.0f, 2.4f, col);
}

// ---- widgets ---------------------------------------------------------------------------------------------------------
void button(Canvas &c, const Rect &r, Color top, Color bottom, bool pressed, int radius = 12)
{
  if (pressed) {
    top = mix(top, hex(0xFFFFFF), 40);
    bottom = mix(bottom, hex(0xFFFFFF), 30);
  }
  c.fillRoundRectGradient(r.x, r.y, r.w, r.h, radius, top, bottom);
  if (!pressed) c.strokeRoundRect(r.x, r.y, r.w, r.h, radius, 1.0f, hex(0xFFFFFF), 22);
}

void slider(Canvas &c, int x, int y, int w, int value, Color fill, bool active)
{
  int knobX = x + value * w / 100;
  c.fillRoundRect(x, y - 3, w, 6, 3, EDGE);
  c.fillRoundRect(x, y - 3, knobX - x < 6 ? 6 : knobX - x, 6, 3, fill);
  c.fillCircle((float)knobX, (float)y, active ? 10.0f : 8.0f, hex(0x000000), 70);
  c.fillCircle((float)knobX, (float)y, active ? 9.0f : 7.0f, TEXT);
}

void sw(Canvas &c, int x, int y, bool on)  // 44 x 24
{
  c.fillRoundRect(x, y, 44, 24, 12, on ? TEAL_D : EDGE);
  c.fillCircle(on ? x + 32.0f : x + 12.0f, y + 12.0f, 9.0f, on ? TEAL : DIM);
}

const char *linkText(Link l)
{
  switch (l) {
    case Link::Resolving: return "Looking up\u2026";
    case Link::Calling: return "Calling\u2026";
    case Link::Authenticating: return "Signing in\u2026";
    case Link::Connected: return "Connected";
    case Link::Failed: return "Call failed";
    default: return "Ready";
  }
}

Color linkColor(Link l)
{
  switch (l) {
    case Link::Resolving:
    case Link::Calling:
    case Link::Authenticating: return AMBER;
    case Link::Connected: return GREEN;
    case Link::Failed: return RED;
    default: return DIM;
  }
}

void formatTime(char *out, size_t cap, uint32_t s)
{
  if (s >= 3600) snprintf(out, cap, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
  else snprintf(out, cap, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

bool busyLink(Link l) { return l == Link::Resolving || l == Link::Calling || l == Link::Authenticating; }

// ---- settings layout --------------------------------------------------------------------------------------------------
Rect sBack(bool p) { return p ? Rect{ 8, 8, 92, 36 } : Rect{ 8, 8, 92, 36 }; }
Rect sRestart(bool p) { return p ? Rect{ 16, 330, 140, 34 } : Rect{ 126, 126, 150, 32 }; }  // System tab
Rect sWifi(bool p) { return p ? Rect{ 16, 290, 140, 34 } : Rect{ 126, 126, 150, 32 }; }     // Network tab
// landscape: label, track and value share a row; portrait: the track sits under the label
const char *const kTabNames[TAB_COUNT] = { "Levels", "TX Equalizer", "Macros", "Toggles", "Scheduler", "Mic Mode", "Network", "Update", "System", "Test Tone", "About" };
const char *const kTabNamesP[TAB_COUNT] = { "Levels", "TX EQ", "Macros", "Toggles", "Scheduler", "Mic", "Network", "Update", "System", "", "About" };  // portrait has no Test tab; portrait tabs are 50 px wide
// landscape: a rail of tabs on the left of the card; portrait: two rows of tabs above it
// landscape: the rail scrolls by `scroll` px and shows 120 px of it (y 52..172)
constexpr int kRailTop = 52, kRailH = 120, kRailStep = 23;
int tabSlot(bool p, int i) { return p && i > TAB_TEST ? i - 1 : i; }  // portrait has no Test Tone tab: the ones after it move up
// portrait, Macros tab: the title, tabs and card sit kMacDy lower, under a full-width Execute button
constexpr int kMacDy = 44;
int portDy(const Model &m) { return m.portrait && m.tab == TAB_MACROS ? kMacDy : 0; }
Rect sTab(bool p, int i, int scroll = 0, int dy = 0) { if (p) i = tabSlot(p, i); return p ? Rect{ 8 + (i % 3) * 52, 78 + dy + (i / 3) * 19, 50, 18 } : Rect{ 8, kRailTop + i * kRailStep - scroll, 96, 20 }; }
// Schedule list: portrait, one row per event; landscape, two columns of three. The switch sits at the right of its cell.
Rect schRow(bool p, int i)
{
  if (p) return Rect{ 8, 160 + i * 62, 156, 60 };
  return Rect{ 118 + (i / 3) * 258, 56 + (i % 3) * 36, 252, 34 };
}
Rect schSwitch(bool p, int i) { Rect r = schRow(p, i); return Rect{ r.x + r.w - 64, r.y, 64, r.h > 40 ? 36 : r.h }; }
// Schedule editor (the whole frame). Landscape: steppers on the left, node and keypad on the right.
Rect edDone(bool) { return Rect{ 8, 8, 92, 36 }; }
Rect edClear(bool p) { return p ? Rect{ 100, 8, 64, 36 } : Rect{ 108, 8, 76, 36 }; }
Rect edOn(bool p) { return p ? Rect{ 8, 80, 156, 34 } : Rect{ 440, 8, 192, 36 }; }
Rect edHour(bool p) { return p ? Rect{ 8, 120, 156, 38 } : Rect{ 8, 54, 140, 38 }; }
Rect edMin(bool p) { return p ? Rect{ 8, 162, 156, 38 } : Rect{ 156, 54, 140, 38 }; }
Rect edAct(bool p) { return p ? Rect{ 8, 206, 156, 32 } : Rect{ 8, 98, 288, 32 }; }
Rect edDur(bool p) { return p ? Rect{ 8, 246, 156, 38 } : Rect{ 8, 134, 288, 34 }; }
Rect edNode(bool p) { return p ? Rect{ 8, 290, 156, 34 } : Rect{ 312, 54, 320, 34 }; }
Rect edDn(const Rect &r) { return Rect{ r.x, r.y, 44, r.h }; }
Rect edUp(const Rect &r) { return Rect{ r.x + r.w - 44, r.y, 44, r.h }; }
const char kEdKeys[12] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '<', '0', ' ' };
const char kEdKeysL[12] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '<', ' ' };  // landscape: two rows of six
char edKeyChar(bool p, int i) { return p ? kEdKeys[i] : kEdKeysL[i]; }
Rect edKey(bool p, int i)
{
  if (p) return Rect{ 8 + (i % 3) * 53, 334 + (i / 3) * 48, 50, 44 };
  return Rect{ 312 + (i % 6) * 54, 94 + (i / 6) * 40, 52, 36 };
}
void durText(char *out, size_t cap, uint16_t d)
{
  if (d == 0) snprintf(out, cap, "Unlimited");
  else if (d % 60 == 0) snprintf(out, cap, "%u h", (unsigned)(d / 60));
  else snprintf(out, cap, "%u min", (unsigned)d);
}
Rect sCard(bool p, int dy = 0) { return p ? Rect{ 8, 156 + dy, 156, 396 - dy } : Rect{ 112, 52, 520, 112 }; }
// Levels: landscape: label, track and value share a row; portrait: the track sits under the label
int sTrackX(bool p) { return p ? 20 : 228; }
int sTrackW(bool p) { return p ? 132 : 330; }
Rect sSliderRow(bool p, int i) { return p ? Rect{ 8, 164 + i * 58, 156, 56 } : Rect{ 120, 56 + i * 36, 504, 34 }; }
int sTrackY(bool p, const Rect &r) { return r.y + (p ? 40 : 17); }
// Toggles
// landscape: two columns of rows 36 apart; portrait: one column
Rect sMode(bool p) { return p ? Rect{ 8, 164, 156, 66 } : Rect{ 120, 56, 250, 34 }; }
Rect sBeeps(bool p) { return p ? Rect{ 8, 234, 156, 34 } : Rect{ 120, 92, 250, 34 }; }
Rect sPttLock(bool p) { return p ? Rect{ 8, 272, 156, 34 } : Rect{ 382, 56, 250, 34 }; }
Rect sAutoRc(bool p) { return p ? Rect{ 8, 310, 156, 34 } : Rect{ 382, 92, 250, 34 }; }
Rect sSaver(bool p) { return p ? Rect{ 8, 348, 156, 66 } : Rect{ 120, 128, 250, 34 }; }
// the Off | 5 | 15 | 30 selector inside the row (32 px per segment)
int sSaverX(bool p) { Rect r = sSaver(p); return p ? r.x + 12 : r.x + r.w - 136; }
const int kSaverMins[4] = { 0, 5, 15, 30 };
int sSaverY(bool p) { Rect r = sSaver(p); return p ? r.y + 34 : r.y + 3; }
// Macros tab: a scrolling list, one row per macro and an "Add" row
Rect macView(bool p) { return p ? Rect{ 8, 158 + kMacDy, 156, 392 - kMacDy } : Rect{ 114, 54, 516, 108 }; }
// Execute and Edit sit in the header, right-justified (portrait: stacked beside Back), so the list gets the whole card
Rect macExec(bool p) { return p ? Rect{ 8, 48, 156, 36 } : Rect{ 420, 8, 110, 36 }; }
Rect macEditBtn(bool p) { return p ? Rect{ 0, 0, 0, 0 } : Rect{ 538, 8, 94, 36 }; }  // landscape only
int macStep(bool p) { return p ? 56 : 36; }
Rect macRow(bool p, int i, int scroll) { return p ? Rect{ 14, 162 + kMacDy + i * 56 - scroll, 144, 52 } : Rect{ 120, 58 + i * 36 - scroll, 496, 34 }; }
int macRows(const Model &m) { return m.macCount + (m.macCount < MAC_MAX ? 1 : 0); }
// Macro editor (landscape only; the app turns the screen while it is open): buttons, two fields, and a keyboard on the right
Rect mdDone() { return Rect{ 8, 8, 92, 36 }; }
Rect mdDelete() { return Rect{ 108, 8, 84, 36 }; }
Rect mdField(int f) { return Rect{ 8, f ? 124 : 70, 254, 30 }; }
constexpr char KB_BS = '\b', KB_SHIFT = 14;
constexpr int KB_KEYS = 45;
char kbChar(int i)
{
  static const char rows[4][11] = { "1234567890", "qwertyuiop", "asdfghjkl\b", "\016zxcvbnm*#" };  // \016 = KB_SHIFT
  if (i < 40) return rows[i / 10][i % 10];
  static const char last[5] = { '-', '.', ' ', '/', '?' };
  return last[i - 40];
}
Rect kbRect(int i)
{
  if (i < 40) return Rect{ 270 + (i % 10) * 36, 10 + (i / 10) * 32, 34, 30 };
  switch (i - 40) {
    case 0: return Rect{ 270, 138, 34, 30 };
    case 1: return Rect{ 306, 138, 34, 30 };
    case 2: return Rect{ 342, 138, 214, 30 };  // the space bar
    case 3: return Rect{ 558, 138, 34, 30 };
    default: return Rect{ 594, 138, 34, 30 };
  }
}
// in the digits field only 0-9 * # A-D are typed
bool kbForDigits(char ch) { return (ch >= '0' && ch <= '9') || ch == '*' || ch == '#' || (ch >= 'a' && ch <= 'd') || ch == KB_BS; }
// Toggles: one more row
Rect sMacKeep(bool p) { return p ? Rect{ 8, 418, 156, 34 } : Rect{ 382, 128, 250, 34 }; }
// Test tab (landscape): tone selector on the first row, the key button on the second
Rect tTone() { return Rect{ 226, 54, 300, 28 }; }
Rect tLevel() { return Rect{ 226, 88, 300, 28 }; }
Rect tKey() { return Rect{ 120, 122, 250, 38 }; }
// Mic: landscape, a four-way selector over the trim slider; portrait, four stacked buttons, then the trim slider
Rect micOpt(bool p, int i) { return p ? Rect{ 14, 164 + i * 38, 144, 34 } : Rect{ 226 + i * 100, 58, 100, 28 }; }
Rect micTrimRow(bool p) { return p ? Rect{ 8, 322, 156, 56 } : Rect{ 120, 92, 504, 34 }; }
const char *const kMicOpt[4] = { "Top", "Bottom", "Sum", "Difference" };
const char *const kMicDesc[4] = { "Top microphone only", "Bottom microphone only", "Top + bottom, averaged", "Bottom inverted 180\xC2\xB0, then summed: cancels noise" };
float micTrimDb(int v) { return (v - 50) * 6.0f / 50.0f; }
// Audio: five vertical sliders and a Flat button
int eqCx(bool p, int i) { return p ? 24 + i * 31 : 162 + i * 80; }
int eqTop(bool p) { return p ? 206 : 76; }
int eqH(bool p) { return p ? 280 : 56; }
Rect eqBand(bool p, int i) { return p ? Rect{ eqCx(p, i) - 15, 172, 31, 340 } : Rect{ eqCx(p, i) - 40, 52, 80, 112 }; }
Rect sUpdCheck(bool p) { return p ? Rect{ 16, 330, 140, 34 } : Rect{ 126, 126, 150, 32 }; }
Rect sUpdOlder(bool p) { return p ? Rect{ 16, 284, 66, 32 } : Rect{ 520, 58, 40, 30 }; }
Rect sUpdNewer(bool p) { return p ? Rect{ 90, 284, 66, 32 } : Rect{ 566, 58, 40, 30 }; }
Rect sUpdChannel(bool p) { return p ? Rect{ 16, 416, 140, 30 } : Rect{ 350, 59, 146, 30 }; }  // Stable | Pre-Release
Rect sUpdInstall(bool p) { return p ? Rect{ 16, 372, 140, 34 } : Rect{ 288, 126, 230, 32 }; }
Rect sEqFlat(bool p) { return p ? Rect{ 16, 520, 140, 28 } : Rect{ 548, 120, 76, 30 }; }
int eqValue(bool p, int y)
{
  int v = (eqTop(p) + eqH(p) - y) * 100 / eqH(p);
  return v < 0 ? 0 : (v > 100 ? 100 : v);
}
const char *const kEqFreq[5] = { "200", "500", "1k", "2k", "3.2k" };

int sliderValue(int x, int x0, int w)
{
  int v = (x - x0) * 100 / w;
  return v < 0 ? 0 : (v > 100 ? 100 : v);
}

// The microphone bar covers 50..100 (nothing below 50 is useful), so the bar's whole length is the useful range.
constexpr int MIC_MIN = 50;
int micBar(int gain) { return gain <= MIC_MIN ? 0 : (gain - MIC_MIN) * 2; }
int micFromBar(int v) { return MIC_MIN + (v + 1) / 2; }

}  // namespace

// ---- screens -------------------------------------------------------------------------------------------------------------

void Ui::render(Canvas &c, const Model &m)
{
  c.resetClip();
  if (m.screen == Screen::Update) {  // nothing else may draw over a firmware update
    c.clear(BG);
    renderUpdate(c, m);
    return;
  }
  if (m.saver) {
    renderSaver(c, m);
    return;
  }
  if (m.screen == Screen::Settings && m.schedEdit >= 0) {
    c.clear(BG);
    renderSchedEdit(c, m);
    return;
  }
  c.clear(BG);
  if (m.screen == Screen::Settings && m.macEdit >= 0) {
    renderMacEdit(c, m);
    return;
  }
  if (m.macOpen && !m.portrait && m.screen == Screen::Main) {
    renderMacChooser(c, m);
  } else if (m.favOpen && !m.portrait && m.screen == Screen::Main) {
    renderFavorites(c, m);  // it covers nearly the whole frame: the main screen is not drawn under it (a redraw costs real time)
  } else {
    switch (m.screen) {
      case Screen::Boot: renderBoot(c, m); break;
      case Screen::WifiSetup: renderWifiSetup(c, m); break;
      case Screen::Settings: renderSettings(c, m); break;
      case Screen::TouchTest: renderTouchTest(c, m); break;
      default: renderMain(c, m); break;
    }
  }
  if (m.toast[0] && m.screen != Screen::Boot) {
    // a '\n' in the message makes a second line
    char l1[48], l2[48] = "";
    snprintf(l1, sizeof(l1), "%s", m.toast);
    if (char *nl = strchr(l1, '\n')) { *nl = 0; snprintf(l2, sizeof(l2), "%s", nl + 1 - l1 + m.toast); }
    const int lines = l2[0] ? 2 : 1, h = lines == 2 ? 58 : 36, rad = lines == 2 ? 20 : 18;
    int tw = Canvas::textWidth(l1, FONT_BODYB), tw2 = lines == 2 ? Canvas::textWidth(l2, FONT_BODYB) : 0;
    int w = (tw > tw2 ? tw : tw2) + 36;
    int cw = c.width(), ch = c.height();
    if (w > cw - 12) w = cw - 12;
    int x = (cw - w) / 2, y = ch - 14 - h;
    c.shadow(x, y, w, h, rad, 6, hex(0x000000), 140);
    c.fillRoundRect(x, y, w, h, rad, hex(0x2B3A4D));
    c.strokeRoundRect(x, y, w, h, rad, 1.0f, hex(0xFFFFFF), 40);
    char fit[56];
    ellipsize(fit, sizeof(fit), l1, FONT_BODYB, w - 36);
    c.text(cw / 2, y + 9, fit, FONT_BODYB, TEXT, Align::Center);
    if (lines == 2) {
      ellipsize(fit, sizeof(fit), l2, FONT_BODYB, w - 36);
      c.text(cw / 2, y + 31, fit, FONT_BODYB, TEXT, Align::Center);
    }
  }
}

static bool schedUnused(const SchedRow &e) { return !e.on && !e.restart && !e.node[0] && e.hour == 0 && e.minute == 0; }

void Ui::renderSchedTab(Canvas &c, const Model &m, const Rect &cd)
{
  const bool P = m.portrait;
  (void)cd;
  for (int i = 0; i < SCHED_MAX; i++) {
    Rect r = schRow(P, i);
    const SchedRow &e = m.sched[i];
    c.fillRoundRect(r.x, r.y, r.w, r.h, 10, isPressed(m, Act::SchedOpen, i) ? EDGE : CARD2);
    char tm[8], d[16], detail[32], fit[32];
    if (schedUnused(e)) {
      if (P) {
        snprintf(tm, sizeof(tm), "%d", i + 1);
        c.text(r.x + 10, r.y + 3, tm, FONT_BODYB, DIM);
        c.text(r.x + 10, r.y + 34, "Tap to set", FONT_SMALL, FAINT);
      } else {
        snprintf(detail, sizeof(detail), "%d   Tap to set", i + 1);
        c.text(r.x + 10, r.y + 9, detail, FONT_SMALL, FAINT);
      }
      continue;
    }
    snprintf(tm, sizeof(tm), "%02d:%02d", e.hour, e.minute);
    durText(d, sizeof(d), e.dur);
    if (e.restart) snprintf(detail, sizeof(detail), "Restart");
    else if (P) snprintf(detail, sizeof(detail), "Node %s", e.node[0] ? e.node : "-");
    else snprintf(detail, sizeof(detail), "%s  %s", e.node[0] ? e.node : "no node", d);
    if (P) {
      c.text(r.x + 10, r.y + 3, tm, FONT_BODYB, e.on ? TEXT : DIM);
      sw(c, r.x + r.w - 54, r.y + 5, e.on);
      c.text(r.x + 10, r.y + 27, detail, FONT_SMALL, e.on ? TEAL : DIM);
      if (!e.restart) c.text(r.x + 10, r.y + 41, d, FONT_SMALL, FAINT);
    } else {
      c.text(r.x + 10, r.y + 6, tm, FONT_BODYB, e.on ? TEXT : DIM);
      ellipsize(fit, sizeof(fit), detail, FONT_SMALL, r.w - 136);
      c.text(r.x + 76, r.y + 9, fit, FONT_SMALL, e.on ? TEAL : DIM);
      sw(c, r.x + r.w - 54, r.y + 5, e.on);
    }
  }
}

static void stepper(Canvas &c, const Rect &r, const char *text, bool dnDown, bool upDown, bool dim)
{
  c.fillRoundRect(r.x, r.y, r.w, r.h, 10, CARD);
  c.fillRoundRect(r.x + 1, r.y + 1, 42, r.h - 2, 9, dnDown ? EDGE : CARD2);
  c.fillRoundRect(r.x + r.w - 43, r.y + 1, 42, r.h - 2, 9, upDown ? EDGE : CARD2);
  c.text(r.x + 22, r.y + r.h / 2 - 10, "-", FONT_BODYB, dim ? FAINT : TEXT, Align::Center);
  c.text(r.x + r.w - 22, r.y + r.h / 2 - 10, "+", FONT_BODYB, dim ? FAINT : TEXT, Align::Center);
  c.text(r.x + r.w / 2, r.y + r.h / 2 - 10, text, FONT_BODYB, dim ? FAINT : TEXT, Align::Center);
}

void Ui::renderSchedEdit(Canvas &c, const Model &m)
{
  const bool P = m.portrait;
  const SchedRow &e = m.sched[m.schedEdit];
  Rect d = edDone(P);
  c.fillRoundRect(d.x, d.y, d.w, d.h, 12, isPressed(m, Act::SchedDone) ? EDGE : CARD2);
  c.text(d.x + d.w / 2, d.y + 9, "Done", FONT_BODYB, TEXT, Align::Center);
  Rect cl = edClear(P);
  c.fillRoundRect(cl.x, cl.y, cl.w, cl.h, 12, isPressed(m, Act::SchedClear) ? EDGE : CARD2);
  c.text(cl.x + cl.w / 2, cl.y + 9, "Clear", FONT_BODY, DIM, Align::Center);
  char t[24];
  snprintf(t, sizeof(t), "Event %d", m.schedEdit + 1);
  if (P) c.text(86, 52, t, FONT_BODYB, TEAL, Align::Center);
  else c.text(300, 11, t, FONT_TITLE, TEAL, Align::Center);

  Rect on = edOn(P);
  c.text(on.x + 4, on.y + (P ? 8 : 9), "Enabled", FONT_BODY, TEXT);
  sw(c, on.x + on.w - (P ? 52 : 60), on.y + (P ? 5 : 6), e.on);
  snprintf(t, sizeof(t), "Hour  %02d", e.hour);
  stepper(c, edHour(P), t, isPressed(m, Act::SchedHourDn), isPressed(m, Act::SchedHourUp), false);
  snprintf(t, sizeof(t), "Min  %02d", e.minute);
  stepper(c, edMin(P), t, isPressed(m, Act::SchedMinDn), isPressed(m, Act::SchedMinUp), false);
  Rect a = edAct(P);
  c.fillRoundRect(a.x, a.y, a.w, a.h, 16, EDGE);
  c.fillRoundRect(a.x + 2 + (e.restart ? a.w / 2 - 2 : 0), a.y + 2, a.w / 2 - 2, a.h - 4, 14, TEAL_D);
  c.text(a.x + a.w / 4, a.y + 7, "Connect", FONT_SMALL, e.restart ? DIM : TEXT, Align::Center);
  c.text(a.x + a.w * 3 / 4, a.y + 7, "Restart", FONT_SMALL, e.restart ? TEXT : DIM, Align::Center);
  durText(t, sizeof(t), e.dur);
  stepper(c, edDur(P), t, isPressed(m, Act::SchedDurDn), isPressed(m, Act::SchedDurUp), e.restart);
  Rect nd = edNode(P);
  c.fillRoundRect(nd.x, nd.y, nd.w, nd.h, 10, CARD);
  char nodeText[24];
  if (e.restart) snprintf(nodeText, sizeof(nodeText), "no node needed");
  else snprintf(nodeText, sizeof(nodeText), "Node %s%s", e.node, e.node[0] ? "" : "-");
  c.text(nd.x + nd.w / 2, nd.y + 7, nodeText, FONT_BODYB, e.restart ? FAINT : TEAL, Align::Center);
  for (int i = 0; i < 12; i++) {
    char ch = edKeyChar(P, i);
    if (ch == ' ') continue;
    Rect k = edKey(P, i);
    c.fillRoundRect(k.x, k.y, k.w, k.h, 10, isPressed(m, Act::SchedKey, ch) ? EDGE : CARD2);
    char s2[2] = { ch, 0 };
    c.text(k.x + k.w / 2, k.y + (P ? 11 : 7), s2, FONT_BODYB, e.restart ? FAINT : TEXT, Align::Center);
  }
}

// Black frame with a block of text that hops to another place every 15 s (the app bumps saverSlot) so no pixel stays lit.
// The backlight is nearly off here, so the text is large, white, and the link state sits on a coloured plate:
// amber while linked, red without Wi-Fi, green otherwise.
void Ui::renderSaver(Canvas &c, const Model &m)
{
  constexpr Color SV_WHITE = hex(0xFFFFFF), SV_AMBER = hex(0xB45309), SV_RED = hex(0xC81E1E), SV_GREEN = hex(0x15803D);
  c.clear(hex(0x000000));
  const int cw = c.width(), ch = c.height();
  char l1[40], l1b[24] = "", bat[32], tm[8], up[12] = "";
  if (m.link == Link::Connected) snprintf(l1, sizeof(l1), "Connected to node %s", m.node);
  else if (m.reconnecting) snprintf(l1, sizeof(l1), "Reconnecting");
  else if (m.link == Link::Idle || m.link == Link::Failed) snprintf(l1, sizeof(l1), "Idle");
  else snprintf(l1, sizeof(l1), "Connecting");
  const Color plate = m.link == Link::Connected ? SV_AMBER : (m.wifiBars < 0 ? SV_RED : SV_GREEN);
  const Font &f1 = FONT_SV1, &f2 = FONT_SV2, &f3 = FONT_SV3, &f4 = FONT_SV4;
  const int padX = 12, padY = 5;
  if (Canvas::textWidth(l1, f1) > cw - 2 * padX - 8) {  // narrow frame: break before "node"
    if (char *p = strstr(l1, "node ")) {
      snprintf(l1b, sizeof(l1b), "%s", p);
      *p = 0;
      while (p > l1 && p[-1] == ' ') *--p = 0;
    }
  }
  snprintf(tm, sizeof(tm), "%s", m.clock[0] ? m.clock : "--:--");
  if (m.link == Link::Connected) snprintf(up, sizeof(up), "%u:%02u:%02u", (unsigned)(m.connectedSec / 3600), (unsigned)(m.connectedSec / 60 % 60), (unsigned)(m.connectedSec % 60));
  if (m.battPct >= 0) snprintf(bat, sizeof(bat), "Battery %d%%%s", m.battPct, m.charging ? " (charging)" : "");
  else snprintf(bat, sizeof(bat), "Battery --");
  const char *l5 = "Tap to resume";

  // the clock line carries the time linked, after a middle dot; if that does not fit, it gets a line of its own
  char clockLine[32];
  snprintf(clockLine, sizeof(clockLine), up[0] ? "%s  \u00b7  %s" : "%s", tm, up);
  bool upOwnLine = false;
  if (up[0] && Canvas::textWidth(clockLine, f2) > cw - 8) {
    snprintf(clockLine, sizeof(clockLine), "%s", tm);
    upOwnLine = true;
  }

  const int gap = 6;
  int lines1 = l1b[0] ? 2 : 1;
  int pw = Canvas::textWidth(l1, f1), t;
  if ((t = Canvas::textWidth(l1b, f1)) > pw) pw = t;
  pw += 2 * padX;
  int ph = lines1 * f1.height + 2 * padY;
  int bw = pw, bh = ph + gap + f2.height + gap + f3.height + gap + f4.height;
  if (upOwnLine) bh += f3.height;
  if ((t = Canvas::textWidth(clockLine, f2)) > bw) bw = t;
  if ((t = Canvas::textWidth(bat, f3)) > bw) bw = t;
  if (upOwnLine && (t = Canvas::textWidth(up, f3)) > bw) bw = t;
  if ((t = Canvas::textWidth(l5, f4)) > bw) bw = t;
  if (bw > cw) bw = cw;
  // a pseudo-random spot per slot, kept inside the frame
  uint32_t h = (uint32_t)(m.saverSlot + 1) * 2654435761u;
  h ^= h >> 15;
  h *= 2246822519u;
  h ^= h >> 13;
  int rx = cw - bw > 0 ? cw - bw : 0, ry = ch - bh > 0 ? ch - bh : 0;
  int x = (int)((h & 0xFFFF) % (uint32_t)(rx + 1)), y = (int)((h >> 16) % (uint32_t)(ry + 1));
  int cx = x + bw / 2;
  c.fillRoundRect(cx - pw / 2, y, pw, ph, 10, plate);
  c.text(cx, y + padY, l1, f1, SV_WHITE, Align::Center);
  if (l1b[0]) c.text(cx, y + padY + f1.height, l1b, f1, SV_WHITE, Align::Center);
  y += ph + gap;
  c.text(cx, y, clockLine, f2, SV_WHITE, Align::Center);
  y += f2.height + gap;
  if (upOwnLine) {
    c.text(cx, y, up, f3, SV_WHITE, Align::Center);
    y += f3.height;
  }
  c.text(cx, y, bat, f3, hex(0xE8EEF4), Align::Center);
  y += f3.height + gap;
  c.text(cx, y, l5, f4, hex(0xB4C0CE), Align::Center);
}

void Ui::renderBoot(Canvas &c, const Model &m)
{
  // four-point star
  const int cw = c.width(), oy = (c.height() - H) / 2;  // portrait: the same composition, centred on the tall frame
  const float cx = cw / 2.0f, cy = 42 + oy, a = 22, b = 6;
  c.fillTriangle(cx, cy - a, cx - b, cy - b, cx + b, cy - b, TEAL);
  c.fillTriangle(cx, cy + a, cx - b, cy + b, cx + b, cy + b, TEAL);
  c.fillTriangle(cx - a, cy, cx - b, cy - b, cx - b, cy + b, TEAL);
  c.fillTriangle(cx + a, cy, cx + b, cy - b, cx + b, cy + b, TEAL);
  c.fillRect((int)(cx - b), (int)(cy - b), (int)(2 * b), (int)(2 * b), TEAL);
  c.text(cw / 2, 76 + oy, "ESPWaveStar", FONT_TITLE, TEXT, Align::Center);
  if (m.portrait) {
    c.text(cw / 2, 106 + oy, "AllStarLink", FONT_BODY, DIM, Align::Center);
    c.text(cw / 2, 126 + oy, "radioless node", FONT_BODY, DIM, Align::Center);
  } else {
    c.text(cw / 2, 106, "AllStarLink radioless node", FONT_BODY, DIM, Align::Center);
  }
  if (m.status[0]) {
    char fit[56];
    ellipsize(fit, sizeof(fit), m.status, FONT_SMALL, cw - 16);
    c.text(cw / 2, (m.portrait ? 156 : 140) + oy, fit, FONT_SMALL, FAINT, Align::Center);
  }
}

void Ui::renderUpdate(Canvas &c, const Model &m)
{
  const int cw = c.width(), oy = (c.height() - H) / 2;
  const float cx = cw / 2.0f, cy = 30 + oy, a = 18, b = 5;
  c.fillTriangle(cx, cy - a, cx - b, cy - b, cx + b, cy - b, TEAL);
  c.fillTriangle(cx, cy + a, cx - b, cy + b, cx + b, cy + b, TEAL);
  c.fillTriangle(cx - a, cy, cx - b, cy - b, cx - b, cy + b, TEAL);
  c.fillTriangle(cx + a, cy, cx + b, cy - b, cx + b, cy + b, TEAL);
  c.fillRect((int)(cx - b), (int)(cy - b), (int)(2 * b), (int)(2 * b), TEAL);
  c.text(cw / 2, 58 + oy, m.updPct >= 100 ? "Update complete" : "Updating firmware", m.portrait ? FONT_BODYB : FONT_TITLE, TEXT, Align::Center);
  const int bw = m.portrait ? 132 : 420, bx = (cw - bw) / 2, by = 100 + oy;
  c.fillRoundRect(bx, by, bw, 12, 6, CARD2);
  const int fw = bw * (m.updPct > 100 ? 100 : m.updPct) / 100;
  if (fw >= 12) c.fillRoundRect(bx, by, fw, 12, 6, TEAL);
  else if (fw > 0) c.fillRect(bx, by, fw, 12, TEAL);
  if (m.portrait) {
    c.text(cw / 2, 124 + oy, m.updPct >= 100 ? "Restarting\u2026" : "Do not power off", FONT_BODY, DIM, Align::Center);
    c.text(cw / 2, 146 + oy, "It restarts when done", FONT_SMALL, FAINT, Align::Center);
  } else {
    c.text(cw / 2, 124, m.updPct >= 100 ? "Restarting\u2026" : "Do not power off. The device will restart when the update is finished.", FONT_BODY, DIM, Align::Center);
  }
}

void Ui::renderTouchTest(Canvas &c, const Model &m)
{
  // a crosshair to tap, and how many are left
  const float x = m.ttX, y = m.ttY;
  c.ring(x, y, 11.0f, 2.0f, TEAL);
  c.fillCircle(x, y, 2.5f, TEXT);
  c.line(x - 18, y, x - 6, y, 1.5f, TEAL);
  c.line(x + 6, y, x + 18, y, 1.5f, TEAL);
  c.line(x, y - 18, x, y - 6, 1.5f, TEAL);
  c.line(x, y + 6, x, y + 18, 1.5f, TEAL);
  char t[48];
  snprintf(t, sizeof(t), "Touch test  %u / %u", (unsigned)m.ttIndex + 1, (unsigned)m.ttTotal);
  const int tx = m.ttX < 320 ? 400 : 60;  // keep the text clear of the target
  c.text(tx, 60, t, FONT_TITLE, TEXT);
  c.text(tx, 92, "tap the centre of the cross, lift, repeat", FONT_BODY, DIM);
}

void Ui::renderWifiSetup(Canvas &c, const Model &m)
{
  if (m.portrait) {
    c.fillRoundRect(8, 8, 156, 624, 14, CARD);
    iconWifi(c, 22, 24, 3);
    c.text(48, 18, "Wi-Fi setup", FONT_BODYB, TEXT);
    char fit[56];
    int y = 64;
    auto step = [&](const char *n, const char *l1, const char *l2, const char *hi) {
      c.fillCircle(30, y + 10, 11, TEAL_D);
      c.text(30, y + 1, n, FONT_BODYB, TEXT, Align::Center);
      c.text(50, y + 1, l1, FONT_BODY, DIM);
      if (l2[0]) c.text(50, y + 22, l2, FONT_BODY, DIM);
      if (hi[0]) {
        const Font &hf = Canvas::textWidth(hi, FONT_BODYB) <= 108 ? FONT_BODYB : FONT_SMALL;
        ellipsize(fit, sizeof(fit), hi, hf, 108);
        c.text(50, y + (l2[0] ? 44 : 22), fit, hf, TEAL);
      }
      y += 100;
    };
    step("1", "Join the", "Wi-Fi network", m.apName);
    step("2", "Open", "", "192.168.4.1");
    step("3", "Choose your", "network and its", "password");
    c.text(86, 600, "tap to close", FONT_SMALL, FAINT, Align::Center);
    return;
  }
  c.fillRoundRect(8, 8, 624, 156, 14, CARD);
  iconWifi(c, 28, 26, 3);
  c.text(54, 20, "Wi-Fi setup", FONT_TITLE, TEXT);
  char line[80];
  c.fillCircle(36, 74, 11, TEAL_D);
  c.text(36, 65, "1", FONT_BODYB, TEXT, Align::Center);
  snprintf(line, sizeof(line), "Join the Wi-Fi network");
  c.text(58, 65, line, FONT_BODY, DIM);
  c.text(58 + Canvas::textWidth(line, FONT_BODY) + 8, 65, m.apName, FONT_BODYB, TEAL);
  c.fillCircle(36, 108, 11, TEAL_D);
  c.text(36, 99, "2", FONT_BODYB, TEXT, Align::Center);
  c.text(58, 99, "Open", FONT_BODY, DIM);
  c.text(58 + Canvas::textWidth("Open", FONT_BODY) + 8, 99, "http://192.168.4.1", FONT_BODYB, TEAL);
  c.fillCircle(36, 142, 11, TEAL_D);
  c.text(36, 133, "3", FONT_BODYB, TEXT, Align::Center);
  c.text(58, 133, "Choose your network and enter its password", FONT_BODY, DIM);
  c.text(W - 24, 22, "tap to close", FONT_SMALL, FAINT, Align::Right);
}

void Ui::renderMain(Canvas &c, const Model &m)
{
  const bool connected = m.link == Link::Connected;
  const bool busy = busyLink(m.link);
  const bool P = m.portrait;

  // ---- status card
  Rect s = MainLayout::status(P);
  c.fillRoundRect(s.x, s.y, s.w, s.h, 14, CARD);
  const int iy = m.ssid[0] && !P ? -4 : 0;  // landscape: lift the icons to make room for the network name below them
  iconWifi(c, s.x + 12, s.y + 12 + iy, m.wifiBars);
  iconBattery(c, s.x + 40, s.y + 13 + iy, m.battPct, m.charging);
  if (m.ssid[0]) {  // the network we are on, under the icons
    char fit[40];
    ellipsize(fit, sizeof(fit), m.ssid, FONT_SMALL, s.w - 24);
    c.text(s.x + 12, s.y + (P ? 26 : 22), fit, FONT_SMALL, DIM);
  }
  Rect g = MainLayout::gear(P);
  const bool gearDown = isPressed(m, Act::OpenSettings);  // teal while held: the settings open on release
  if (gearDown) c.fillRoundRect(g.x, g.y, g.w, g.h, 10, TEAL_D);
  iconGear(c, g.x + g.w / 2.0f, g.y + g.h / 2.0f, gearDown ? TEXT : DIM, gearDown ? TEAL_D : CARD);

  const int dy = P ? 0 : 6;  // landscape: clear of the lock button under the card
  Color lc = linkColor(m.link);
  bool pulse = busy && ((m.nowMs / 400) & 1);
  c.fillCircle(s.x + 17.0f, s.y + 56.0f - dy, 5.5f, lc, pulse ? 110 : 255);
  c.text(s.x + 30, s.y + 47 - dy, m.link == Link::Connected && m.legacyAuth ? "Connected-WT" : linkText(m.link), FONT_BODYB, lc == DIM ? TEXT : lc);

  char buf[64];
  if (connected || busy || m.link == Link::Failed) snprintf(buf, sizeof(buf), "Node %s", m.node);
  else if (m.lastNode[0]) snprintf(buf, sizeof(buf), "Last: %s", m.lastNode);
  else snprintf(buf, sizeof(buf), "No node yet");
  const Font &nf = Canvas::textWidth(buf, FONT_TITLE) <= 120 ? FONT_TITLE : FONT_BODYB;
  c.text(s.x + 12, s.y + 70 - dy, buf, nf, (connected || busy) ? TEXT : DIM);

  if (connected && m.tx) {
    // transmit VU meter: bigger, with peak hold and a verdict on the level
    const int segs = 20, x0 = s.x + 10, y0 = s.y + 97 - dy, sw = 4, gap = 2;
    int lit = (m.level * segs + 50) / 100;
    int pk = (m.peak * segs) / 100; if (pk > segs - 1) pk = segs - 1;
    for (int i = 0; i < segs; i++) {
      Color col = i < 13 ? GREEN : (i < 17 ? AMBER : RED);
      bool on = i < lit || i == pk;
      c.fillRoundRect(x0 + i * (sw + gap), y0, sw, 14, 2, on ? col : CARD2);
    }
    const char *msg = m.muted ? "Mic muted" : (m.clip ? "Too loud" : (m.peak < 35 ? "Speak up" : "Good level"));
    Color mc = m.muted ? AMBER : (m.clip ? RED : (m.peak < 35 ? AMBER : GREEN));
    c.text(s.x + 12, s.y + 115 - dy, msg, FONT_SMALL, mc);
  } else if (connected) {
    char t[16];
    formatTime(t, sizeof(t), m.connectedSec);
    if (m.rttMs) snprintf(buf, sizeof(buf), "%s  \u00b7  %u ms", t, m.rttMs);
    else snprintf(buf, sizeof(buf), "%s", t);
    c.text(s.x + 12, s.y + 98 - dy, buf, FONT_SMALL, DIM);
    if (m.linkCount >= 0) {  // linked nodes, right-aligned on the same row: "55 nodes", or just "55" when that does not fit
      char n[16];
      snprintf(n, sizeof(n), "%d node%s", m.linkCount, m.linkCount == 1 ? "" : "s");
      int room = s.w - 24 - Canvas::textWidth(buf, FONT_SMALL) - 8;
      if (Canvas::textWidth(n, FONT_SMALL) > room) snprintf(n, sizeof(n), "%d", m.linkCount);
      int w = Canvas::textWidth(n, FONT_SMALL);
      if (w <= room) c.text(s.x + s.w - 12 - w, s.y + 98 - dy, n, FONT_SMALL, TEAL);
    }
  } else {
    char first[56], rest[56];
    wrap2(m.status, FONT_SMALL, s.w - 24, first, rest);
    char fit[56];
    ellipsize(fit, sizeof(fit), rest, FONT_SMALL, s.w - 24);
    Color col = m.link == Link::Failed ? hex(0xF08A8A) : DIM;
    c.text(s.x + 12, s.y + 96 - dy, first, FONT_SMALL, col);
    if (rest[0]) c.text(s.x + 12, s.y + 111 - dy, fit, FONT_SMALL, col);
  }

  // level meter: 14 segments, green to red, lit by the active side
  if (connected && !m.tx) {
    const int segs = 14, x0 = s.x + 12, y0 = s.y + 116 - dy, sw = 6, gap = 2;
    int lit = (m.rx || m.tx) ? (m.level * segs + 50) / 100 : 0;
    if ((m.rx || m.tx) && lit < 1) lit = 1;
    for (int i = 0; i < segs; i++) {
      Color col = i < 9 ? GREEN : (i < 12 ? AMBER : RED);
      bool on = i < lit;
      c.fillRoundRect(x0 + i * (sw + gap), y0, sw, 9, 2, on ? col : CARD2);
    }
  }
  // screen lock
  {
    Rect v = MainLayout::lock(P);
    if (P) c.fillRoundRect(8, v.y - 4, 156, 36, 14, CARD);
    c.fillRoundRect(v.x, v.y, v.w, v.h, 10, m.locked ? TEAL_D : (isPressed(m, Act::Lock) ? EDGE : CARD2));
    iconLock(c, v.x + 12, v.y + 5, m.locked ? TEXT : DIM, m.locked);
    c.text(v.x + 36, v.y + 5, m.locked ? "Locked" : "Lock screen", FONT_SMALL, m.locked ? TEXT : DIM);
  }

  // ---- number field
  Rect f = MainLayout::field(P);
  c.fillRoundRect(f.x, f.y, f.w, f.h, 12, CARD);
  if (!P) c.text(f.x + 14, f.y + 11, connected ? "DTMF" : "NODE", FONT_SMALL, FAINT);
  int tx = f.x + (P ? 12 : 62);
  int room = f.w - (tx - f.x) - 52;  // the backspace key sits at the right end
  auto numFont = [&](const char *t) -> const Font & {
    return Canvas::textWidth(t, FONT_KEY) <= room ? FONT_KEY : (Canvas::textWidth(t, FONT_TITLE) <= room ? FONT_TITLE : FONT_BODYB);
  };
  auto numY = [&](const Font &fnt) { return f.y + (&fnt == &FONT_KEY ? 3 : (&fnt == &FONT_TITLE ? 7 : 10)); };
  if (m.typed[0]) {
    const Font &nf2 = numFont(m.typed);
    int w = c.text(tx, numY(nf2), m.typed, nf2, TEXT);
    if (!connected && ((m.nowMs / 500) & 1) == 0) c.fillRect(tx + w + 2, f.y + 7, 2, 24, TEAL);
  } else if (!connected && m.lastNode[0]) {
    const Font &nf2 = numFont(m.lastNode);
    c.text(tx, numY(nf2), m.lastNode, nf2, FAINT);
    if (!P) c.text(tx + Canvas::textWidth(m.lastNode, nf2) + 12, f.y + 12, "tap Connect to redial", FONT_SMALL, FAINT);
  } else if (!connected) {
    c.text(tx, f.y + 12, P ? "node number" : "enter a node number", P ? FONT_SMALL : FONT_BODY, FAINT);
  } else {
    c.text(tx, f.y + 12, P ? "send DTMF" : "keys are sent to the node", FONT_SMALL, FAINT);
  }
  Rect b = MainLayout::backspace(P);
  c.fillRoundRect(b.x, b.y, b.w, b.h, 9, isPressed(m, Act::Backspace) ? EDGE : CARD2);
  iconBackspace(c, b.x + b.w / 2, b.y + b.h / 2, m.typed[0] ? TEXT : FAINT);

  // ---- keypad
  const char *KEYS = MainLayout::keyChars(P);
  for (int i = 0; i < MainLayout::KEY_COUNT; i++) {
    Rect k = MainLayout::key(P, i);
    bool p = isPressed(m, Act::Key, KEYS[i]);
    Color top = p ? hex(0x3B5068) : hex(0x243142), bot = p ? hex(0x2D4156) : hex(0x1A2431);
    c.fillRoundRectGradient(k.x, k.y, k.w, k.h, 10, top, bot);
    char s2[2] = { KEYS[i], 0 };
    bool sym = KEYS[i] == '*' || KEYS[i] == '#';
    bool letter = KEYS[i] >= 'A' && KEYS[i] <= 'D';
    Color fg = sym ? TEAL : (letter ? (connected ? AMBER : FAINT) : TEXT);
    c.text(k.x + k.w / 2, k.y + (sym ? 12 : 11), s2, FONT_KEY, fg, Align::Center);
  }

  // ---- PTT
  {
    Rect r = MainLayout::ptt(P);
    bool pp = isPressed(m, Act::Ptt);
    const char *label = "TALK", *sub = m.pttLatch ? "tap on, tap off" : "hold to talk";
    Color top, bot, fg = TEXT;
    if (!connected) {
      top = hex(0x1E2833);
      bot = hex(0x18212B);
      fg = FAINT;
      sub = "connect to a node first";
    } else if (m.tx) {
      top = RED;
      bot = RED_D;
      label = "ON AIR";
      sub = m.muted ? "mic muted" : (m.pttLatch ? "tap to stop" : "release to listen");
      float ph = 0.5f + 0.5f * sinf(m.nowMs / 180.0f);
      c.shadow(r.x, r.y, r.w, r.h, 16, 9, RED, 70 + (int)(ph * 60));
    } else if (m.rx) {
      top = hex(0x1F6F68);
      bot = hex(0x14504B);
      label = "TALK";
      sub = "channel busy";
    } else {
      top = hex(0x14B8A6);
      bot = TEAL_D;
    }
    button(c, r, top, bot, pp && connected, 16);
    int lw = Canvas::textWidth(label, FONT_TITLE);
    int lx = r.x + (r.w - (lw + 30)) / 2;  // mic icon and label, centred together
    iconMic(c, lx + 8, r.y + (P ? 30 : 22), fg);
    c.text(lx + 30, r.y + (P ? 28 : 20), label, FONT_TITLE, fg);
    c.text(r.x + r.w / 2, r.y + (P ? 72 : 62), sub, FONT_SMALL, connected ? mix(fg, hex(0x000000), 40) : FAINT, Align::Center);
  }
  // ---- mute
  {
    Rect r = MainLayout::mute(P);
    bool pm = isPressed(m, Act::Mute);
    if (m.muted) button(c, r, AMBER, AMBER_D, pm);
    else button(c, r, hex(0x2A3647), hex(0x202B38), pm);
    Color mfg = m.muted ? hex(0x1A1000) : TEXT;
    iconMic(c, r.x + r.w / 2, r.y + 8, mfg);
    if (m.muted) c.line(r.x + r.w / 2 - 10.0f, r.y + 8.0f, r.x + r.w / 2 + 10.0f, r.y + 30.0f, 2.4f, mfg);
    c.text(r.x + r.w / 2, r.y + 36, m.muted ? "Mic off" : "Mute", FONT_SMALL, mfg, Align::Center);
  }
  // ---- connect / disconnect
  {
    Rect r = MainLayout::connect(P);
    bool pc = isPressed(m, Act::Connect);
    const char *label;
    Color top, bot, fg = TEXT;
    if (connected) {
      label = "Disconnect";
      top = RED;
      bot = RED_D;
    } else if (busy) {
      label = "Cancel";
      top = AMBER;
      bot = AMBER_D;
      fg = hex(0x1A1000);
    } else if (m.typed[0] || m.lastNode[0]) {
      label = m.typed[0] ? "Connect" : "Redial";
      top = GREEN;
      bot = GREEN_D;
    } else {
      label = "Connect";
      top = hex(0x1E2833);
      bot = hex(0x18212B);
      fg = FAINT;
    }
    button(c, r, top, bot, pc);
    const Font &lf = Canvas::textWidth(label, FONT_BODYB) <= r.w - 8 ? FONT_BODYB : FONT_SMALL;
    c.text(r.x + r.w / 2, r.y + r.h / 2 - (&lf == &FONT_BODYB ? 10 : 8), label, lf, fg, Align::Center);
  }
}

void Ui::renderFavorites(Canvas &c, const Model &m)
{
  Rect pn = FavLayout::panel(), cl = FavLayout::close(), ls = FavLayout::list();
  c.fillRoundRect(pn.x, pn.y, pn.w, pn.h, 14, CARD);
  c.strokeRoundRect(pn.x, pn.y, pn.w, pn.h, 14, 1.0f, EDGE);
  c.text(pn.x + 16, pn.y + 9, "Favorites", FONT_BODYB, TEXT);
  c.text(pn.x + 112, pn.y + 12, m.favCount ? "tap one to select it" : "empty", FONT_SMALL, FAINT);
  bool cp = isPressed(m, Act::FavClose);
  c.fillRoundRect(cl.x, cl.y, cl.w, cl.h, 9, cp ? EDGE : CARD2);
  float cx = cl.x + cl.w / 2.0f, cy = cl.y + cl.h / 2.0f;
  c.line(cx - 5, cy - 5, cx + 5, cy + 5, 2.0f, TEXT);
  c.line(cx + 5, cy - 5, cx - 5, cy + 5, 2.0f, TEXT);
  c.hline(pn.x + 12, ls.y - 2, pn.w - 24, EDGE);

  const int rh = FavLayout::rowH();
  const int right = ls.x + ls.w - 18;  // text stops here (the scroll bar is to the right of it)
  c.setClip(ls.x, ls.y, ls.w, ls.h);
  for (int i = 0; i < m.favCount && i < FAV_MAX; i++) {
    const FavRow &r = m.fav[i];
    int y = ls.y + i * rh - m.favScroll;
    if (y + rh <= ls.y || y >= ls.y + ls.h) continue;
    bool pr = m.pressed.act == Act::FavPick && m.pressed.arg == i;
    if (pr) c.fillRoundRect(ls.x + 6, y + 2, ls.w - 12, rh - 4, 9, EDGE);
    else if (i) c.hline(ls.x + 16, y, ls.w - 32, EDGE, 120);
    if (r.keep) c.fillCircle(ls.x + 18.0f, y + 15.0f, 4.0f, TEAL);
    const int tx = ls.x + 30;
    char fit[96];
    // line 1: node, callsign, server name, and where it is at the right
    c.text(tx, y + 4, r.node, FONT_BODYB, TEXT);
    ellipsize(fit, sizeof(fit), r.label, FONT_BODYB, 150);
    c.text(tx + 96, y + 4, fit, FONT_BODYB, TEAL);
    int locW = 0;
    if (r.loc[0]) {
      ellipsize(fit, sizeof(fit), r.loc, FONT_SMALL, 170);
      locW = Canvas::textWidth(fit, FONT_SMALL);
      c.text(right, y + 7, fit, FONT_SMALL, FAINT, Align::Right);
    }
    int sx = tx + 262;
    ellipsize(fit, sizeof(fit), r.server, FONT_BODY, right - locW - (locW ? 12 : 0) - sx);
    c.text(sx, y + 4, fit, FONT_BODY, DIM);
    // line 2: what the node is for
    ellipsize(fit, sizeof(fit), r.desc, FONT_SMALL, right - tx);
    c.text(tx, y + 24, fit, FONT_SMALL, DIM);
  }
  c.resetClip();
  int total = m.favCount * rh;
  if (total > ls.h) {  // scroll bar
    int bh = ls.h * ls.h / total < 18 ? 18 : ls.h * ls.h / total;
    int ms = FavLayout::maxScroll(m.favCount);
    int by = ls.y + (ms ? (ls.h - bh) * m.favScroll / ms : 0);
    c.fillRoundRect(pn.x + pn.w - 9, by, 3, bh, 1, FAINT);
  }
}

void Ui::renderMacChooser(Canvas &c, const Model &m)
{
  Rect pn = MacLayout::panel(), cl = MacLayout::close(), ls = MacLayout::list();
  c.fillRoundRect(pn.x, pn.y, pn.w, pn.h, 14, CARD);
  c.strokeRoundRect(pn.x, pn.y, pn.w, pn.h, 14, 1.0f, EDGE);
  c.text(pn.x + 16, pn.y + 9, "Macros", FONT_BODYB, TEXT);
  c.text(pn.x + 92, pn.y + 12, m.macKeep ? "select one, then Execute: the list stays open" : "select one, then Execute", FONT_SMALL, FAINT);
  {
    Rect ex = MacLayout::exec();
    const bool can = m.macSel >= 0 && m.macSel < m.macCount;
    c.fillRoundRect(ex.x, ex.y, ex.w, ex.h, 9, can ? (isPressed(m, Act::MacExec) ? EDGE : TEAL_D) : CARD2);
    c.text(ex.x + ex.w / 2, ex.y + 4, "Execute", FONT_BODYB, can ? TEXT : FAINT, Align::Center);
  }
  c.fillRoundRect(cl.x, cl.y, cl.w, cl.h, 9, isPressed(m, Act::MacClose) ? EDGE : CARD2);
  float cx = cl.x + cl.w / 2.0f, cy = cl.y + cl.h / 2.0f;
  c.line(cx - 5, cy - 5, cx + 5, cy + 5, 2.0f, TEXT);
  c.line(cx + 5, cy - 5, cx - 5, cy + 5, 2.0f, TEXT);
  c.hline(pn.x + 12, ls.y - 2, pn.w - 24, EDGE);

  const int rh = MacLayout::rowH();
  const int right = ls.x + ls.w - 22;
  c.setClip(ls.x, ls.y, ls.w, ls.h);
  for (int i = 0; i < m.macCount && i < MAC_MAX; i++) {
    const MacRow &r = m.mac[i];
    int y = ls.y + i * rh - m.macScroll;
    if (y + rh <= ls.y || y >= ls.y + ls.h) continue;
    if (m.pressed.act == Act::MacPick && m.pressed.arg == i) c.fillRoundRect(ls.x + 6, y + 2, ls.w - 12, rh - 4, 9, EDGE);
    else if (i == m.macSel) c.fillRoundRect(ls.x + 6, y + 2, ls.w - 12, rh - 4, 9, TEAL_D);
    else if (i) c.hline(ls.x + 16, y, ls.w - 32, EDGE, 120);
    char fit[48];
    int dw = Canvas::textWidth(r.digits, FONT_BODY);
    c.text(right, y + 9, r.digits, FONT_BODY, TEAL, Align::Right);
    ellipsize(fit, sizeof(fit), r.desc[0] ? r.desc : r.digits, FONT_BODYB, right - dw - 24 - (ls.x + 20));
    c.text(ls.x + 20, y + 8, fit, FONT_BODYB, TEXT);
  }
  c.resetClip();
  int total = m.macCount * rh;
  if (total > ls.h) {
    int bh = ls.h * ls.h / total < 18 ? 18 : ls.h * ls.h / total;
    int ms = MacLayout::maxScroll(m.macCount);
    int by = ls.y + (ms ? (ls.h - bh) * m.macScroll / ms : 0);
    c.fillRoundRect(pn.x + pn.w - 9, by, 3, bh, 1, FAINT);
  }
}

void Ui::renderMacTab(Canvas &c, const Model &m)
{
  const bool P = m.portrait;
  Rect v = macView(P);
  {  // Execute sends the selected macro (only while linked); Edit opens it
    const bool sel = m.macSel >= 0 && m.macSel < m.macCount;
    Rect ex = macExec(P), ed = macEditBtn(P);
    const bool can = sel && m.link == Link::Connected;
    c.fillRoundRect(ex.x, ex.y, ex.w, ex.h, 12, can ? (isPressed(m, Act::MacExec) ? EDGE : TEAL_D) : CARD2);
    c.text(ex.x + ex.w / 2, ex.y + 9, "Execute", FONT_BODYB, can ? TEXT : FAINT, Align::Center);
    if (!P) {  // macros are edited in landscape only
      c.fillRoundRect(ed.x, ed.y, ed.w, ed.h, 12, isPressed(m, Act::MacEditSel) ? EDGE : CARD2);
      c.text(ed.x + ed.w / 2, ed.y + 9, "Edit", FONT_BODYB, sel ? TEXT : FAINT, Align::Center);
    }
  }
  c.setClip(v.x, v.y, v.w, v.h);
  for (int i = 0; i < macRows(m); i++) {
    Rect r = macRow(P, i, m.macTabScroll);
    if (r.y + r.h <= v.y || r.y >= v.y + v.h) continue;
    bool pr = isPressed(m, Act::MacOpen, i);
    if (i >= m.macCount) {  // the Add row
      c.strokeRoundRect(r.x, r.y, r.w, r.h, 10, 1.0f, pr ? TEAL : EDGE);
      c.text(r.x + r.w / 2, r.y + (P ? 16 : 7), (P || m.macCount) ? "+ Add macro" : "+ Add a macro: DTMF digits sent while linked",
             FONT_BODY, TEAL, Align::Center);
      continue;
    }
    const MacRow &e = m.mac[i];
    c.fillRoundRect(r.x, r.y, r.w, r.h, 10, pr ? EDGE : (i == m.macSel ? TEAL_D : CARD2));
    char fit[48];
    if (P) {
      ellipsize(fit, sizeof(fit), e.desc[0] ? e.desc : e.digits, FONT_BODYB, r.w - 20);
      c.text(r.x + 10, r.y + 4, fit, FONT_BODYB, TEXT);
      ellipsize(fit, sizeof(fit), e.digits, FONT_SMALL, r.w - 20);
      c.text(r.x + 10, r.y + 30, fit, FONT_SMALL, TEAL);
    } else {
      int dw = Canvas::textWidth(e.digits, FONT_BODY);
      c.text(r.x + r.w - 12, r.y + 7, e.digits, FONT_BODY, TEAL, Align::Right);
      ellipsize(fit, sizeof(fit), e.desc[0] ? e.desc : e.digits, FONT_BODYB, r.w - dw - 48);
      c.text(r.x + 12, r.y + 6, fit, FONT_BODYB, TEXT);
    }
  }
  c.resetClip();
  int ms = Ui::macTabMaxScroll(m);
  if (ms > 0) {  // a thin marker at the right edge
    int th = v.h * v.h / (v.h + ms), ty = v.y + (v.h - th) * m.macTabScroll / ms;
    c.fillRoundRect(v.x + v.w - 4, ty, 3, th, 1, EDGE);
  }
}

void Ui::renderMacEdit(Canvas &c, const Model &m)
{
  const MacRow &e = m.mac[m.macEdit];
  Rect dn = mdDone(), dl = mdDelete();
  c.fillRoundRect(dn.x, dn.y, dn.w, dn.h, 12, isPressed(m, Act::MacDone) ? EDGE : CARD2);
  iconChevron(c, dn.x + 14, dn.y + dn.h / 2, TEXT);
  c.text(dn.x + 34, dn.y + 9, "Done", FONT_BODYB, TEXT);
  c.fillRoundRect(dl.x, dl.y, dl.w, dl.h, 12, isPressed(m, Act::MacDelete) ? EDGE : CARD2);
  c.text(dl.x + dl.w / 2, dl.y + 9, "Delete", FONT_BODY, RED, Align::Center);
  char t[24];
  snprintf(t, sizeof(t), "%d of %d", m.macEdit + 1, m.macCount);
  c.text(204, 17, t, FONT_SMALL, DIM);

  const char *labels[2] = { "Description", "DTMF digits: 0-9 * # A-D" };
  const char *texts[2] = { e.desc, e.digits };
  for (int f = 0; f < 2; f++) {
    Rect r = mdField(f);
    bool on = m.macField == f;
    c.text(r.x + 2, r.y - 20, labels[f], FONT_SMALL, on ? TEXT : DIM);
    snprintf(t, sizeof(t), "%d/20", (int)strlen(texts[f]));
    c.text(r.x + r.w - 2, r.y - 20, t, FONT_SMALL, FAINT, Align::Right);
    c.fillRoundRect(r.x, r.y, r.w, r.h, 8, CARD);
    c.strokeRoundRect(r.x, r.y, r.w, r.h, 8, on ? 1.6f : 1.0f, on ? TEAL : EDGE);
    const Font &tf = Canvas::textWidth(texts[f], FONT_BODY) <= r.w - 24 ? FONT_BODY : FONT_SMALL;
    char fit[24];
    ellipsize(fit, sizeof(fit), texts[f], tf, r.w - 24);
    int w = c.text(r.x + 10, r.y + (&tf == &FONT_BODY ? 4 : 7), fit, tf, f ? TEAL : TEXT);
    if (on && (m.nowMs / 500) % 2 == 0) c.fillRect(r.x + 12 + w, r.y + 6, 2, r.h - 12, TEAL);
  }

  for (int i = 0; i < KB_KEYS; i++) {
    char ch = kbChar(i);
    Rect r = kbRect(i);
    bool usable = m.macField == 0 || kbForDigits(ch);
    bool pr = usable && isPressed(m, Act::MacKey, ch);
    bool shiftOn = ch == KB_SHIFT && m.macShift;
    c.fillRoundRect(r.x, r.y, r.w, r.h, 7, pr ? EDGE : (shiftOn ? TEAL_D : CARD2));
    Color fg = usable ? TEXT : FAINT;
    char lab[8] = { ch, 0 };
    const Font *f = &FONT_BODY;
    if (ch == KB_BS) { snprintf(lab, sizeof(lab), "Del"); f = &FONT_SMALL; }
    else if (ch == KB_SHIFT) { snprintf(lab, sizeof(lab), "Aa"); f = &FONT_SMALL; }
    else if (ch == ' ') { snprintf(lab, sizeof(lab), "space"); f = &FONT_SMALL; fg = usable ? DIM : FAINT; }
    else if (ch >= 'a' && ch <= 'z' && (m.macShift || m.macField == 1)) lab[0] = (char)(ch - 32);
    c.text(r.x + r.w / 2, r.y + (f == &FONT_BODY ? r.h / 2 - 10 : r.h / 2 - 8), lab, *f, fg, Align::Center);
  }
}

void Ui::renderSettings(Canvas &c, const Model &m)
{
  const bool P = m.portrait;
  Rect bk = sBack(P);
  c.fillRoundRect(bk.x, bk.y, bk.w, bk.h, 12, isPressed(m, Act::Back) ? EDGE : CARD2);
  iconChevron(c, bk.x + 14, bk.y + bk.h / 2, TEXT);
  c.text(bk.x + 34, bk.y + 9, "Back", FONT_BODYB, TEXT);
  if (P) c.text(86, 49 + portDy(m), "Settings", FONT_TITLE, TEXT, Align::Center);
  else c.text(116, 12, "Settings", FONT_TITLE, TEXT);

  // tabs
  if (!P) c.setClip(0, kRailTop - 2, 110, kRailH + 2);  // the rail scrolls: nothing may spill onto the title or the screen edge
  for (int i = 0; i < TAB_COUNT; i++) {
    if (P && i == TAB_TEST) continue;
    Rect t = sTab(P, i, P ? 0 : m.tabScroll, portDy(m));
    bool sel = m.tab == i;
    c.fillRoundRect(t.x, t.y, t.w, t.h, P ? 10 : 8, sel ? TEAL_D : (isPressed(m, Act::Tab) && m.pressed.arg == i ? EDGE : CARD2));
    if (P) c.text(t.x + t.w / 2, t.y + 3, kTabNamesP[i], FONT_SMALL, sel ? TEXT : DIM, Align::Center);
    else c.text(t.x + 12, t.y + 3, kTabNames[i], FONT_SMALL, sel ? TEXT : DIM);
  }
  if (!P) {
    c.resetClip();
    int ms = Ui::tabMaxScroll();
    if (ms > 0) {  // a thin marker at the rail's edge: where in the list we are
      int th = kRailH * kRailH / (kRailH + ms), ty = kRailTop + (kRailH - th) * m.tabScroll / ms;
      c.fillRoundRect(107, ty, 3, th, 1, EDGE);
    }
  }
  Rect cd = sCard(P, portDy(m));
  c.fillRoundRect(cd.x, cd.y, cd.w, cd.h, 14, CARD);

  switch (m.tab) {
    case TAB_LEVELS: {  // Levels
      static const char *names[3] = { "Speaker", "Microphone", "Brightness" };
      const int vals[3] = { m.volume, m.micGain, m.brightness };
      const Act acts[3] = { Act::Volume, Act::MicGain, Act::Brightness };
      for (int i = 0; i < 3; i++) {
        Rect r = sSliderRow(P, i);
        c.text(r.x + (P ? 12 : 4), r.y + (P ? 8 : 7), names[i], FONT_BODY, TEXT);
        slider(c, sTrackX(P), sTrackY(P, r), sTrackW(P), i == 1 ? micBar(vals[i]) : vals[i], i == 2 ? BLUE : TEAL, isPressed(m, acts[i]));
        char v[8];
        snprintf(v, sizeof(v), "%d", vals[i]);
        c.text(r.x + r.w - (P ? 12 : 6), r.y + 8, v, FONT_BODYB, DIM, Align::Right);
      }
      break;
    }
    case TAB_MIC: {  // Mic: which microphone(s) go to the transmitter
      const int mode = m.micMode < 4 ? m.micMode : 2;
      if (P) {
        for (int i = 0; i < 4; i++) {
          Rect o = micOpt(true, i);
          bool on = mode == i, pr = isPressed(m, Act::MicMode) && m.pressed.arg == i;
          c.fillRoundRect(o.x, o.y, o.w, o.h, 12, on ? TEAL_D : (pr ? EDGE : CARD2));
          c.text(o.x + o.w / 2, o.y + 8, kMicOpt[i], FONT_BODY, on ? TEXT : DIM, Align::Center);
        }
      } else {
        c.text(124, 64, "Mic mode", FONT_BODY, TEXT);
        c.fillRoundRect(226, 58, 400, 28, 14, EDGE);
        for (int i = 0; i < 4; i++) {
          Rect o = micOpt(false, i);
          bool pr = isPressed(m, Act::MicMode) && m.pressed.arg == i;
          if (mode == i) c.fillRoundRect(o.x + 2, o.y + 2, o.w - 4, o.h - 4, 12, TEAL_D);
          else if (pr) c.fillRoundRect(o.x + 2, o.y + 2, o.w - 4, o.h - 4, 12, CARD2);
          c.text(o.x + o.w / 2, o.y + 6, kMicOpt[i], FONT_SMALL, mode == i ? TEXT : DIM, Align::Center);
        }
      }
      Rect r = micTrimRow(P);
      c.text(r.x + (P ? 12 : 4), r.y + (P ? 8 : 7), P ? "Trim" : "Bottom trim", FONT_BODY, TEXT);
      slider(c, sTrackX(P), sTrackY(P, r), sTrackW(P), m.micTrim, TEAL, isPressed(m, Act::MicTrim));
      char v[16];
      snprintf(v, sizeof(v), "%+.1f dB", micTrimDb(m.micTrim));
      c.text(r.x + r.w - (P ? 12 : 6), r.y + 8, v, FONT_BODYB, DIM, Align::Right);
      if (P) {
        static const char *const l1[4] = { "Top microphone", "Bottom microphone", "Top + bottom,", "Bottom inverted" };
        static const char *const l2[4] = { "only", "only", "averaged", "180\xC2\xB0, then summed" };
        c.text(cd.x + 12, cd.y + 236, l1[mode], FONT_SMALL, FAINT);
        c.text(cd.x + 12, cd.y + 252, l2[mode], FONT_SMALL, FAINT);
      } else {
        c.text(124, 132, kMicDesc[mode], FONT_SMALL, FAINT);
      }
      break;
    }
    case TAB_TOGGLES: {  // Toggles
      Rect md = sMode(P);
      c.text(md.x + (P ? 12 : 8), md.y + 8, "Talk button", FONT_BODY, TEXT);
      int sx = P ? md.x + 22 : md.x + md.w - 124, sy = P ? md.y + 34 : md.y + 3;  // segmented: Hold | Latch
      c.fillRoundRect(sx, sy, 112, 28, 14, EDGE);
      int on = m.pttLatch ? 1 : 0;
      c.fillRoundRect(sx + 2 + on * 54, sy + 2, 54, 24, 12, TEAL_D);
      c.text(sx + 29, sy + 6, "Hold", FONT_SMALL, on ? DIM : TEXT, Align::Center);
      c.text(sx + 83, sy + 6, "Latch", FONT_SMALL, on ? TEXT : DIM, Align::Center);
      Rect bp = sBeeps(P);
      c.text(bp.x + (P ? 12 : 8), bp.y + 8, "Key beeps", FONT_BODY, TEXT);
      sw(c, bp.x + bp.w - (P ? 56 : 56), bp.y + 5, m.keyBeeps);
      Rect pl = sPttLock(P);
      c.text(pl.x + (P ? 12 : 8), pl.y + 8, P ? "Lock on talk" : "Lock Screen during PTT", FONT_BODY, TEXT);
      sw(c, pl.x + pl.w - 56, pl.y + 5, m.pttLock);
      Rect ar = sAutoRc(P);
      c.text(ar.x + (P ? 12 : 8), ar.y + 8, P ? "Reconnect" : "Auto Reconnect", FONT_BODY, TEXT);
      sw(c, ar.x + ar.w - 56, ar.y + 5, m.autoReconnect);
      Rect sv = sSaver(P);
      c.text(sv.x + (P ? 12 : 8), sv.y + 8, "Screen Saver", FONT_BODY, TEXT);
      {
        int sx = sSaverX(P), sy = sSaverY(P), on = 0;
        static const char *const lab[4] = { "Off", "5", "15", "30" };
        for (int i = 0; i < 4; i++)
          if (kSaverMins[i] == m.saverMin) on = i;
        c.fillRoundRect(sx, sy, 132, 28, 14, EDGE);
        c.fillRoundRect(sx + 2 + on * 32, sy + 2, 32, 24, 12, TEAL_D);
        for (int i = 0; i < 4; i++) c.text(sx + 18 + i * 32, sy + 6, lab[i], FONT_SMALL, i == on ? TEXT : DIM, Align::Center);
      }
      Rect mk = sMacKeep(P);
      if (P) c.text(mk.x + 12, mk.y + 10, "Keep macros", FONT_SMALL, TEXT);
      else c.text(mk.x + 8, mk.y + 8, "Macro list stays open", FONT_BODY, TEXT);
      sw(c, mk.x + mk.w - 56, mk.y + 5, m.macKeep);
      break;
    }
    case TAB_NETWORK:    // Network: the Wi-Fi network and address, and the Wi-Fi setup button
    case TAB_SYSTEM: {   // System: host name, build, and the Restart button
      const bool sys = m.tab == TAB_SYSTEM;
      const char *labels[2] = { sys ? "Host name" : "Wi-Fi network", sys ? "Build" : "IP address" };
      char vals[2][40];
      if (sys) {
        snprintf(vals[0], sizeof(vals[0]), "%s", m.host[0] ? m.host : "espwavestar.local");
        snprintf(vals[1], sizeof(vals[1]), "v%s", m.buildNum[0] ? m.buildNum : m.version);
      } else {
        snprintf(vals[0], sizeof(vals[0]), "%s", m.ssid[0] ? m.ssid : "not connected");
        snprintf(vals[1], sizeof(vals[1]), "%s", m.ip[0] ? m.ip : "-");
      }
      char built[56];  // the git string and the compile date, small, beside (landscape) or under (portrait) the build number
      snprintf(built, sizeof(built), "%s  %s", m.version, m.built);
      for (int i = 0; i < 2; i++) {
        char fit[40];
        if (P) {
          c.text(cd.x + 12, cd.y + 12 + i * 50, labels[i], FONT_SMALL, DIM);
          const Font &vf = Canvas::textWidth(vals[i], FONT_BODY) <= cd.w - 24 ? FONT_BODY : FONT_SMALL;  // a long host name shrinks
          ellipsize(fit, sizeof(fit), vals[i], vf, cd.w - 24);
          c.text(cd.x + 12, cd.y + (&vf == &FONT_BODY ? 30 : 32) + i * 50, fit, vf, TEAL);
          if (sys && i == 1) {
            c.text(cd.x + 12, cd.y + 54 + i * 50, m.version, FONT_SMALL, DIM);
            c.text(cd.x + 12, cd.y + 70 + i * 50, m.built, FONT_SMALL, DIM);
          }
        } else {
          c.text(cd.x + 14, cd.y + 12 + i * 25, labels[i], FONT_SMALL, DIM);
          ellipsize(fit, sizeof(fit), vals[i], FONT_BODY, cd.w - 160);
          c.text(cd.x + 140, cd.y + 8 + i * 25, fit, FONT_BODY, TEAL);
          if (sys && i == 1) c.text(cd.x + 140 + Canvas::textWidth(fit, FONT_BODY) + 12, cd.y + 12 + i * 25, built, FONT_SMALL, DIM);
        }
      }
      if (sys) {
        Rect rs = sRestart(P);
        c.fillRoundRect(rs.x, rs.y, rs.w, rs.h, 12, m.restarting ? TEAL_D : (isPressed(m, Act::Restart) ? EDGE : CARD2));
        c.text(rs.x + rs.w / 2, rs.y + 8, m.restarting ? "Restarting\u2026" : "Restart", FONT_BODY, m.restarting ? TEXT : DIM, Align::Center);
      } else {
        Rect wf = sWifi(P);  // the portal takes a moment to start: say so (teal) instead of looking dead
        c.fillRoundRect(wf.x, wf.y, wf.w, wf.h, 12, m.wifiOpening ? TEAL_D : (isPressed(m, Act::WifiSetup) ? EDGE : CARD2));
        c.text(wf.x + wf.w / 2, wf.y + 8, m.wifiOpening ? "Opening\u2026" : "Wi-Fi setup", FONT_BODY, m.wifiOpening ? TEXT : DIM, Align::Center);
      }
      break;
    }
    case TAB_UPDATE: {  // Update: installed version, the selected release (step through the last few), and the two buttons
      char inst[24], sel[40], note[56] = "";
      snprintf(inst, sizeof(inst), "v%s", m.buildNum[0] ? m.buildNum : m.version);
      const bool have = m.updState == 2 && m.updCount > 0;
      const int rl = have ? m.updRel[m.updSel] : 0;
      if (m.updState == 1) snprintf(sel, sizeof(sel), "Checking\u2026");
      else if (have) snprintf(sel, sizeof(sel), "%s", m.updTags[m.updSel]);
      else if (m.updState == 2) snprintf(sel, sizeof(sel), "no release for this board");
      else if (m.updState == 3) snprintf(sel, sizeof(sel), "check failed");
      else snprintf(sel, sizeof(sel), "tap Check");
      if (m.updMsg[0] && m.updState != 1) snprintf(note, sizeof(note), "%s", m.updMsg);  // why a check or an install failed
      else if (have) snprintf(note, sizeof(note), "%s", rl > 0 ? (m.updSel == 0 ? "newest" : "newer") : (rl == 0 ? "installed" : "older: rolls back"));
      uint16_t vc = have ? (rl > 0 ? TEAL : (rl < 0 ? AMBER : TEXT)) : DIM;
      char fit[64];
      Rect od = sUpdOlder(P), nw = sUpdNewer(P);
      if (P) {
        c.text(cd.x + 12, cd.y + 12, "Installed", FONT_SMALL, DIM);
        c.text(cd.x + 12, cd.y + 30, inst, FONT_BODY, TEAL);
        c.text(cd.x + 12, cd.y + 62, "Release", FONT_SMALL, DIM);
        ellipsize(fit, sizeof(fit), sel, FONT_BODY, cd.w - 24);
        c.text(cd.x + 12, cd.y + 80, fit, FONT_BODY, vc);
        ellipsize(fit, sizeof(fit), note, FONT_SMALL, cd.w - 24);
        c.text(cd.x + 12, cd.y + 104, fit, FONT_SMALL, m.updMsg[0] ? RED : DIM);
      } else {
        c.text(cd.x + 14, cd.y + 12, "Installed", FONT_SMALL, DIM);
        c.text(cd.x + 140, cd.y + 8, inst, FONT_BODY, TEAL);
        c.text(cd.x + 14, cd.y + 40, "Release", FONT_SMALL, DIM);
        int w = c.text(cd.x + 140, cd.y + 36, sel, FONT_BODY, vc);
        ellipsize(fit, sizeof(fit), note, FONT_SMALL, od.x - (cd.x + 140 + w + 10) - 6);
        c.text(cd.x + 140 + w + 10, cd.y + 40, fit, FONT_SMALL, m.updMsg[0] ? RED : DIM);
      }
      if (have && m.updCount > 1) {  // steppers: < towards older, > towards newer
        bool canOld = m.updSel + 1 < m.updCount, canNew = m.updSel > 0;
        c.fillRoundRect(od.x, od.y, od.w, od.h, 10, canOld ? (isPressed(m, Act::UpdOlder) ? EDGE : CARD2) : CARD);
        c.text(od.x + od.w / 2, od.y + 4, "<", FONT_BODYB, canOld ? TEXT : FAINT, Align::Center);
        c.fillRoundRect(nw.x, nw.y, nw.w, nw.h, 10, canNew ? (isPressed(m, Act::UpdNewer) ? EDGE : CARD2) : CARD);
        c.text(nw.x + nw.w / 2, nw.y + 4, ">", FONT_BODYB, canNew ? TEXT : FAINT, Align::Center);
      }
      {  // channel: Stable | Pre-Release (the second also offers GitHub pre-releases)
        Rect ch = sUpdChannel(P);
        c.fillRoundRect(ch.x, ch.y, ch.w, ch.h, 15, EDGE);
        int on = m.updPre ? 1 : 0;
        const int lw = 52, rw = ch.w - 4 - lw;  // Stable is the short segment
        c.fillRoundRect(on ? ch.x + 2 + lw : ch.x + 2, ch.y + 2, on ? rw : lw, ch.h - 4, 13, on ? AMBER_D : TEAL_D);
        c.text(ch.x + 2 + lw / 2, ch.y + 7, "Stable", FONT_SMALL, on ? DIM : TEXT, Align::Center);
        c.text(ch.x + 2 + lw + rw / 2, ch.y + 7, "Pre-Release", FONT_SMALL, on ? TEXT : DIM, Align::Center);
      }
      Rect ck = sUpdCheck(P), in = sUpdInstall(P);
      bool canInstall = have && rl != 0;
      c.fillRoundRect(ck.x, ck.y, ck.w, ck.h, 12, m.updState == 1 ? TEAL_D : (isPressed(m, Act::UpdCheck) ? EDGE : CARD2));
      c.text(ck.x + ck.w / 2, ck.y + (P ? 9 : 7), "Check for updates", P ? FONT_SMALL : FONT_BODY, TEXT, Align::Center);
      c.fillRoundRect(in.x, in.y, in.w, in.h, 12, canInstall ? (isPressed(m, Act::UpdInstall) ? (rl < 0 ? AMBER : TEAL) : (rl < 0 ? AMBER_D : TEAL_D)) : CARD2);
      char lab[48];
      snprintf(lab, sizeof(lab), canInstall ? (rl < 0 ? "Roll back to %s" : "Install %s") : "Install", have ? m.updTags[m.updSel] : "");
      c.text(in.x + in.w / 2, in.y + (P ? 9 : 7), lab, P ? FONT_SMALL : FONT_BODY, canInstall ? TEXT : FAINT, Align::Center);
      break;
    }
    case TAB_AUDIO: {  // TX Equalizer
      if (P) c.text(cd.x + cd.w / 2, cd.y + 8, "TX equalizer", FONT_SMALL, DIM, Align::Center);
      else {
        c.text(548, 62, "TX equalizer", FONT_SMALL, TEXT);
        c.text(548, 82, "+/-12 dB", FONT_SMALL, FAINT);
      }
      for (int i = 0; i < 5; i++) {
        int cx = eqCx(P, i), top = eqTop(P), h = eqH(P);
        int v = m.eq[i];
        bool act = isPressed(m, (Act)((int)Act::Eq1 + i));
        c.fillRoundRect(cx - 3, top, 6, h, 3, EDGE);
        c.fillRect(cx - 7, top + h / 2, 14, 1, FAINT);  // the flat mark
        int ky = top + h * (100 - v) / 100, my = top + h / 2;
        c.fillRoundRect(cx - 3, ky < my ? ky : my, 6, (ky < my ? my - ky : ky - my) + 1, 2, TEAL);
        c.fillCircle((float)cx, (float)ky, act ? 10.0f : 8.0f, hex(0x000000), 70);
        c.fillCircle((float)cx, (float)ky, act ? 9.0f : 7.0f, TEXT);
        char d[8];
        int db = (int)lroundf((v - 50) * 12.0f / 50.0f);
        if (db == 0) snprintf(d, sizeof(d), "0");
        else snprintf(d, sizeof(d), "%+d", db);
        c.text(cx, top - (P ? 22 : 20), d, FONT_SMALL, v == 50 ? DIM : TEXT, Align::Center);
        c.text(cx, top + h + (P ? 10 : 9), kEqFreq[i], FONT_SMALL, DIM, Align::Center);
      }
      Rect fl = sEqFlat(P);
      c.fillRoundRect(fl.x, fl.y, fl.w, fl.h, 12, isPressed(m, Act::EqFlat) ? EDGE : CARD2);
      c.text(fl.x + fl.w / 2, fl.y + 7, "Flat", FONT_BODY, DIM, Align::Center);
      break;
    }
    case TAB_TEST: {  // Test: a steady tone through the transmit path at 0 dBm0, with PTT keyed
      const bool ok = m.link == Link::Connected;
      c.text(124, 60, "Tone", FONT_BODY, TEXT);
      c.text(124, 94, "Level", FONT_BODY, TEXT);
      for (int row = 0; row < 2; row++) {
        const int cnt = row ? TEST_LEVELS : TEST_TONES, sel = row ? m.testLevel : m.testTone;
        Rect t = row ? tLevel() : tTone();
        const int sw_ = t.w / cnt;
        c.fillRoundRect(t.x, t.y, t.w, t.h, 14, EDGE);
        for (int i = 0; i < cnt; i++) {
          Rect o = { t.x + i * sw_, t.y, sw_, t.h };
          bool pr = isPressed(m, row ? Act::TestLevel : Act::TestTone) && m.pressed.arg == i;
          if (sel == i) c.fillRoundRect(o.x + 2, o.y + 2, o.w - 4, o.h - 4, 12, TEAL_D);
          else if (pr) c.fillRoundRect(o.x + 2, o.y + 2, o.w - 4, o.h - 4, 12, CARD2);
          char b[16];
          if (row) snprintf(b, sizeof(b), "%d dBm", (int)TEST_DB[i]);
          else snprintf(b, sizeof(b), "%u", (unsigned)TEST_HZ[i]);
          c.text(o.x + o.w / 2, o.y + 6, b, FONT_SMALL, sel == i ? TEXT : DIM, Align::Center);
        }
      }
      c.text(532, 60, "Hz", FONT_SMALL, DIM);
      Rect k = tKey();
      c.fillRoundRect(k.x, k.y, k.w, k.h, 12, m.testOn ? RED : (!ok ? CARD : (isPressed(m, Act::TestPtt) ? EDGE : CARD2)));
      c.text(k.x + k.w / 2, k.y + 9, m.testOn ? "Release PTT" : "Send tone (PTT)", FONT_BODY, ok || m.testOn ? TEXT : FAINT, Align::Center);
      char s[40];
      if (m.testOn) snprintf(s, sizeof(s), "Keyed: %u s left", (unsigned)m.testLeft);
      else if (!ok) snprintf(s, sizeof(s), "Connect to a node first");
      else snprintf(s, sizeof(s), "Tap to key");
      c.text(394, 124, s, FONT_SMALL, m.testOn ? TEXT : DIM);
      c.text(394, 142, "dBm0: 0 = top of the TX meter. 30 s limit", FONT_SMALL, FAINT);
      break;
    }
    case TAB_MACROS: renderMacTab(c, m); break;
    case TAB_SCHEDULE: renderSchedTab(c, m, cd); break;
    default: renderAbout(c, m, cd); break;
  }
}

// About: a twinkling star, the author and, in Morse, the callsign being keyed
void Ui::renderAbout(Canvas &c, const Model &m, const Rect &cd)
{
  const bool P = m.portrait;
  float tw = 0.5f + 0.5f * sinf(m.nowMs / 260.0f);
  float cx = P ? cd.x + cd.w / 2.0f : cd.x + 62.0f, cy = P ? cd.y + 58.0f : cd.y + 56.0f;
  float a = 20 + 6 * tw, b = 5;
  c.fillTriangle(cx, cy - a, cx - b, cy - b, cx + b, cy - b, TEAL);
  c.fillTriangle(cx, cy + a, cx - b, cy + b, cx + b, cy + b, TEAL);
  c.fillTriangle(cx - a, cy, cx - b, cy - b, cx - b, cy + b, TEAL);
  c.fillTriangle(cx + a, cy, cx + b, cy - b, cx + b, cy + b, TEAL);
  c.fillRect((int)(cx - b), (int)(cy - b), (int)(2 * b), (int)(2 * b), TEAL);

  int tx = P ? cd.x + cd.w / 2 : cd.x + 124;
  Align al = P ? Align::Center : Align::Left;
  int y = cd.y + (P ? 104 : 4);
  c.text(tx, y, "ESPWaveStar", FONT_TITLE, TEXT, al);
  if (P) {
    c.text(tx, y + 40, "A radio with", FONT_BODY, DIM, al);
    c.text(tx, y + 60, "no radio.", FONT_BODY, DIM, al);
    c.text(tx, y + 100, "Warren Merkel", FONT_BODYB, TEXT, al);
    c.text(tx, y + 122, "KD4Z", FONT_TITLE, TEAL, al);
    c.text(tx, y + 168, "kd4z.com", FONT_BODYB, TEAL, al);
    c.text(tx, y + 190, "links, docs", FONT_SMALL, FAINT, al);
    c.text(tx, y + 206, "and updates", FONT_SMALL, FAINT, al);
  } else {
    c.text(tx, y + 30, "A radio with no radio: ham audio over the internet.", FONT_SMALL, DIM, al);
    c.text(tx, y + 50, "Warren Merkel, KD4Z", FONT_BODYB, TEXT, al);
    int w = c.text(tx, y + 70, "kd4z.com", FONT_BODYB, TEAL, al);
    c.text(tx + w + 10, y + 74, "links, docs and updates", FONT_SMALL, FAINT, al);
  }
  // "KD4Z" keyed in Morse; the bright part is the sweep of the key
  static const char *const code[4] = { "-.-", "-..", "....-", "--.." };
  const int dot = P ? 4 : 6, dash = P ? 9 : 18, gap = P ? 3 : 4, lgap = P ? 6 : 12, hgt = 5;
  int total = 0;
  for (int l = 0; l < 4; l++) {
    for (const char *e = code[l]; *e; e++) total += (*e == '-' ? dash : dot) + (e[1] ? gap : 0);
    total += l < 3 ? lgap : 0;
  }
  int x0 = P ? cd.x + (cd.w - total) / 2 : cd.x + 124, yy = P ? cd.y + 372 : cd.y + 103;
  int head = (int)((m.nowMs / 25) % (uint32_t)(total + 60));
  int x = 0;
  for (int l = 0; l < 4; l++) {
    for (const char *e = code[l]; *e; e++) {
      int w = *e == '-' ? dash : dot;
      bool on = x < head;
      bool tip = head >= x && head < x + w;
      c.fillRoundRect(x0 + x, yy, w, hgt, 2, tip ? TEXT : (on ? TEAL : EDGE));
      x += w + (e[1] ? gap : 0);
    }
    x += l < 3 ? lgap : 0;
  }
}

// ---- touch -------------------------------------------------------------------------------------------------------------------

int Ui::macTabMaxScroll(const Model &m)
{
  int over = macRows(m) * macStep(m.portrait) + 8 - macView(m.portrait).h;
  return over > 0 ? over : 0;
}

int Ui::tabMaxScroll() { return TAB_COUNT * kRailStep - kRailH > 0 ? TAB_COUNT * kRailStep - kRailH : 0; }

Hit Ui::hit(const Model &m, int x, int y)
{
  if (m.screen == Screen::Settings && m.schedEdit >= 0) {
    const bool P = m.portrait;
    if (edDone(P).contains(x, y)) return { Act::SchedDone, 0 };
    if (edClear(P).contains(x, y)) return { Act::SchedClear, 0 };
    if (edOn(P).contains(x, y)) return { Act::SchedOn, 0 };
    if (edDn(edHour(P)).contains(x, y)) return { Act::SchedHourDn, 0 };
    if (edUp(edHour(P)).contains(x, y)) return { Act::SchedHourUp, 0 };
    if (edDn(edMin(P)).contains(x, y)) return { Act::SchedMinDn, 0 };
    if (edUp(edMin(P)).contains(x, y)) return { Act::SchedMinUp, 0 };
    if (edAct(P).contains(x, y)) return { Act::SchedAction, x < edAct(P).x + edAct(P).w / 2 ? 0 : 1 };
    if (!m.sched[m.schedEdit].restart) {
      if (edDn(edDur(P)).contains(x, y)) return { Act::SchedDurDn, 0 };
      if (edUp(edDur(P)).contains(x, y)) return { Act::SchedDurUp, 0 };
      for (int i = 0; i < 12; i++)
        if (edKeyChar(P, i) != ' ' && edKey(P, i).contains(x, y)) return { Act::SchedKey, edKeyChar(P, i) };
    }
    return {};
  }
  if (m.screen == Screen::Settings && m.macEdit >= 0) {
    if (mdDone().contains(x, y)) return { Act::MacDone, 0 };
    if (mdDelete().contains(x, y)) return { Act::MacDelete, 0 };
    for (int f = 0; f < 2; f++)
      if (mdField(f).contains(x, y)) return { Act::MacField, f };
    for (int i = 0; i < KB_KEYS; i++) {
      char ch = kbChar(i);
      if (!kbRect(i).contains(x, y)) continue;
      if (m.macField == 1 && !kbForDigits(ch)) return {};
      return { Act::MacKey, ch };
    }
    return {};
  }
  if (m.screen == Screen::Settings) {
    const bool P = m.portrait;
    if (sBack(P).contains(x, y)) return { Act::Back, 0 };
    for (int i = 0; i < TAB_COUNT; i++) {
      if (P && i == TAB_TEST) continue;
      if (!P && (y < kRailTop || y >= kRailTop + kRailH)) break;  // outside the rail's window a scrolled tab is not there
      if (sTab(P, i, P ? 0 : m.tabScroll, portDy(m)).contains(x, y)) return { Act::Tab, i };
    }
    if (m.tab == TAB_MACROS && m.macSel >= 0) {
      if (macExec(P).contains(x, y)) return { Act::MacExec, 0 };
      if (!P && macEditBtn(P).contains(x, y)) return { Act::MacEditSel, 0 };
    }
    if (!sCard(P, portDy(m)).contains(x, y)) return {};
    if (m.tab == TAB_LEVELS) {
      for (int i = 0; i < 3; i++) {
        Rect r = sSliderRow(P, i);
        // landscape: the whole row right of the label; portrait: the band around the track under the label
        bool inTrack = P ? (y >= sTrackY(P, r) - 14 && y < sTrackY(P, r) + 14) : x >= sTrackX(P) - 14;
        if (r.contains(x, y) && inTrack) {
          static const Act acts[3] = { Act::Volume, Act::MicGain, Act::Brightness };
          int v = sliderValue(x, sTrackX(P), sTrackW(P));
          return { acts[i], i == 1 ? micFromBar(v) : v };
        }
      }
    } else if (m.tab == TAB_MIC) {
      for (int i = 0; i < 4; i++)
        if (micOpt(P, i).contains(x, y)) return { Act::MicMode, i };
      Rect r = micTrimRow(P);
      bool inTrack = P ? (y >= sTrackY(P, r) - 14 && y < sTrackY(P, r) + 14) : x >= sTrackX(P) - 14;
      if (r.contains(x, y) && inTrack) return { Act::MicTrim, sliderValue(x, sTrackX(P), sTrackW(P)) };
    } else if (m.tab == TAB_TEST && !P) {
      if (tTone().contains(x, y)) return { Act::TestTone, std::min(TEST_TONES - 1, (x - tTone().x) / (tTone().w / TEST_TONES)) };
      if (tLevel().contains(x, y)) return { Act::TestLevel, std::min(TEST_LEVELS - 1, (x - tLevel().x) / (tLevel().w / TEST_LEVELS)) };
      if (tKey().contains(x, y) && (m.testOn || m.link == Link::Connected)) return { Act::TestPtt, 0 };
    } else if (m.tab == TAB_NETWORK) {
      if (sWifi(P).contains(x, y)) return { Act::WifiSetup, 0 };
    } else if (m.tab == TAB_SYSTEM) {
      if (sRestart(P).contains(x, y)) return { Act::Restart, 0 };
    } else if (m.tab == TAB_MACROS) {
      if (macView(P).contains(x, y))
        for (int i = 0; i < macRows(m); i++)
          if (macRow(P, i, m.macTabScroll).contains(x, y)) return { Act::MacOpen, i };
    } else if (m.tab == TAB_TOGGLES) {
      if (sMacKeep(P).contains(x, y)) return { Act::MacKeep, 0 };
      if (sMode(P).contains(x, y)) return { Act::PttMode, 0 };
      if (sBeeps(P).contains(x, y)) return { Act::KeyBeeps, 0 };
      if (sPttLock(P).contains(x, y)) return { Act::PttLock, 0 };
      if (sAutoRc(P).contains(x, y)) return { Act::AutoReconnect, 0 };
      if (sSaver(P).contains(x, y)) {
        int rx = x - sSaverX(P) - 2;
        if (rx >= 0 && rx < 128 && y >= sSaverY(P)) return { Act::Saver, kSaverMins[rx / 32] };
        int cur = 0;
        for (int i = 0; i < 4; i++)
          if (kSaverMins[i] == m.saverMin) cur = i;
        return { Act::Saver, kSaverMins[(cur + 1) % 4] };  // a tap on the label steps to the next choice
      }
    } else if (m.tab == TAB_SCHEDULE) {
      for (int i = 0; i < SCHED_MAX; i++) {
        if (schSwitch(P, i).contains(x, y)) return { Act::SchedToggle, i };
        if (schRow(P, i).contains(x, y)) return { Act::SchedOpen, i };
      }
    } else if (m.tab == TAB_UPDATE) {
      if (sUpdChannel(P).contains(x, y)) return { Act::UpdChannel, x >= sUpdChannel(P).x + 54 ? 1 : 0 };
      if (sUpdCheck(P).contains(x, y)) return { Act::UpdCheck, 0 };
      if (m.updState == 2 && m.updCount > 0 && m.updRel[m.updSel] != 0 && sUpdInstall(P).contains(x, y)) return { Act::UpdInstall, 0 };
      if (m.updState == 2 && m.updCount > 1) {
        if (m.updSel + 1 < m.updCount && sUpdOlder(P).contains(x, y)) return { Act::UpdOlder, 0 };
        if (m.updSel > 0 && sUpdNewer(P).contains(x, y)) return { Act::UpdNewer, 0 };
      }
    } else if (m.tab == TAB_AUDIO) {
      if (sEqFlat(P).contains(x, y)) return { Act::EqFlat, 0 };
      for (int i = 0; i < 5; i++)
        if (eqBand(P, i).contains(x, y)) return { (Act)((int)Act::Eq1 + i), eqValue(P, y) };
    }
    return {};
  }
  if (m.screen == Screen::WifiSetup) return { Act::Back, 0 };  // tap anywhere to leave
  if (m.screen != Screen::Main) return {};
  if (m.locked) {  // locked: only the lock button, and the talk button while transmitting (to stop)
    if (MainLayout::lock(m.portrait).contains(x, y)) return { Act::Lock, 0 };
    if (m.tx && MainLayout::ptt(m.portrait).contains(x, y)) return { Act::Ptt, 0 };
    return {};
  }
  if (m.macOpen && !m.portrait) {  // the chooser covers the screen: it takes every touch
    if (MacLayout::close().contains(x, y)) return { Act::MacClose, 0 };
    if (MacLayout::exec().contains(x, y)) return m.macSel >= 0 && m.macSel < m.macCount ? Hit{ Act::MacExec, 0 } : Hit{};
    Rect ls = MacLayout::list();
    if (ls.contains(x, y)) {
      int row = (y - ls.y + m.macScroll) / MacLayout::rowH();
      return row < m.macCount ? Hit{ Act::MacPick, row } : Hit{};
    }
    if (!MacLayout::panel().contains(x, y)) return { Act::MacClose, 0 };
    return {};
  }
  if (m.favOpen && !m.portrait) {  // the list covers the screen: it takes every touch
    if (FavLayout::close().contains(x, y)) return { Act::FavClose, 0 };
    Rect ls = FavLayout::list();
    if (ls.contains(x, y)) {
      int row = (y - ls.y + m.favScroll) / FavLayout::rowH();
      return row < m.favCount ? Hit{ Act::FavPick, row } : Hit{};
    }
    if (!FavLayout::panel().contains(x, y)) return { Act::FavClose, 0 };
    return {};
  }
  const bool P = m.portrait;
  const char *KEYS = MainLayout::keyChars(P);
  for (int i = 0; i < MainLayout::KEY_COUNT; i++)
    if (MainLayout::key(P, i).contains(x, y)) return { Act::Key, KEYS[i] };
  if (MainLayout::backspace(P).contains(x, y)) return { Act::Backspace, 0 };
  if (MainLayout::ptt(P).contains(x, y)) return { Act::Ptt, 0 };
  if (MainLayout::mute(P).contains(x, y)) return { Act::Mute, 0 };
  if (MainLayout::connect(P).contains(x, y)) return { Act::Connect, 0 };
  if (MainLayout::gear(P).contains(x, y)) return { Act::OpenSettings, 0 };
  if (MainLayout::statusIcons(P).contains(x, y)) return { Act::Status, 0 };
  if (MainLayout::field(P).contains(x, y)) return { Act::Field, 0 };
  if (MainLayout::lock(P).contains(x, y)) return { Act::Lock, 0 };
  return {};
}

Hit Ui::drag(const Model &m, const Hit &start, int x, int y)
{
  const bool P = m.portrait;
  if (m.screen == Screen::Settings) {
    if (start.act >= Act::Eq1 && start.act <= Act::Eq5) return { start.act, eqValue(P, y) };
    if (start.act == Act::MicTrim) return { start.act, sliderValue(x, sTrackX(P), sTrackW(P)) };
    if (start.act == Act::Volume || start.act == Act::MicGain || start.act == Act::Brightness)
      return { start.act, start.act == Act::MicGain ? micFromBar(sliderValue(x, sTrackX(P), sTrackW(P)))
                                                    : sliderValue(x, sTrackX(P), sTrackW(P)) };
  }
  return {};
}

}  // namespace ui
