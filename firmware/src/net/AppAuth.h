#pragma once
// App Authentication login (ASL002, replaces the legacy Web Transceiver login retired 2027-06-03): trades the AllStarLink portal callsign and password for a one-time
// token. The protocol pieces are in AppAuthProto.h (host tested); this file is the HTTPS call.
#include <Arduino.h>
#include "Config.h"

namespace appauth {
// Polled while waiting: true = the user cancelled, stop waiting (the request itself ends on its own within its timeout).
typedef bool (*CancelFn)(void *ctx);
// Makes the cfg.clientId UUID if there is none. True when it changed (the caller saves the config).
bool ensureClientId(Config &cfg);
// One request to api.allstarlink.org; blocks up to ~20 s, so call it from the session task, never from the UI.
// On success token holds the one-time token; on failure err holds a short reason for the status line.
bool fetchToken(const Config &cfg, char *token, size_t tokenCap, char *err, size_t errCap, CancelFn cancel = nullptr, void *ctx = nullptr);
// The same for the legacy Web Transceiver login (fallback): www.allstarlink.org auth-wt-legacy. The token is 12 characters.
bool fetchLegacyToken(const Config &cfg, char *token, size_t tokenCap, char *err, size_t errCap, CancelFn cancel = nullptr, void *ctx = nullptr);
}
