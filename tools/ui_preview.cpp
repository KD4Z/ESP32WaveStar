// Renders the firmware's UI to PPM files on the host: tools/ui_preview <outdir>   (then tools/ppm2png.py)
#include "../firmware/src/ui/Ui.h"
#include <stdio.h>
#include <string.h>
#include <vector>

using namespace ui;

static void save(const char *dir, const char *name, const std::vector<uint16_t> &px, int W, int H)
{
  char path[256];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (uint16_t p : px) {
    uint8_t rgb[3] = { (uint8_t)(((p >> 11) & 31) * 255 / 31), (uint8_t)(((p >> 5) & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31) };
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

int main(int argc, char **argv)
{
  const char *dir = argc > 1 ? argv[1] : ".";
  std::vector<uint16_t> px(W * H);
  auto shot = [&](const char *name, const Model &m) {
    gfx::Canvas c(px.data(), m.portrait ? H : W, m.portrait ? W : H);
    Ui::render(c, m);
    save(dir, name, px, c.width(), c.height());
  };
  Model base;
  base.screen = Screen::Main;
  base.wifiBars = 3;
  snprintf(base.ssid, sizeof(base.ssid), "HomeNet-5G");
  base.battPct = 72;
  snprintf(base.version, sizeof(base.version), "38a90af-dirty");
  snprintf(base.buildNum, sizeof(base.buildNum), "1.1.101");
  snprintf(base.built, sizeof(base.built), "2026-12-20 14:05");
  snprintf(base.ip, sizeof(base.ip), "192.168.1.50");
  snprintf(base.host, sizeof(base.host), "espwavestar-1a2b.local");
  base.nowMs = 1000;

  Model m = base;
  shot("main_idle", m);
  snprintf(m.typed, sizeof(m.typed), "2999");
  shot("main_typed", m);
  m = base; snprintf(m.lastNode, sizeof(m.lastNode), "55555");
  shot("main_redial", m);
  m = base; snprintf(m.typed, sizeof(m.typed), "55555");
  m.link = Link::Calling; snprintf(m.node, sizeof(m.node), "55555"); m.nowMs = 1000;
  shot("main_calling", m);
  m.link = Link::Connected; m.connectedSec = 754; m.rttMs = 38; m.linkCount = 55; m.typed[0] = 0;
  shot("main_connected", m);
  m.rx = true; m.level = 62;
  shot("main_rx", m);
  m.rx = false; m.tx = true; m.level = 84; m.pressed = { Act::Ptt, 0 };
  m.peak = 88;
  shot("main_tx", m);
  m.level = 20; m.peak = 24;
  shot("main_tx_quiet", m);
  m.level = 95; m.peak = 99; m.clip = true;
  shot("main_tx_clip", m);
  m.clip = false; m.peak = 0;
  m.muted = true; m.level = 0; m.peak = 0;
  shot("main_tx_muted", m);
  m.muted = false; m.level = 84;
  m.tx = false; m.rx = false; m.muted = true; m.pressed = {};
  m.link = Link::Connected; m.connectedSec = 754; m.rttMs = 38; m.linkCount = 55; snprintf(m.node, sizeof(m.node), "55555");
  snprintf(m.typed, sizeof(m.typed), "*31999");
  shot("main_muted_dtmf", m);
  m = base; m.link = Link::Failed; snprintf(m.node, sizeof(m.node), "99999"); snprintf(m.status, sizeof(m.status), "Authentication failed");
  shot("main_failed", m);
  m = base; m.pressed = { Act::Key, '5' }; snprintf(m.typed, sizeof(m.typed), "5");
  snprintf(m.toast, sizeof(m.toast), "Node number is too long");
  shot("main_pressed_toast", m);
  m = base; m.screen = Screen::Settings; m.pressed = { Act::MicGain, 40 }; m.micGain = 40; m.pttLatch = true;
  shot("settings", m);
  for (int pt = 0; pt < 2; pt++) {
    for (int tab = 0; tab < TAB_COUNT; tab++) {
      if (pt && tab == TAB_TEST) continue;  // landscape only
      m = base; m.portrait = pt; m.screen = Screen::Settings; m.tab = tab; m.pttLatch = true; m.pttLock = true;
      if (!pt && tab >= 5) m.tabScroll = (int16_t)Ui::tabMaxScroll();  // the rail starts at the top: scroll it so the open tab shows
      if (tab == TAB_MACROS) {
        static const char *const d[] = { "Repeater ID", "Link to 1006", "Disconnect all", "A very long macro name", "Status" };
        static const char *const g[] = { "*1", "*31006", "*1", "*8123456789012345678", "*#" };
        for (int k = 0; k < 5; k++) { snprintf(m.mac[k].desc, sizeof(m.mac[k].desc), "%s", d[k]); snprintf(m.mac[k].digits, sizeof(m.mac[k].digits), "%s", g[k]); }
        m.macCount = 5;
      }
      m.macKeep = true;
      if (tab == TAB_UPDATE) { m.updPre = true; m.updState = 2; m.updCount = 5; m.updSel = (pt ? 0 : 3); const char *tg[5] = { "v1.1.108", "v1.1.107", "v1.1.106", "v1.1.105", "v1.1.104" }; for (int k = 0; k < 5; k++) { snprintf(m.updTags[k], sizeof(m.updTags[k]), "%s", tg[k]); m.updRel[k] = (int8_t)(k < 2 ? 1 : (k == 2 ? 0 : -1)); } snprintf(m.buildNum, sizeof(m.buildNum), "1.1.106"); }
      if (tab == TAB_TEST) { m.link = Link::Connected; m.testTone = 2; }
      if (tab == TAB_MIC) { m.micMode = 3; m.micTrim = 58; }
      if (tab == TAB_SCHEDULE) {
        m.sched[0] = { true, false, 7, 30, "1006", 60 };
        m.sched[1] = { true, true, 3, 0, "", 0 };
        m.sched[2] = { false, false, 19, 5, "55555", 0 };
        m.sched[4] = { true, false, 12, 0, "1999", 90 };
      }
      snprintf(m.ssid, sizeof(m.ssid), "HomeNet-5G");
      m.eq[0] = 40; m.eq[1] = 50; m.eq[2] = 62; m.eq[3] = 80; m.eq[4] = 30; m.nowMs = 2300;
      char nm[40];
      snprintf(nm, sizeof(nm), "%ssettings_tab%d", pt ? "p_" : "", tab);
      shot(nm, m);
    }
  }
  for (int pt = 0; pt < 2; pt++) {  // screen saver: three link states, and the text in two other places
    for (int k = 0; k < 3; k++) {
      m = base; m.portrait = pt; m.saver = true; m.battPct = 82; m.charging = k == 2; snprintf(m.clock, sizeof(m.clock), "14:05");
      m.saverSlot = (uint16_t)(k * 7);
      if (k == 1) { m.link = Link::Connected; snprintf(m.node, sizeof(m.node), "1006"); }
      if (k == 2) { m.reconnecting = true; m.saverSlot = 3; }
      char nm[40];
      snprintf(nm, sizeof(nm), "%ssaver%d", pt ? "p_" : "", k);
      shot(nm, m);
    }
  }
  // schedule editor (portrait only), a scrolled tab rail, and an empty list
  m = base; m.portrait = true; m.screen = Screen::Settings; m.tab = TAB_SCHEDULE; m.schedEdit = 0;
  m.sched[0] = { true, false, 7, 30, "1006", 60 };
  shot("p_sched_edit", m);
  m.sched[0].restart = true; m.sched[0].node[0] = 0;
  shot("p_sched_edit_restart", m);
  m = base; m.screen = Screen::Settings; m.tab = TAB_SCHEDULE; m.schedEdit = 0; m.sched[0] = { true, false, 7, 30, "1006", 60 };
  shot("sched_edit", m);
  m.sched[0].restart = true;
  shot("sched_edit_restart", m);
  m = base; m.screen = Screen::Settings; m.tab = TAB_SCHEDULE; m.tabScroll = (int16_t)Ui::tabMaxScroll();
  shot("settings_rail_scrolled", m);
  // macros: the editor on each field (with shift), the chooser, and a scrolled tab list
  m = base; m.screen = Screen::Settings; m.tab = TAB_MACROS; m.macCount = 3; m.macEdit = 1; m.nowMs = 1000;
  snprintf(m.mac[0].desc, sizeof(m.mac[0].desc), "Repeater ID"); snprintf(m.mac[0].digits, sizeof(m.mac[0].digits), "*1");
  snprintf(m.mac[1].desc, sizeof(m.mac[1].desc), "Link to Hub 1006"); snprintf(m.mac[1].digits, sizeof(m.mac[1].digits), "*31006");
  snprintf(m.mac[2].desc, sizeof(m.mac[2].desc), "WWWWWWWWWWWWWWWWWWWW"); snprintf(m.mac[2].digits, sizeof(m.mac[2].digits), "*8123456789012345678");
  shot("mac_edit_desc", m);
  m.macField = 1; m.pressed = { Act::MacKey, '5' };
  shot("mac_edit_digits", m);
  m.macEdit = 2; m.macField = 0; m.macShift = true; m.pressed = {};
  shot("mac_edit_long", m);
  m = base; m.link = Link::Connected; snprintf(m.node, sizeof(m.node), "1006"); m.macOpen = true; m.macCount = 3;
  snprintf(m.mac[0].desc, sizeof(m.mac[0].desc), "Repeater ID"); snprintf(m.mac[0].digits, sizeof(m.mac[0].digits), "*1");
  snprintf(m.mac[1].desc, sizeof(m.mac[1].desc), "Link to Hub 1006"); snprintf(m.mac[1].digits, sizeof(m.mac[1].digits), "*31006");
  snprintf(m.mac[2].desc, sizeof(m.mac[2].desc), "WWWWWWWWWWWWWWWWWWWW"); snprintf(m.mac[2].digits, sizeof(m.mac[2].digits), "*8123456789012345678");
  m.pressed = { Act::MacPick, 1 };
  shot("mac_chooser", m);
  m.macKeep = true; m.macCount = MAC_MAX; for (int k = 3; k < MAC_MAX; k++) m.mac[k] = m.mac[k % 3]; m.macScroll = 100; m.pressed = {};
  shot("mac_chooser_keep", m);
  m = base; m.screen = Screen::WifiSetup; snprintf(m.apName, sizeof(m.apName), "ESPWaveStar-1A2B");
  shot("wifi_setup", m);
  m = base; m.screen = Screen::Boot; snprintf(m.status, sizeof(m.status), "Starting audio\u2026");
  shot("boot", m);
  m = base; m.screen = Screen::Settings; m.wifiOpening = true;
  shot("settings_wifi_opening", m);
  m = base; m.screen = Screen::Update; m.updPct = 63;
  shot("update", m);
  m = base; m.portrait = true; m.screen = Screen::Update; m.updPct = 100;
  shot("update_portrait", m);
  m = base; m.screen = Screen::TouchTest; m.ttX = 570; m.ttY = 86; m.ttIndex = 11; m.ttTotal = 31;
  shot("touch_test", m);
  // portrait
  m = base; m.portrait = true;
  shot("p_main_idle", m);
  snprintf(m.typed, sizeof(m.typed), "55555"); m.pressed = { Act::Key, '5' };
  shot("p_main_typed", m);
  m.pressed = {}; m.link = Link::Connected; m.connectedSec = 754; m.rttMs = 38; m.linkCount = 55; snprintf(m.node, sizeof(m.node), "55555"); m.typed[0] = 0;
  shot("p_main_connected", m);
  m.tx = true; m.level = 70; m.peak = 88; m.pressed = { Act::Ptt, 0 };
  shot("p_main_tx", m);
  m.tx = false; m.rx = true; m.level = 60; m.pressed = {}; snprintf(m.typed, sizeof(m.typed), "*31999");
  shot("p_main_rx", m);
  m = base; m.portrait = true; m.link = Link::Connected; m.connectedSec = 754; m.linkCount = 55; snprintf(m.node, sizeof(m.node), "55555"); m.muted = true;
  shot("p_main_muted", m);
  m = base; m.portrait = true; m.link = Link::Connected; snprintf(m.node, sizeof(m.node), "55555"); m.pressed = { Act::Status, 0 };
  snprintf(m.toast, sizeof(m.toast), "Signal: great\nCharging: 100%%");
  shot("p_status_toast", m);
  m = base; m.link = Link::Connected; snprintf(m.node, sizeof(m.node), "55555");
  snprintf(m.toast, sizeof(m.toast), "Signal: good (-62 dBm)\nBattery: 78%%");
  shot("status_toast", m);
  m = base; m.portrait = true; m.screen = Screen::Settings; m.pttLatch = true; m.pressed = { Act::MicGain, 40 }; m.micGain = 40;
  shot("p_settings", m);
  m = base; m.portrait = true; m.screen = Screen::WifiSetup; snprintf(m.apName, sizeof(m.apName), "ESPWaveStar-1A2B");
  shot("p_wifi_setup", m);
  m = base; m.portrait = true; m.screen = Screen::Boot; snprintf(m.status, sizeof(m.status), "Starting audio\u2026");
  shot("p_boot", m);
  m = base; m.link = Link::Connected; m.connectedSec = 754; m.rttMs = 38; m.linkCount = 55; snprintf(m.node, sizeof(m.node), "55555");
  m.tx = true; m.level = 70; m.peak = 88; m.pressed = { Act::Ptt, 0 };
  shot("main_tx", m);
  // favourites list (long press on the digit field)
  {
    struct R { const char *n, *call, *server, *desc, *loc; bool keep; };
    static const R rows[] = {
      { "1001", "KD4Z", "KD4Z-QTH", "900 AllStar", "Canton, GA", true },
      { "1004", "N0CALL", "N0CALL", "Test Parrot Node", "Test Server", true },
      { "1002", "N0CALL/HUB2", "TESTHUB2", "Test Hub - Test Hub 2", "- ANYTOWN", false },
      { "2000", "N0CALL-2", "test-east", "ASL Public Hub - AllStarLink", "test-host-0", false },
      { "55555", "", "", "", "", false },
    };
    m = base; m.favOpen = true; m.favCount = 5;
    for (int i = 0; i < 5; i++) {
      snprintf(m.fav[i].node, sizeof(m.fav[i].node), "%s", rows[i].n);
      snprintf(m.fav[i].label, sizeof(m.fav[i].label), "%s", rows[i].call);
      snprintf(m.fav[i].server, sizeof(m.fav[i].server), "%s", rows[i].server);
      snprintf(m.fav[i].desc, sizeof(m.fav[i].desc), "%s", rows[i].desc);
      snprintf(m.fav[i].loc, sizeof(m.fav[i].loc), "%s", rows[i].loc);
      m.fav[i].keep = rows[i].keep;
    }
    shot("favorites", m);
    m.favScroll = (int16_t)FavLayout::maxScroll(m.favCount); m.pressed = { Act::FavPick, 4 };
    shot("favorites_scrolled", m);
    Model e = base; e.favOpen = true; e.favCount = 0;
    shot("favorites_empty", e);
  }
  return 0;
}
