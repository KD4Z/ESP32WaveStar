#pragma once
// Optional: tell the AllStarLink registry that node N is at this address, so other nodes can reach us. This is the HTTP
// registration used by ASL3 (POST JSON to register.allstarlink.org, repeated every `refresh` seconds). Our client only places
// calls, so this is not needed to talk; it is what makes the node number resolve to this device.
//
// NOT verified against the live service yet (no account access while writing it): off by default (registerAsl=0), and any
// error shows up in the status text instead of being retried hard.
#include <Arduino.h>
#include "Config.h"

namespace registration {
void begin(const Config *cfg);          // starts the background task
void configChanged();                   // re-read the config on the next cycle
const char *status();                   // e.g. "registered, refresh 120 s", "off", "failed: HTTP 403"
}
