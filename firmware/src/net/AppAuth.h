#pragma once
// Web Transceiver / App Authentication login (ASL002): trades the AllStarLink portal callsign and password for a one-time
// token. The protocol pieces are in AppAuthProto.h (host tested); this file is the HTTPS call.
#include <Arduino.h>
#include "Config.h"

namespace appauth {
// Makes the cfg.clientId UUID if there is none. True when it changed (the caller saves the config).
bool ensureClientId(Config &cfg);
// One request to api.allstarlink.org; blocks up to ~20 s, so call it from the session task, never from the UI.
// On success token holds the one-time token; on failure err holds a short reason for the status line.
bool fetchToken(const Config &cfg, char *token, size_t tokenCap, char *err, size_t errCap);
}
