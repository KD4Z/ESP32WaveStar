// Host-side IAX2 client for the test suite: the firmware's Iax2Client over a real UDP socket, driven by a small script.
//   iax_cli <host> <port> <called> <calling> <user> <secret> <scenario> [plaintext]
// Prints "CLI <event>" lines that run_iax_tests.py checks against what the mock hub saw.
#include "../../firmware/src/iax/Iax2Client.h"
#include "../../firmware/src/dsp/Ulaw.h"
#include "../../firmware/src/dsp/JitterBuffer.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static uint32_t nowMs()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

struct Udp : iax::Transport {
  int fd = -1;
  bool send(const uint8_t *p, size_t n) override { return ::send(fd, p, n, 0) == (ssize_t)n; }
  int recv(uint8_t *p, size_t cap) override
  {
    ssize_t n = ::recv(fd, p, cap, MSG_DONTWAIT);
    return n < 0 ? 0 : (int)n;
  }
};

struct Ev : iax::Events {
  dsp::JitterBuffer jb;
  int voice = 0, keyed = 0, unkeyed = 0;
  iax::CallState st = iax::CallState::Idle;
  std::string endReason;
  void onState(iax::CallState s, const char *d) override
  {
    st = s;
    if (s == iax::CallState::Idle) endReason = d;
    printf("CLI state %d %s\n", (int)s, d);
  }
  void onVoice(uint32_t ts, const uint8_t *u, size_t n) override
  {
    voice++;
    jb.put(ts, u, n, nowMs());
  }
  void onRemoteKey(bool k) override
  {
    (k ? keyed : unkeyed)++;
    printf("CLI remote_%s\n", k ? "key" : "unkey");
  }
  void onText(const char *t) override { printf("CLI text %s\n", t); }
  void onDtmf(char c) override { printf("CLI dtmf %c\n", c); }
  void onLog(const char *l) override { printf("CLI log %s\n", l); }
};

static void pump(iax::Iax2Client &c, uint32_t ms)
{
  uint32_t end = nowMs() + ms;
  while ((int32_t)(nowMs() - end) < 0) {
    c.service(nowMs());
    usleep(2000);
  }
}

static bool waitState(iax::Iax2Client &c, Ev &e, iax::CallState want, uint32_t ms)
{
  uint32_t end = nowMs() + ms;
  while ((int32_t)(nowMs() - end) < 0) {
    c.service(nowMs());
    if (e.st == want) return true;
    if (want != iax::CallState::Idle && e.st == iax::CallState::Idle) return false;
    usleep(2000);
  }
  return false;
}

int main(int argc, char **argv)
{
  if (argc < 8) return 2;
  Udp udp;
  udp.fd = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(atoi(argv[2]));
  inet_pton(AF_INET, argv[1], &a.sin_addr);
  connect(udp.fd, (sockaddr *)&a, sizeof(a));

  Ev ev;
  ev.jb.configure(2, 5);
  iax::Iax2Client cl(udp, ev);
  iax::CallParams p;
  snprintf(p.called, sizeof(p.called), "%s", argv[3]);
  snprintf(p.callingNumber, sizeof(p.callingNumber), "%s", argv[4]);
  snprintf(p.callingName, sizeof(p.callingName), "%s", getenv("IAX_CALLING_NAME") ? getenv("IAX_CALLING_NAME") : "TESTCALL");
  snprintf(p.username, sizeof(p.username), "%s", argv[5]);
  snprintf(p.secret, sizeof(p.secret), "%s", argv[6]);
  p.allowPlaintext = argc > 8;
  std::string scenario = argv[7];

  cl.call(p, nowMs(), 0x1234);
  bool up = waitState(cl, ev, iax::CallState::Connected, 10000);
  printf("CLI connected %d\n", up ? 1 : 0);
  if (!up) {
    printf("CLI end %s\n", ev.endReason.c_str());
    return 0;
  }
  if (scenario == "talk") {
    pump(cl, 200);
    cl.sendDtmf('5', nowMs());
    pump(cl, 200);
    cl.setKey(true, nowMs());
    // 60 frames (1.2 s) of a 1 kHz tone, paced at 20 ms, long enough to cross a talk spurt and to hear the echo
    uint32_t t0 = nowMs();
    int played = 0, concealed = 0;
    int n = 0;
    for (int i = 0; i < 60; i++) {
      uint8_t f[160];
      for (int k = 0; k < 160; k++) f[k] = dsp::ulawEncode((int16_t)(8000 * sin(2 * M_PI * 1000 * (n++) / 8000.0)));
      cl.sendVoice(f, 160, nowMs());
      uint32_t due = t0 + (i + 1) * 20;
      while ((int32_t)(nowMs() - due) < 0) {
        cl.service(nowMs());
        usleep(1000);
      }
      uint8_t out[160];
      auto r = ev.jb.pop(out);
      if (r == dsp::JitterBuffer::Pop::Frame) played++;
      if (r == dsp::JitterBuffer::Pop::Concealed) concealed++;
    }
    cl.setKey(false, nowMs());
    pump(cl, 300);
    printf("CLI echo voice=%d played=%d concealed=%d keys=%d unkeys=%d rtt=%u tx=%u\n", ev.voice, played, concealed,
           ev.keyed, ev.unkeyed, cl.stats().rttMs, cl.stats().voiceTx);
    cl.sendText("hello", nowMs());
    pump(cl, 100);
  } else if (scenario == "hold") {
    pump(cl, 12500);  // lives through one client PING (10 s)
    printf("CLI rtt=%u\n", cl.stats().rttMs);
  } else if (scenario == "remote_hangup") {
    waitState(cl, ev, iax::CallState::Idle, 4000);
    printf("CLI end %s\n", ev.endReason.c_str());
    return 0;
  }
  cl.hangup(nowMs());
  waitState(cl, ev, iax::CallState::Idle, 3000);
  printf("CLI end %s retransmits=%u\n", ev.endReason.c_str(), cl.stats().retransmits);
  return 0;
}
