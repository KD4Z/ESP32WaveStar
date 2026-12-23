#include "NodeDirectory.h"
#include "Dns.h"
#include <WiFi.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

namespace directory {

static bool hostToIp(const char *host, uint32_t &ip)
{
  addrinfo hints = {}, *res = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return false;
  ip = ((sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
  freeaddrinfo(res);
  return true;
}

// One query to the configured DNS server; true if an answer of the right type came back.
static bool query(const char *name, uint16_t qtype, char *txt, size_t txtCap, uint8_t ip4[4], CancelFn cancel, void *ctx)
{
  IPAddress server = WiFi.dnsIP(0);
  if (server == IPAddress(0, 0, 0, 0)) server = IPAddress(1, 1, 1, 1);
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return false;
  sockaddr_in to = {};
  to.sin_family = AF_INET;
  to.sin_port = htons(53);
  to.sin_addr.s_addr = (uint32_t)server;
  uint16_t id = (uint16_t)(esp_random() & 0xFFFF);
  uint8_t q[300], r[600];
  size_t qn = dns::buildQuery(q, sizeof(q), name, qtype, id);
  bool ok = false;
  for (int attempt = 0; attempt < 2 && qn && !ok; attempt++) {
    sendto(fd, q, qn, 0, (sockaddr *)&to, sizeof(to));
    timeval tv = { 0, 500000 };  // 4 x 0.5 s instead of one 2 s wait, so a cancel is noticed quickly
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    for (int slice = 0; slice < 4; slice++) {
      if (cancel && cancel(ctx)) { close(fd); return false; }
      int n = recv(fd, r, sizeof(r), 0);
      if (n > 0) { ok = dns::parseResponse(r, n, id, qtype, txt, txtCap, ip4); break; }
    }
  }
  close(fd);
  return ok;
}

bool resolve(const Config &cfg, const char *node, Endpoint &out, char *err, size_t errCap, CancelFn cancel, void *ctx)
{
  if (cfg.hubHost[0]) {  // fixed server: host[:port]
    char host[48];
    snprintf(host, sizeof(host), "%s", cfg.hubHost);
    out.port = 4569;
    char *colon = strchr(host, ':');
    if (colon) {
      *colon = 0;
      int p = atoi(colon + 1);
      if (p > 0 && p < 65536) out.port = (uint16_t)p;
    }
    if (!hostToIp(host, out.ip)) {
      snprintf(err, errCap, "Cannot find %s", host);
      return false;
    }
    return true;
  }
  if (!Config::validNode(node)) {
    snprintf(err, errCap, "Not a node number");
    return false;
  }
  char name[96];
  snprintf(name, sizeof(name), "%s.%s", node, cfg.dirDomain);
  char txt[400] = "", ip[24];
  uint8_t a[4] = {};
  int port = 4569;
  if (query(name, dns::TYPE_TXT, txt, sizeof(txt), a, cancel, ctx) && dns::parseAslTxt(txt, ip, sizeof(ip), port)) {
    out.ip = inet_addr(ip);
    out.port = (uint16_t)port;
    return true;
  }
  if (!(cancel && cancel(ctx)) && query(name, dns::TYPE_A, nullptr, 0, a, cancel, ctx)) {  // the registry also publishes an A record
    memcpy(&out.ip, a, 4);
    out.port = 4569;
    return true;
  }
  snprintf(err, errCap, WiFi.status() == WL_CONNECTED ? "Node %s not found" : "No network", node);
  return false;
}

}  // namespace directory
