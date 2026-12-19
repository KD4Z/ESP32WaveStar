#pragma once
// Asks the AllStarLink node listing (stats.allstarlink.org) who a node is: callsign, server name, description, location.
// One small plain-HTTP request in a background task of its own; the reply is parsed by fav::parseNodeInfo (host tested).
// Only the node number, which is public, leaves the device. Plain HTTP on purpose: a TLS handshake would take most of the free
// memory, and the reply holds nothing private.
#include <Arduino.h>
#include "Favorites.h"

namespace nodeinfo {
// Starts a lookup. False when one is already running, Wi-Fi is down or the node number is not valid.
bool request(const char *node);
// True once when a finished lookup is waiting: `node` is the one asked about, ok says whether `info` was found.
bool take(char *node, size_t nodeCap, bool &ok, fav::NodeInfo &info);
}
