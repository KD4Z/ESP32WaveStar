#pragma once
// Everything the user can configure, kept in NVS (Preferences namespace "wavestar") and edited from the web page as
// key=value text. Secrets (node password, IAX secret, web password) are never sent back to the browser: they are write-only,
// an empty value on save means "keep".
#include <Arduino.h>

struct Config {
  // station
  char callsign[16] = "";
  char node[12] = "";            // our AllStar node number: the calling number on every call
  char nodePassword[48] = "";    // password of that node on allstarlink.org (only for registration)
  // how a call is authenticated
  uint8_t authMode = 0;          // 0 = standard IAX2 (own node, IAX user/secret), 1 = App Authentication (ASL002; replaces Web Transceiver) (portal login, no node)
  char aslUser[24] = "";         // App Authentication mode: AllStarLink portal callsign (the website login, not the station callsign above)
  char aslPass[65] = "";         // App Authentication mode: AllStarLink website password
  char clientId[40] = "";        // App Authentication mode: UUIDv4 made once per installation (ASL002 `client-id`)
  // how a call is made
  char iaxUser[32] = "radio";    // IAX user on the far node ("radio" is the usual public-node user)
  char iaxSecret[48] = "";       // its secret, blank when the node does not ask
  bool legacyFallback = true;    // App Authentication: if the node refuses it, try the legacy Web Transceiver login (shown as Connected-WT)
  bool allowPlaintext = false;   // accept plaintext-only authentication (sends the secret unencrypted)
  char hubHost[48] = "";         // optional host[:port]: call this server for every node instead of looking the node up
  char defaultNode[12] = "";     // pre-filled for Redial
  char dirDomain[40] = "nodes.allstarlink.org";
  bool registerAsl = false;      // tell the ASL registry our address, so other nodes can find us
  // audio and controls
  uint8_t volume = 60, micGain = 50, micChannel = 2;  // micChannel: 0 = top mic, 1 = bottom mic, 2 = sum, 3 = difference (bottom inverted)
  uint8_t micTrim = 50;          // gain on the bottom mic: 0..100, 50 = 0 dB, +/-6 dB
  bool pttLatch = false, keyBeeps = true;
  uint8_t eq[5] = { 50, 50, 50, 50, 50 };  // transmit equaliser, 200 / 500 / 1k / 2k / 3.2k Hz: 0..100, 50 = flat
  bool autoReconnect = false;    // redial the last node when the link drops, with growing hold-offs
  bool macroKeep = false;        // the macro chooser stays open after a macro is sent
  bool pttLock = false;          // lock the touch screen while transmitting in portrait (the hardware talk button still works)
  uint16_t txTimeoutS = 180;     // time-out timer: unkey after this long (0 = off)
  uint8_t jitterMin = 2, jitterMax = 5;  // receive buffer depth in 20 ms frames
  // device
  uint8_t brightness = 80;
  uint8_t orient = 0;            // 0 = follow the motion sensor, 1 landscape, 2 portrait, 3 portrait flipped, 4 landscape flipped
  uint8_t imuRot = 0;            // sensor mounting: turn its x/y axes by this many quarter turns (0..3)
  char ev[6][40] = { "", "", "", "", "", "" };  // schedule events, see net/Schedule.h
  uint8_t saverMin = 0;          // screen saver after this many idle minutes: 0 = off, 5, 15 or 30
  char tz[40] = "EST5EDT,M3.2.0,M11.1.0";  // POSIX time zone for the clocks (saver, schedule); "UTC0" was the first default and is read as unset
  uint16_t dimSeconds = 120;     // dim the screen after this long without touch (0 = never)
  char hostname[32] = "";        // mDNS / Wi-Fi name; empty = espwavestar-<mac>
  static constexpr const char *UPD_URL_DEFAULT = "https://api.github.com/repos/KD4Z/ESP32WaveStar/releases";
  char updUrl[160] = "";  // release list to update from: https://api.github.com/repos/<owner>/<repo>/releases or http://<gitea>/api/v1/repos/<owner>/<repo>/releases; empty = UPD_URL_DEFAULT
  const char *updListUrl() const { return updUrl[0] ? updUrl : UPD_URL_DEFAULT; }
  bool updUnsigned = false;      // install a release that has no .sha256 file (an older release); a file that is there must always match
  bool updPre = false;           // offer prereleases as the newest version
  char adminPass[32] = "";       // HTTP basic-auth password for the web page ("admin"); empty = open

  void load();
  void save() const;
  // key=value lines. masked: secrets are replaced by a `<key>_set=0|1` flag.
  String toText(bool masked) const;
  // Applies key=value lines (unknown keys ignored). False with a message on invalid input; nothing is changed then.
  bool apply(const String &text, String &err);
  String effectiveHostname() const;
  static bool validNode(const char *s);  // 1..8 digits
  static constexpr uint8_t AUTH_NODE = 0, AUTH_APP = 1;
};
