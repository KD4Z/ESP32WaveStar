#include "WifiNvs.h"
#include <Preferences.h>

namespace wifi {

void load(Store &st)
{
  st.clear();
  Preferences p;
  p.begin("wifi", true);
  for (int i = 0; i < MAX_SLOTS; i++) {
    char k[4] = { 's', (char)('0' + i), 0, 0 };
    String ssid = p.getString(k, "");
    k[0] = 'p';
    String pass = p.getString(k, "");
    k[0] = 'e';
    bool en = p.getBool(k, true);
    if (ssid.length()) st.set(i, ssid.c_str(), pass.c_str(), en);
  }
  p.end();
  st.compact();
}

bool save(const Store &st)
{
  Preferences p;
  if (!p.begin("wifi", false)) return false;
  for (int i = 0; i < MAX_SLOTS; i++) {
    const Slot sl = i < st.count() ? st.at(i) : Slot();
    char k[4] = { 's', (char)('0' + i), 0, 0 };
    if (p.getString(k, "\x01") != sl.ssid) p.putString(k, sl.ssid);
    k[0] = 'p';
    if (p.getString(k, "\x01") != sl.pass) p.putString(k, sl.pass);
    k[0] = 'e';
    if (!p.isKey(k) || p.getBool(k, true) != sl.enabled) p.putBool(k, sl.enabled);
  }
  p.end();
  return true;
}

bool migrationDone()
{
  Preferences p;
  p.begin("wifi", true);
  bool d = p.getBool("mig", false);
  p.end();
  return d;
}

void setMigrationDone()
{
  Preferences p;
  p.begin("wifi", false);
  p.putBool("mig", true);
  p.end();
}

}  // namespace wifi
