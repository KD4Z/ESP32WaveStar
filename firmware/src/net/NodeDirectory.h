#pragma once
// Where is AllStar node N? Either the configured hub host, or the ASL registry's DNS record <node>.<dirDomain>.
#include <Arduino.h>
#include "Config.h"

struct Endpoint {
  uint32_t ip = 0;      // network byte order
  uint16_t port = 4569;
};

namespace directory {
// Polled while waiting: true = the user cancelled, give up now.
typedef bool (*CancelFn)(void *ctx);
// Blocks for up to a few seconds (DNS); `cancel` is checked about every half second. On failure err says why, in words fit for the screen.
bool resolve(const Config &cfg, const char *node, Endpoint &out, char *err, size_t errCap, CancelFn cancel = nullptr, void *ctx = nullptr);
}
