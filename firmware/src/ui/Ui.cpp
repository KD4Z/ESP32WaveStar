#include "Ui.h"
#pragma GCC diagnostic ignored "-Wformat-truncation"  // text is cut to fit on purpose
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
  return m.pressed.act == a && (a != Act::Key || m.pressed.arg == arg);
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

void iconSpeaker(Canvas &c, int x, int y, Color col, bool muted, bool waves = true)  // 18 x 16
{
  c.fillRoundRect(x, y + 5, 5, 6, 1, col);
  c.fillTriangle((float)x + 4, (float)y + 5, (float)x + 10, (float)y + 0.5f, (float)x + 10, (float)y + 5, col);
  c.fillTriangle((float)x + 4, (float)y + 11, (float)x + 10, (float)y + 15.5f, (float)x + 10, (float)y + 11, col);
  c.fillRect(x + 4, y + 5, 6, 6, col);
  if (muted) {
    c.line(x + 12, y + 5, x + 18, y + 11, 1.8f, col);
    c.line(x + 18, y + 5, x + 12, y + 11, 1.8f, col);
  } else if (waves) {
    arc(c, x + 10, y + 8, 4.5f, -0.9f, 0.9f, 1.6f, col);
    arc(c, x + 10, y + 8, 8.0f, -0.9f, 0.9f, 1.6f, col);
  }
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
Rect sRestart(bool p) { return p ? Rect{ 8, 600, 156, 32 } : Rect{ 548, 8, 84, 36 }; }
Rect sWifi(bool p) { return p ? Rect{ 8, 560, 156, 32 } : Rect{ 436, 8, 104, 36 }; }
// landscape: label, track and value share a row; portrait: the track sits under the label
int sTrackX(bool p) { return p ? 20 : 124; }
int sTrackW(bool p) { return p ? 132 : 192; }
Rect sSliderRow(bool p, int i) { return p ? Rect{ 8, 100 + i * 58, 156, 56 } : Rect{ 16, 56 + i * 36, 340, 34 }; }
int sTrackY(bool p, const Rect &r) { return r.y + (p ? 40 : 17); }
Rect sMode(bool p) { return p ? Rect{ 8, 288, 156, 66 } : Rect{ 404, 54, 228, 30 }; }
Rect sBeeps(bool p) { return p ? Rect{ 8, 358, 156, 34 } : Rect{ 404, 84, 228, 26 }; }
Rect sPttLock(bool p) { return p ? Rect{ 8, 392, 156, 34 } : Rect{ 404, 110, 228, 26 }; }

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
  c.clear(BG);
  if (m.favOpen && !m.portrait && m.screen == Screen::Main) {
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
  iconWifi(c, s.x + 12, s.y + 12, m.wifiBars);
  iconBattery(c, s.x + 40, s.y + 13, m.battPct, m.charging);
  Rect g = MainLayout::gear(P);
  const bool gearDown = isPressed(m, Act::OpenSettings);  // teal while held: the settings open on release
  if (gearDown) c.fillRoundRect(g.x, g.y, g.w, g.h, 10, TEAL_D);
  iconGear(c, g.x + g.w / 2.0f, g.y + g.h / 2.0f, gearDown ? TEXT : DIM, gearDown ? TEAL_D : CARD);

  const int dy = P ? 0 : 6;  // landscape: clear of the lock button under the card
  Color lc = linkColor(m.link);
  bool pulse = busy && ((m.nowMs / 400) & 1);
  c.fillCircle(s.x + 17.0f, s.y + 56.0f - dy, 5.5f, lc, pulse ? 110 : 255);
  c.text(s.x + 30, s.y + 47 - dy, linkText(m.link), FONT_BODYB, lc == DIM ? TEXT : lc);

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

void Ui::renderSettings(Canvas &c, const Model &m)
{
  const bool P = m.portrait;
  Rect bk = sBack(P);
  c.fillRoundRect(bk.x, bk.y, bk.w, bk.h, 12, isPressed(m, Act::Back) ? EDGE : CARD2);
  iconChevron(c, bk.x + 14, bk.y + bk.h / 2, TEXT);
  c.text(bk.x + 34, bk.y + 9, "Back", FONT_BODYB, TEXT);
  if (P) c.text(86, 55, "Settings", FONT_TITLE, TEXT, Align::Center);
  else c.text(116, 12, "Settings", FONT_TITLE, TEXT);
  Rect rs = sRestart(P);
  c.fillRoundRect(rs.x, rs.y, rs.w, rs.h, 12, m.restarting ? TEAL_D : (isPressed(m, Act::Restart) ? EDGE : CARD2));
  c.text(rs.x + rs.w / 2, rs.y + 9, m.restarting ? "Restarting\u2026" : "Restart", FONT_BODY, m.restarting ? TEXT : DIM, Align::Center);
  Rect wf = sWifi(P);
  // the portal takes a moment to start: say so (teal) instead of looking dead
  c.fillRoundRect(wf.x, wf.y, wf.w, wf.h, 12, m.wifiOpening ? TEAL_D : (isPressed(m, Act::WifiSetup) ? EDGE : CARD2));
  c.text(wf.x + wf.w / 2, wf.y + 9, m.wifiOpening ? "Opening\u2026" : "Wi-Fi setup", FONT_BODY, m.wifiOpening ? TEXT : DIM, Align::Center);

  if (P) c.fillRoundRect(8, 92, 156, 188, 14, CARD);
  else c.fillRoundRect(8, 52, 360, 112, 14, CARD);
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

  if (P) c.fillRoundRect(8, 284, 156, 146, 14, CARD);
  else c.fillRoundRect(376, 52, 256, 112, 14, CARD);
  Rect md = sMode(P);
  c.text(md.x + (P ? 12 : 4), md.y + (P ? 8 : 8), "Talk button", FONT_BODY, TEXT);
  {  // segmented: Hold | Latch
    int sx = P ? md.x + 22 : md.x + md.w - 112, sy = P ? md.y + 34 : md.y + 3;
    c.fillRoundRect(sx, sy, 112, 28, 14, EDGE);
    int on = m.pttLatch ? 1 : 0;
    c.fillRoundRect(sx + 2 + on * 54, sy + 2, 54, 24, 12, TEAL_D);
    c.text(sx + 29, sy + 6, "Hold", FONT_SMALL, on ? DIM : TEXT, Align::Center);
    c.text(sx + 83, sy + 6, "Latch", FONT_SMALL, on ? TEXT : DIM, Align::Center);
  }
  Rect bp = sBeeps(P);
  c.text(bp.x + (P ? 12 : 4), bp.y + (P ? 8 : 4), "Key beeps", FONT_BODY, TEXT);
  sw(c, bp.x + bp.w - (P ? 56 : 48), bp.y + (P ? 5 : 1), m.keyBeeps);
  Rect pl = sPttLock(P);
  c.text(pl.x + (P ? 12 : 4), pl.y + (P ? 8 : 4), P ? "Lock on talk" : "Lock when talking", FONT_BODY, TEXT);
  sw(c, pl.x + pl.w - (P ? 56 : 48), pl.y + (P ? 5 : 1), m.pttLock);

  char line[64];
  snprintf(line, sizeof(line), "%s", m.host[0] ? m.host : "espwavestar.local");
  char fit[64];
  ellipsize(fit, sizeof(fit), line, FONT_SMALL, P ? 140 : 232);
  c.text(P ? 16 : 392, P ? 440 : 139, fit, FONT_SMALL, TEAL);
  if (P) {
    snprintf(line, sizeof(line), "%s", m.ip);
    c.text(16, 458, line, FONT_SMALL, TEAL);
    snprintf(line, sizeof(line), "v%s", m.version);
    c.text(16, 476, line, FONT_SMALL, TEAL);
  } else {
    snprintf(line, sizeof(line), "%s%sv%s", m.ip, m.ip[0] ? "  \u00b7  " : "", m.version);
    c.text(392, 150, line, FONT_SMALL, TEAL);
  }
}

// ---- touch -------------------------------------------------------------------------------------------------------------------

Hit Ui::hit(const Model &m, int x, int y)
{
  if (m.screen == Screen::Settings) {
    const bool P = m.portrait;
    if (sBack(P).contains(x, y)) return { Act::Back, 0 };
    if (sRestart(P).contains(x, y)) return { Act::Restart, 0 };
    if (sWifi(P).contains(x, y)) return { Act::WifiSetup, 0 };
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
    if (sMode(P).contains(x, y)) return { Act::PttMode, 0 };
    if (sBeeps(P).contains(x, y)) return { Act::KeyBeeps, 0 };
    if (sPttLock(P).contains(x, y)) return { Act::PttLock, 0 };
    return {};
  }
  if (m.screen == Screen::WifiSetup) return { Act::Back, 0 };  // tap anywhere to leave
  if (m.screen != Screen::Main) return {};
  if (m.locked) {  // locked: only the lock button, and the talk button while transmitting (to stop)
    if (MainLayout::lock(m.portrait).contains(x, y)) return { Act::Lock, 0 };
    if (m.tx && MainLayout::ptt(m.portrait).contains(x, y)) return { Act::Ptt, 0 };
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
  (void)y;
  const bool P = m.portrait;
  if (m.screen == Screen::Settings) {
    if (start.act == Act::Volume || start.act == Act::MicGain || start.act == Act::Brightness)
      return { start.act, start.act == Act::MicGain ? micFromBar(sliderValue(x, sTrackX(P), sTrackW(P)))
                                                    : sliderValue(x, sTrackX(P), sTrackW(P)) };
  }
  return {};
}

}  // namespace ui
