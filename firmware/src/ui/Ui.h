#pragma once
#include "UiModel.h"
#include "../gfx/Canvas.h"

namespace ui {

constexpr int W = 640, H = 172;  // the landscape frame; portrait is H x W

struct Rect {
  int x, y, w, h;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Layout of the main screen, shared by drawing and hit testing. p: portrait (172x640) instead of landscape (640x172).
struct MainLayout {
  static Rect status(bool p) { return p ? Rect{ 8, 8, 156, 134 } : Rect{ 8, 8, 140, 156 }; }
  static Rect statusIcons(bool p) { return { 10, 6, 78, 40 }; }  // Wi-Fi bars and battery, top left of the status card
  static Rect gear(bool p) { return p ? Rect{ 122, 6, 40, 40 } : Rect{ 108, 6, 40, 40 }; }
  // screen lock button. landscape: inside the status card; portrait: a card of its own under the keypad
  static Rect lock(bool p) { return p ? Rect{ 14, 532, 144, 28 } : Rect{ 14, 132, 128, 28 }; }
  static Rect field(bool p) { return p ? Rect{ 8, 150, 156, 38 } : Rect{ 156, 8, 333, 38 }; }
  static Rect backspace(bool p) { return p ? Rect{ 118, 152, 42, 34 } : Rect{ 445, 10, 42, 34 }; }
  static constexpr int KEY_COUNT = 16;
  // landscape: two rows of eight; portrait: the classic 4x4 DTMF pad. A-D are DTMF only
  static const char *keyChars(bool p) { return p ? "123A456B789C*0#D" : "123456AB7890*#CD"; }
  static Rect key(bool p, int i)  // 0..15
  {
    if (p) return { 8 + (i % 4) * 40, 196 + (i / 4) * 56, 36, 52 };
    return { 156 + (i % 8) * 42, 54 + (i / 8) * 56, 39, 52 };
  }
  static Rect ptt(bool p) { return p ? Rect{ 8, 424, 156, 100 } : Rect{ 496, 8, 136, 88 }; }
  static Rect mute(bool p) { return p ? Rect{ 8, 574, 74, 58 } : Rect{ 496, 104, 64, 60 }; }
  static Rect connect(bool p) { return p ? Rect{ 90, 574, 74, 58 } : Rect{ 568, 104, 64, 60 }; }
};

// The favourites list: a panel over the whole landscape frame. The app turns the screen to landscape while it is open, so
// there is one layout (the list needs the full 640 px for its fields).
struct FavLayout {
  static Rect panel() { return { 8, 8, 624, 156 }; }
  static Rect close() { Rect r = panel(); return { r.x + r.w - 46, r.y + 4, 40, 28 }; }
  static Rect list() { Rect r = panel(); return { r.x, r.y + 38, r.w, r.h - 40 }; }
  static int rowH() { return 42; }
  static int maxScroll(int n)
  {
    int over = n * rowH() - list().h;
    return over > 0 ? over : 0;
  }
};

// The macro chooser: the same panel as the favourites list, rows one line each.
struct MacLayout {
  static Rect panel() { return FavLayout::panel(); }
  static Rect close() { return FavLayout::close(); }
  static Rect list() { return FavLayout::list(); }
  static Rect exec() { Rect c = close(); return { c.x - 114, c.y, 108, c.h }; }  // a tap on a row only selects it; this sends it
  static int rowH() { return 38; }
  static int maxScroll(int n)
  {
    int over = n * rowH() - list().h;
    return over > 0 ? over : 0;
  }
};

class Ui {
 public:
  static void render(gfx::Canvas &c, const Model &m);
  // What a touch at (x, y) means on the current screen. Slider hits carry the value.
  static Hit hit(const Model &m, int x, int y);
  // Same control while a finger drags (sliders follow the finger outside their row); None for other controls.
  // the tab rail (landscape) scrolls: how far it can go
  static int tabMaxScroll();
  // the Macros tab's list (one row per macro and an "Add" row) scrolls: how far it can go
  static int macTabMaxScroll(const Model &m);
  static Hit drag(const Model &m, const Hit &start, int x, int y);

 private:
  static void renderBoot(gfx::Canvas &c, const Model &m);
  static void renderUpdate(gfx::Canvas &c, const Model &m);
  static void renderWifiSetup(gfx::Canvas &c, const Model &m);
  static void renderMain(gfx::Canvas &c, const Model &m);
  static void renderSettings(gfx::Canvas &c, const Model &m);
  static void renderSaver(gfx::Canvas &c, const Model &m);
  static void renderSchedEdit(gfx::Canvas &c, const Model &m);
  static void renderSchedTab(gfx::Canvas &c, const Model &m, const Rect &card);
  static void renderAbout(gfx::Canvas &c, const Model &m, const Rect &card);
  static void renderTouchTest(gfx::Canvas &c, const Model &m);
  static void renderFavorites(gfx::Canvas &c, const Model &m);
  static void renderMacChooser(gfx::Canvas &c, const Model &m);
  static void renderMacTab(gfx::Canvas &c, const Model &m);
  static void renderMacEdit(gfx::Canvas &c, const Model &m);
};

}  // namespace ui
