#pragma once
// Everything the screen needs to know, as plain data, and what a touch can mean. The app fills a Model and calls
// Ui::render(); a touch goes through Ui::hit() and comes back as an action. Portable, so the preview tool can render it.
#include <stdint.h>

namespace ui {

enum class Screen : uint8_t { Boot, WifiSetup, Main, Settings, TouchTest };
enum class Link : uint8_t { Idle, Resolving, Calling, Authenticating, Connected, Failed };

enum class Act : uint8_t {
  None, Key, Backspace, ClearAll, Connect, Ptt, Mute, OpenSettings, Back, Volume, MicGain, Brightness, PttMode, KeyBeeps, Lock, PttLock,
  Restart, WifiSetup,
  Field,     // the digit display: a long press opens the favourites list
  FavPick,   // a row of the favourites list (arg = row); acts on release, so a drag can scroll instead
  FavClose,  // the list's close button, or a tap outside it
  Status,    // the Wi-Fi and battery icons: a toast with the signal level and the battery charge
};

struct Hit {
  Act act = Act::None;
  int arg = 0;  // Key: the character; sliders: 0..100
  bool operator==(const Hit &o) const { return act == o.act && arg == o.arg; }
};

constexpr int FAV_MAX = 16;  // = fav::MAX (checked in the app)
struct FavRow {
  char node[12] = "", label[16] = "", server[24] = "", desc[40] = "", loc[24] = "";
  bool keep = false;
};

struct Model {
  Screen screen = Screen::Boot;
  bool restarting = false;    // Settings: Restart was tapped and the board is about to reboot
  bool wifiOpening = false;   // Settings: the Wi-Fi setup button was tapped and the portal is about to start
  int16_t ttX = 0, ttY = 0;   // TouchTest: where the next target is, and how far along we are
  uint8_t ttIndex = 0, ttTotal = 0;
  bool portrait = false;      // draw for a 172x640 frame instead of 640x172
  Link link = Link::Idle;
  char typed[12] = "";        // digits entered on the keypad
  char lastNode[12] = "";     // used by Connect when nothing is typed
  char node[16] = "";         // the node we are linked to or calling
  char status[56] = "";       // detail line: why a call failed, or a hint
  char toast[48] = "";        // transient message at the bottom
  bool rx = false;            // the far end is keyed
  bool tx = false;            // we are keyed
  bool muted = false;
  uint8_t peak = 0;           // transmit peak hold marker, 0..100
  bool clip = false;          // transmit audio hit full scale recently
  uint8_t level = 0;          // audio level of whichever side is active, 0..100
  uint8_t volume = 60, micGain = 50, brightness = 80;
  bool pttLatch = false;      // false: hold to talk, true: tap to toggle
  bool keyBeeps = true;
  bool locked = false;        // screen lock: every touch but the lock button is ignored
  bool pttLock = false;       // lock the screen while transmitting in portrait
  int8_t wifiBars = -1;       // -1: not connected, 0..4
  int8_t battPct = -1;        // -1: unknown
  bool charging = false;
  uint32_t connectedSec = 0;
  uint16_t rttMs = 0;
  int16_t linkCount = -1;     // nodes linked to the called node; -1 = not known
  char ip[20] = "";
  char host[32] = "";
  char apName[33] = "";       // WifiSetup: the network the board opens
  char version[16] = "";
  bool favOpen = false;       // the favourites list is showing over the keypad
  uint8_t favCount = 0;
  int16_t favScroll = 0;      // pixels the list is scrolled
  FavRow fav[FAV_MAX];
  Hit pressed;                // the control under the finger, drawn pressed
  uint32_t nowMs = 0;         // animation clock
};

}  // namespace ui
