#pragma once
// Fetches a node's link list from the AllStarLink node listing (stats.allstarlink.org) for the settings page's link map, so the
// requests leave from this device's address, one at a time and spaced out, instead of from every browser that has the page open.
// The reply is read as a stream (a busy hub's is 100 KB or more) and boiled down by stats::Scanner. Plain HTTP, like NodeInfo:
// only the public node number leaves the device. Served as GET /api/stats?node=N (see WebUi).
#include <Arduino.h>

namespace statsproxy {
// Returns the HTTP status to answer with:
//   200 / 404  `json` holds the answer (from the last 2 minutes; 404 = the listing does not know the node)
//   202        a request is under way (or about to start): ask again in a second
//   429        the listing said slow down (or this is cooling off after a failure): retry after `retryAfterS` seconds
//   503        Wi-Fi is down
int get(const char *node, String &json, int &retryAfterS);
}
