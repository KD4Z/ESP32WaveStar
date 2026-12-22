#pragma once
// The Wi-Fi networks in flash (NVS namespace "wifi", keys s0..s3 SSID, p0..p3 password, e0..e3 enabled), kept apart from
// Config so passwords never reach Config::toText() and the field cap does not apply. Plain text in flash, as the Wi-Fi stack's
// own copy was.
#include "WifiCreds.h"

namespace wifi {

void load(Store &st);
bool save(const Store &st);  // writes only what changed
// Whether the network the old set-up library left in the Wi-Fi stack has been looked at (or the user chose "forget").
bool migrationDone();
void setMigrationDone();

}  // namespace wifi
