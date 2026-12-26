#pragma once
// Everything the screen needs to know, as plain data, and what a touch can mean. The app fills a Model and calls
// Ui::render(); a touch goes through Ui::hit() and comes back as an action. Portable, so the preview tool can render it.
#include <stdint.h>

namespace ui {

enum class Screen : uint8_t { Boot, WifiSetup, Main, Settings, TouchTest, Update };
enum class Link : uint8_t { Idle, Resolving, Calling, Authenticating, Connected, Failed };

enum class Act : uint8_t {
  None, Key, Backspace, ClearAll, Connect, Ptt, Mute, OpenSettings, Back, Volume, MicGain, Brightness, PttMode, KeyBeeps, Lock, PttLock, AutoReconnect,
  Tab,        // a settings tab (arg = index)
  EqFlat,     // the equaliser's Flat button
  Eq1, Eq2, Eq3, Eq4, Eq5,  // equaliser bands, value 0..100 (50 = flat); consecutive
 
  Restart, WifiSetup,
  Field,     // the digit display: a long press opens the favourites list
  FavPick,   // a row of the favourites list (arg = row); acts on release, so a drag can scroll instead
  FavClose,  // the list's close button, or a tap outside it
  SchedOpen,    // Schedule tab (portrait): a row of the list opens its editor (arg = row); acts on release so a touch can still scroll
  SchedToggle,  // the row's switch (arg = row)
  SchedDone, SchedClear, SchedOn,                    // editor: close, empty the event, enable switch
  SchedHourDn, SchedHourUp, SchedMinDn, SchedMinUp,  // editor steppers (held, they repeat)
  SchedDurDn, SchedDurUp,
  SchedAction,  // editor: arg 0 = connect, 1 = restart
  SchedKey,     // editor keypad: a digit, or '<' for backspace
  MacPick,   // a row of the macro chooser (arg = row); acts on release, so a drag can scroll instead
  MacClose,  // the chooser's close button, or a tap outside it
  MacOpen,   // Macros tab: a row of the list opens its editor (arg = row; arg = count is the "Add" row); acts on release
  MacDone, MacDelete,  // editor: close (saves), delete this macro
  MacField,  // editor: pick the field to type in (arg 0 = description, 1 = DTMF digits)
  MacKey,    // editor keyboard: a character, '\b' backspace or '\x0e' shift
  MacKeep,   // Toggles: keep the chooser open after sending
  Saver,     // the screen saver choice (arg = minutes: 0, 5, 15 or 30)
  MicMode,   // Mic tab: top, bottom, sum or difference (arg 0..3)
  MicTrim,   // Mic tab: the bottom microphone trim slider, 0..100 (50 = 0 dB)
  Status,    // the Wi-Fi and battery icons: a toast with the signal level and the battery charge
  UpdCheck,  // Update tab: look for releases
  UpdInstall,  // Update tab: download and install the selected release
  UpdOlder, UpdNewer,  // Update tab: step the selection towards an older / newer release
  UpdChannel,  // Update tab: Stable | Pre-Release (arg 0 / 1): which releases a check offers; checks again at once
  TestTone,    // Test tab: the tone frequency (arg 0..2 = 500, 1000, 2500 Hz)
  TestLevel,   // Test tab: the tone level (arg 0..4 = TEST_DB)
  TestPtt,     // Test tab: key the transmitter with the tone / release it (a toggle)
  MacExec,     // Macros tab: send the selected macro (needs a link)
  MacEditSel,  // Macros tab: open the selected macro in the editor
};

struct Hit {
  Act act = Act::None;
  int arg = 0;  // Key: the character; sliders: 0..100
  bool operator==(const Hit &o) const { return act == o.act && arg == o.arg; }
};

constexpr int TAB_COUNT = 11;  // TAB_TEST (Test Tone) is landscape-only: the portrait grid skips it
// Settings tabs, in the order of the rail
constexpr uint8_t TAB_LEVELS = 0, TAB_AUDIO = 1, TAB_MACROS = 2, TAB_TOGGLES = 3, TAB_SCHEDULE = 4, TAB_MIC = 5, TAB_NETWORK = 6, TAB_UPDATE = 7, TAB_SYSTEM = 8, TAB_TEST = 9, TAB_ABOUT = 10;  // TAB_AUDIO is the TX equaliser
constexpr int TEST_TONES = 5;
constexpr uint16_t TEST_HZ[TEST_TONES] = { 500, 1000, 1500, 2000, 2500 };  // Test tab tone choices
constexpr int TEST_LEVELS = 5;
constexpr int8_t TEST_DB[TEST_LEVELS] = { -30, -25, -10, -5, 0 };  // Test tab levels, dBm0
constexpr int TEST_MAX_S = 30;                                 // the tone releases PTT after this long
constexpr int UPD_MAX = 5;  // releases offered on the Update tab: the newest and the four before it (keeps the memory use small)
constexpr int SCHED_MAX = 6;  // = sched::MAX (checked in the app)
// stay lengths the editor steps through, in minutes; 0 = unlimited
constexpr uint16_t SCHED_DURS[] = { 0, 5, 10, 15, 30, 45, 60, 90, 120, 180, 240, 480, 720, 1440 };
constexpr int SCHED_DUR_COUNT = sizeof(SCHED_DURS) / sizeof(SCHED_DURS[0]);
struct SchedRow {
  bool on = false, restart = false;
  uint8_t hour = 0, minute = 0;
  char node[12] = "";
  uint16_t dur = 0;
};
constexpr int FAV_MAX = 16;  // = fav::MAX (checked in the app)
struct FavRow {
  char node[12] = "", label[16] = "", server[24] = "", desc[40] = "", loc[24] = "";
  bool keep = false;
};

constexpr int MAC_MAX = 16;  // = macro::MAX (checked in the app)
struct MacRow {
  char desc[21] = "", digits[21] = "";
};

struct Model {
  Screen screen = Screen::Boot;
  uint8_t updPct = 0;         // Update: firmware upload progress, 0..100 (100 = written, restarting)
  bool restarting = false;    // Settings: Restart was tapped and the board is about to reboot
  bool legacyAuth = false;     // connected through the legacy Web Transceiver login (the fallback): the display adds "-WT"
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
  uint8_t micMode = 2, micTrim = 50;  // Mic tab: 0 top, 1 bottom, 2 sum, 3 difference; bottom trim 0..100 (50 = 0 dB)
  bool pttLatch = false;      // false: hold to talk, true: tap to toggle
  bool keyBeeps = true;
  bool updPre = false;        // Update tab: the Pre-Release channel (GitHub pre-releases are offered)
  uint8_t updState = 0;       // Update tab: 0 not checked, 1 checking, 2 checked (updTags), 3 the check failed (updMsg)
  uint8_t updCount = 0, updSel = 0;  // Update tab: releases found (newest first) and the selected one
  char updTags[UPD_MAX][16] = {};    // their tags
  int8_t updRel[UPD_MAX] = {};       // each against the running build: -1 older, 0 the same, 1 newer
  char updMsg[56] = "";       // Update tab: why a check or an install failed
  uint8_t tab = 0;            // Settings: one of the TAB_ constants
  uint8_t testTone = 1;       // Test tab: index into TEST_HZ
  uint8_t testLevel = 2;      // Test tab: index into TEST_DB
  bool testOn = false;        // Test tab: the tone is keyed
  uint8_t testLeft = 0;       // Test tab: seconds until the time-out releases PTT
  uint8_t eq[5] = { 50, 50, 50, 50, 50 };  // transmit equaliser sliders
  char ssid[33] = "";         // Wi-Fi network we are on
  bool locked = false;        // screen lock: every touch but the lock button is ignored
  bool pttLock = false;       // lock the screen while transmitting in portrait
  bool autoReconnect = false; // redial the last node when the link drops
  SchedRow sched[SCHED_MAX];
  int8_t schedEdit = -1;      // Schedule tab, portrait: the event being edited, -1 = the list
  int16_t tabScroll = 0;      // Settings, landscape: how far the tab rail is scrolled (px)
  uint8_t saverMin = 0;       // Settings: screen saver delay in minutes, 0 = off
  bool saver = false;         // the screen saver is showing
  bool reconnecting = false;  // saver text: waiting to redial
  uint16_t saverSlot = 0;     // saver: changes every 15 s, picks where the text sits
  char clock[8] = "";         // saver: local time "HH:MM", empty until the clock is set
  int8_t wifiBars = -1;       // -1: not connected, 0..4
  int8_t battPct = -1;        // -1: unknown
  bool charging = false;
  uint32_t connectedSec = 0;
  uint16_t rttMs = 0;
  int16_t linkCount = -1;     // nodes linked to the called node; -1 = not known
  char ip[20] = "";
  char host[32] = "";
  char apName[33] = "";       // WifiSetup: the network the board opens
  char version[24] = "";      // git describe, with "-dirty" when built from uncommitted changes
  char buildNum[12] = "";     // major.minor.build from version.json
  char built[20] = "";        // compile date and time
  bool favOpen = false;       // the favourites list is showing over the keypad
  uint8_t favCount = 0;
  int16_t favScroll = 0;      // pixels the list is scrolled
  FavRow fav[FAV_MAX];
  bool macOpen = false;       // the macro chooser is showing over the keypad (only while linked)
  uint8_t macCount = 0;
  int16_t macScroll = 0;      // chooser: pixels scrolled
  int16_t macTabScroll = 0;   // Macros tab: pixels scrolled
  int8_t macSel = -1;         // Settings, Macros tab: the selected row (Execute / Edit act on it), -1 = none
  int8_t macEdit = -1;        // Settings, Macros tab: the macro being edited, -1 = the list
  uint8_t macField = 0;       // editor: 0 description, 1 DTMF digits
  bool macShift = false;      // editor: the next letter is a capital
  bool macKeep = false;       // the chooser stays open after a macro is sent
  MacRow mac[MAC_MAX];
  Hit pressed;                // the control under the finger, drawn pressed
  uint32_t nowMs = 0;         // animation clock
};

}  // namespace ui
