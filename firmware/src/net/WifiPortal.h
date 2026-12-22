#pragma once
// The Wi-Fi set-up page: the board opens an open access point named like the host, answers every DNS name with its own
// address (so a phone pops the page up by itself) and serves one page at http://192.168.4.1 with a list of the networks it can
// hear. A network chosen there goes into the stored list (net/WifiCreds.h) and the board restarts to join it.
#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include "WifiCreds.h"

namespace wifi {

class Portal {
 public:
  // `store` is the list the page saves into (and the caller loaded); `apName` is the access point's name.
  void start(Store &store, const char *apName);
  void stop();  // leaves without saving; the caller puts the Wi-Fi mode back
  void process();
  bool active() const { return active_; }

 private:
  void routes();
  void sendPage();
  void sendScan();
  Store *store_ = nullptr;
  DNSServer dns_;
  WebServer server_{80};
  bool active_ = false, routes_ = false;
  uint32_t restartAt_ = 0;
};

}  // namespace wifi
