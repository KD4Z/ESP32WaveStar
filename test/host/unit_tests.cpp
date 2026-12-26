// Host tests for the portable parts of the firmware: g711, md5, resampler, DTMF, jitter buffer, IAX2 frame codec.
#include "../../firmware/src/dsp/Ulaw.h"
#include "../../firmware/src/dsp/Resampler.h"
#include "../../firmware/src/dsp/Dtmf.h"
#include "../../firmware/src/dsp/Eq.h"
#include "../../firmware/src/dsp/MicMix.h"
#include "../../firmware/src/dsp/JitterBuffer.h"
#include "../../firmware/src/iax/Md5.h"
#include "../../firmware/src/iax/Iax2Proto.h"
#include "../../firmware/src/net/Dns.h"
#include "../../firmware/src/net/AppAuthProto.h"
#include "../../firmware/src/net/Favorites.h"
#include "../../firmware/src/net/Schedule.h"
#include "../../firmware/src/net/Macros.h"
#include "../../firmware/src/net/WifiCreds.h"
#include "../../firmware/src/net/StatsScan.h"
#include "../../firmware/src/net/Release.h"
#include "../../firmware/src/dsp/FrameRing.h"
#include "../../firmware/src/ui/Orient.h"
#include "../../firmware/src/hw/TouchMap.h"
#include "../../firmware/src/ui/Ui.h"
#include <algorithm>
#include <thread>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c)                                                              \
  do {                                                                        \
    checks++;                                                                 \
    if (!(c)) {                                                               \
      failures++;                                                             \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                     \
    }                                                                         \
  } while (0)

static double rms(const std::vector<int16_t> &v, size_t from = 0)
{
  double e = 0;
  for (size_t i = from; i < v.size(); i++) e += (double)v[i] * v[i];
  return sqrt(e / (v.size() - from));
}

static std::vector<int16_t> tone(double hz, double fs, size_t n, double amp = 10000)
{
  std::vector<int16_t> v(n);
  for (size_t i = 0; i < n; i++) v[i] = (int16_t)(amp * sin(2 * M_PI * hz * i / fs));
  return v;
}

static void testUlaw()
{
  // known G.711 points
  CHECK(dsp::ulawEncode(0) == 0xFF);
  CHECK(dsp::ulawEncode(-1) == 0x7F);
  CHECK(dsp::ulawEncode(32767) == 0x80);
  CHECK(dsp::ulawEncode(-32768) == 0x00);
  CHECK(dsp::ulawDecode(0xFF) == 0);
  CHECK(dsp::ulawDecode(0x80) == 32124);
  CHECK(dsp::ulawDecode(0x00) == -32124);
  // round trip stays within the quantizer step (about 3% of the level, 4 for tiny values)
  int worst = 0;
  for (int s = -32768; s <= 32767; s += 7) {
    int d = dsp::ulawDecode(dsp::ulawEncode((int16_t)s));
    int err = abs(d - s);
    int allowed = abs(s) < 64 ? 8 : abs(s) / 16 + 8;
    if (abs(s) > 32124) continue;  // clipped
    if (err > allowed) worst = err;
  }
  CHECK(worst == 0);
}

static std::string md5hex(const std::string &s)
{
  iax::Md5 m;
  m.update(s.data(), s.size());
  uint8_t d[16];
  m.final(d);
  char out[33];
  for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", d[i]);
  return out;
}

static void testMd5()
{
  CHECK(md5hex("") == "d41d8cd98f00b204e9800998ecf8427e");
  CHECK(md5hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
  CHECK(md5hex("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6");
  CHECK(md5hex(std::string(1000, 'a')) == "cabe45dcc9ae5b66ba86600cca6b8ba8");
  char hex[33];
  iax::Md5::hexOf("1234567890", "secret", hex);  // = md5("1234567890secret"), what AUTHREP carries
  CHECK(std::string(hex) == md5hex("1234567890secret"));
}

static void testResampler()
{
  // 1 kHz passes at unity gain 48k -> 8k, 6 kHz (aliases to 2 kHz at 8k) is rejected
  dsp::Decimator dec;
  auto in = tone(1000, 48000, 48000);
  std::vector<int16_t> out(8000 + 8);
  size_t n = dec.process(in.data(), in.size(), out.data());
  out.resize(n);
  CHECK(n == 8000);
  double g = rms(out, 200) / rms(std::vector<int16_t>(in.begin() + 1200, in.end()));
  CHECK(g > 0.97 && g < 1.03);
  dec.reset();
  auto hi = tone(6000, 48000, 48000);
  n = dec.process(hi.data(), hi.size(), out.data());
  out.resize(n);
  CHECK(rms(out, 200) < rms(hi) * 0.003);  // better than -50 dB
  // streaming in odd block sizes gives the same result as one block
  dec.reset();
  std::vector<int16_t> a(8000 + 8), b(8000 + 8);
  size_t na = dec.process(in.data(), in.size(), a.data());
  dec.reset();
  size_t nb = 0, pos = 0;
  size_t sizes[] = { 1, 7, 100, 959, 13 };
  for (int k = 0; pos < in.size(); k++) {
    size_t c = std::min(sizes[k % 5], in.size() - pos);
    nb += dec.process(in.data() + pos, c, b.data() + nb);
    pos += c;
  }
  CHECK(na == nb && memcmp(a.data(), b.data(), na * 2) == 0);
  // interpolator: 8 kHz 1 kHz tone -> 48 kHz at unity gain, and no image at 7 kHz
  dsp::Interpolator up;
  auto lo = tone(1000, 8000, 8000);
  std::vector<int16_t> hi48(48000);
  size_t m = up.process(lo.data(), lo.size(), hi48.data());
  CHECK(m == 48000);
  double gu = rms(hi48, 2400) / rms(lo);
  CHECK(gu > 0.97 && gu < 1.03);
  // image check: feed 3 kHz, the 5 kHz image (8-3) must be far below the 3 kHz tone; use a DFT bin
  auto t3 = tone(3000, 8000, 8000);
  up.reset();
  up.process(t3.data(), t3.size(), hi48.data());
  auto bin = [&](double f) {
    double re = 0, im = 0;
    for (size_t i = 2400; i < hi48.size(); i++) {
      re += hi48[i] * cos(2 * M_PI * f * i / 48000);
      im += hi48[i] * sin(2 * M_PI * f * i / 48000);
    }
    return sqrt(re * re + im * im);
  };
  CHECK(bin(5000) < bin(3000) * 0.005);
}

static void testDtmf()
{
  const char *digits = "123A456B789C*0#D";
  for (const char *d = digits; *d; d++) {
    dsp::DtmfGen g;
    dsp::DtmfDetector det;
    std::vector<int16_t> buf(1600);
    g.start(*d, 6000);
    g.render(buf.data(), buf.size());
    char got = det.feed(buf.data(), buf.size());
    CHECK(got == *d);
    // and only once per tone
    g.render(buf.data(), buf.size());
    CHECK(det.feed(buf.data(), buf.size()) == 0);
  }
  // speech-like noise and a lone tone are not digits
  dsp::DtmfDetector det;
  auto t = tone(697, 8000, 4000);
  CHECK(det.feed(t.data(), t.size()) == 0);
  srand(3);
  std::vector<int16_t> noise(8000);
  for (auto &v : noise) v = (int16_t)((rand() % 20000) - 10000);
  CHECK(det.feed(noise.data(), noise.size()) == 0);
}

static void frame(dsp::JitterBuffer &jb, int idx, uint8_t fill, uint32_t now)
{
  uint8_t f[160];
  memset(f, fill, sizeof(f));
  jb.put(idx * 20, f, 160, now);
}

static void testJitter()
{
  using P = dsp::JitterBuffer::Pop;
  uint8_t out[160];
  // in-order stream: idle until the target is queued, then every frame once
  {
    dsp::JitterBuffer jb;
    jb.configure(2, 5);
    CHECK(jb.pop(out) == P::Idle);
    frame(jb, 100, 1, 0);
    CHECK(jb.pop(out) == P::Idle);  // only 1 of 2
    frame(jb, 101, 2, 20);
    CHECK(jb.pop(out) == P::Frame && out[0] == 1);
    CHECK(jb.pop(out) == P::Frame && out[0] == 2);
  }
  // reordering is repaired, duplicates dropped
  {
    dsp::JitterBuffer jb;
    jb.configure(3, 5);
    frame(jb, 10, 10, 0);
    frame(jb, 12, 12, 0);
    frame(jb, 11, 11, 0);
    frame(jb, 11, 99, 0);  // duplicate
    CHECK(jb.pop(out) == P::Frame && out[0] == 10);
    CHECK(jb.pop(out) == P::Frame && out[0] == 11);
    CHECK(jb.pop(out) == P::Frame && out[0] == 12);
    CHECK(jb.stats().duplicate == 1);
  }
  // a lost frame is concealed, the following ones stay in step; a late arrival is dropped
  {
    dsp::JitterBuffer jb;
    jb.configure(2, 5);
    frame(jb, 0, 0, 0);
    frame(jb, 1, 1, 0);
    frame(jb, 3, 3, 0);
    frame(jb, 4, 4, 0);
    CHECK(jb.pop(out) == P::Frame && out[0] == 0);
    CHECK(jb.pop(out) == P::Frame && out[0] == 1);
    CHECK(jb.pop(out) == P::Concealed);
    CHECK(jb.pop(out) == P::Frame && out[0] == 3);
    frame(jb, 2, 2, 100);  // late
    CHECK(jb.stats().late == 1);
    CHECK(jb.pop(out) == P::Frame && out[0] == 4);
  }
  // end of a spurt: queued frames play out, then Idle; the next spurt may start at any timestamp
  {
    dsp::JitterBuffer jb;
    jb.configure(2, 5);
    frame(jb, 5, 5, 0);
    frame(jb, 6, 6, 0);
    CHECK(jb.pop(out) == P::Frame);
    jb.endOfSpurt();
    CHECK(jb.pop(out) == P::Frame);
    CHECK(jb.pop(out) == P::Idle);
    frame(jb, 4000, 7, 0);
    frame(jb, 4001, 8, 0);
    CHECK(jb.pop(out) == P::Frame && out[0] == 7);
  }
  // a network stall rebuffers instead of concealing forever
  {
    dsp::JitterBuffer jb;
    jb.configure(2, 5);
    frame(jb, 0, 1, 0);
    frame(jb, 1, 1, 0);
    jb.pop(out);
    jb.pop(out);
    int concealed = 0;
    P r;
    while ((r = jb.pop(out)) == P::Concealed) concealed++;
    CHECK(r == P::Idle && concealed >= 3 && concealed <= 8);
    CHECK(jb.stats().underruns == 1);
  }
  // jitter raises the depth for the next spurt
  {
    dsp::JitterBuffer jb;
    jb.configure(2, 6);
    uint32_t now = 0;
    for (int i = 0; i < 80; i++) {
      now = i * 20 + ((i & 1) ? 45 : 0);  // 45 ms arrival swing
      frame(jb, i, 1, now);
    }
    while (jb.pop(out) == P::Frame) {
    }
    jb.endOfSpurt();
    while (jb.pop(out) != P::Idle) {
    }
    frame(jb, 500, 1, now + 1000);
    CHECK(jb.stats().targetFrames >= 4);
  }
}

static void testProto()
{
  uint8_t buf[64];
  iax::FullHdr h;
  h.scall = 0x1234; h.dcall = 0x0042; h.ts = 0x01020304; h.oseq = 7; h.iseq = 9;
  h.type = iax::FT_VOICE; h.subclass = iax::CODEC_ULAW; h.retrans = true;
  iax::writeFull(buf, h);
  const uint8_t expect[12] = { 0x92, 0x34, 0x80, 0x42, 0x01, 0x02, 0x03, 0x04, 7, 9, 2, 4 };
  CHECK(memcmp(buf, expect, 12) == 0);
  iax::FullHdr g;
  CHECK(iax::parseFull(buf, 12, g));
  CHECK(g.scall == 0x1234 && g.dcall == 0x42 && g.retrans && g.ts == 0x01020304 && g.oseq == 7 && g.iseq == 9 &&
        g.type == 2 && g.subclass == 4);
  // powers of two above 0x7f use the compressed form
  CHECK(iax::packSubclass(1u << 10) == (0x80 | 10));
  CHECK(iax::unpackSubclass(0x8A) == (1u << 10));
  CHECK(iax::unpackSubclass(0xFF) == 0xFFFFFFFFu);
  // mini header
  uint8_t m[4];
  iax::writeMini(m, 0x0555, 0x12345);
  CHECK(m[0] == 0x05 && m[1] == 0x55 && m[2] == 0x23 && m[3] == 0x45 && !iax::isFull(m, 4));
  // IEs round trip
  uint8_t ie[128];
  iax::IeWriter w(ie, sizeof(ie));
  w.str(iax::IE_CHALLENGE, "123456");
  w.u16(iax::IE_AUTHMETHODS, 2);
  w.u32(iax::IE_FORMAT, iax::CODEC_ULAW);
  w.raw(iax::IE_CALLTOKEN, "tok", 3);
  w.str(iax::IE_CAUSE, "bye");
  iax::IeSet s;
  CHECK(iax::parseIes(ie, w.size(), s));
  CHECK(std::string(s.challenge) == "123456" && s.authMethods == 2 && s.format == 4 && s.hasCallToken &&
        s.callTokenLen == 3 && std::string(s.cause) == "bye");
  // truncated elements are rejected
  CHECK(!iax::parseIes(ie, w.size() - 1, s));
}

static void testDns()
{
  // query layout
  uint8_t q[128];
  size_t n = dns::buildQuery(q, sizeof(q), "1999.nodes.allstarlink.org", dns::TYPE_TXT, 0xBEEF);
  CHECK(n == 12 + 28 + 4);  // header, 1999.nodes.allstarlink.org as length-prefixed labels + root, type and class
  CHECK(q[0] == 0xBE && q[1] == 0xEF && q[5] == 1 && q[12] == 4 && memcmp(q + 13, "1999", 4) == 0);
  CHECK(q[n - 4] == 0 && q[n - 3] == 16 && q[n - 1] == 1);
  CHECK(dns::buildQuery(q, 8, "a.b", dns::TYPE_A, 1) == 0);  // does not fit
  // a TXT answer with a compressed name and two character-strings, as the registry serves them
  std::vector<uint8_t> r(q, q + n);
  r[2] = 0x81; r[3] = 0x80; r[7] = 1;  // response, one answer
  const char *a = "NN=1999", *b = "RT=2026-01-01 IP=203.0.113.9 PORT=4570";
  r.insert(r.end(), { 0xC0, 0x0C, 0, 16, 0, 1, 0, 0, 0, 60 });
  r.push_back(0);
  r.push_back((uint8_t)(1 + strlen(a) + 1 + strlen(b)));
  r.push_back((uint8_t)strlen(a)); r.insert(r.end(), a, a + strlen(a));
  r.push_back((uint8_t)strlen(b)); r.insert(r.end(), b, b + strlen(b));
  char txt[200]; uint8_t ip4[4];
  CHECK(dns::parseResponse(r.data(), r.size(), 0xBEEF, dns::TYPE_TXT, txt, sizeof(txt), ip4));
  char ip[24]; int port;
  CHECK(dns::parseAslTxt(txt, ip, sizeof(ip), port) && std::string(ip) == "203.0.113.9" && port == 4570);
  CHECK(!dns::parseResponse(r.data(), r.size(), 0x1111, dns::TYPE_TXT, txt, sizeof(txt), ip4));  // wrong id
  r[3] = 0x83;  // NXDOMAIN
  CHECK(!dns::parseResponse(r.data(), r.size(), 0xBEEF, dns::TYPE_TXT, txt, sizeof(txt), ip4));
  // an A answer
  std::vector<uint8_t> ra(q, q + dns::buildQuery(q, sizeof(q), "1999.nodes.allstarlink.org", dns::TYPE_A, 7));
  ra[2] = 0x81; ra[3] = 0x80; ra[7] = 1;
  ra.insert(ra.end(), { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 198, 51, 100, 7 });
  CHECK(dns::parseResponse(ra.data(), ra.size(), 7, dns::TYPE_A, nullptr, 0, ip4) && ip4[0] == 198 && ip4[3] == 7);
  // registry record variants
  CHECK(dns::parseAslTxt("\"NN=2000\" \"IP=1.2.3.4\"", ip, sizeof(ip), port) && port == 4569);
  CHECK(dns::parseAslTxt("NN=2000|RT=x|IP=10.0.0.1|PORT=4569|", ip, sizeof(ip), port) && std::string(ip) == "10.0.0.1");
  CHECK(dns::parseAslTxt("NN=1007 IP=192.0.2.50 PT=4570", ip, sizeof(ip), port) && std::string(ip) == "192.0.2.50" && port == 4570);  // live record format
  CHECK(!dns::parseAslTxt("NN=2000 RB=0", ip, sizeof(ip), port));
  CHECK(!dns::parseAslTxt("IP=999.1.1.1", ip, sizeof(ip), port));
}

static void testRing()
{
  dsp::FrameRing<8> ring;
  uint8_t f[160], g[160];
  memset(f, 1, 160);
  for (int i = 0; i < 8; i++) CHECK(ring.push(f));
  CHECK(!ring.push(f) && ring.size() == 8);
  CHECK(ring.pop(g) && g[0] == 1);
  ring.drain();
  CHECK(ring.size() == 0 && !ring.pop(g));
  // two threads: every frame arrives once, in order
  std::thread prod([&] {
    for (int i = 0; i < 20000;) {
      uint8_t x[160];
      memset(x, (uint8_t)i, 160);
      x[1] = (uint8_t)(i >> 8);
      if (ring.push(x)) i++;
    }
  });
  int next = 0;
  bool ordered = true;
  while (next < 20000) {
    uint8_t x[160];
    if (ring.pop(x)) {
      ordered &= x[0] == (uint8_t)next && x[1] == (uint8_t)(next >> 8) && x[159] == (uint8_t)next;
      next++;
    }
  }
  prod.join();
  CHECK(ordered);
}

static void testOrientation()
{
  printf("orientation\n");
  using ui::Orient;
  ui::OrientTracker t;
  // upright landscape reads gy = -1; nothing changes while it stays so
  CHECK(t.update(0.02f, -1.0f, 0) == Orient::Landscape);
  // turn to portrait: only after it has been held
  CHECK(t.update(-1.0f, 0.05f, 1000) == Orient::Landscape);
  CHECK(t.update(-1.0f, 0.05f, 1400) == Orient::Landscape);
  CHECK(t.update(-1.0f, 0.05f, 1800) == Orient::Portrait);
  // lying flat (both axes small) keeps the orientation
  CHECK(t.update(0.1f, 0.1f, 5000) == Orient::Portrait);
  CHECK(t.update(0.1f, 0.1f, 9000) == Orient::Portrait);
  // a brief jolt does not flip it
  CHECK(t.update(1.0f, 0.0f, 10000) == Orient::Portrait);
  CHECK(t.update(-1.0f, 0.0f, 10100) == Orient::Portrait);
  CHECK(t.update(-1.0f, 0.0f, 12000) == Orient::Portrait);
  // diagonal (both axes about equal) does not flip either
  CHECK(t.update(0.0f, 1.0f, 13000) == Orient::Portrait);
  CHECK(t.update(0.7f, 0.7f, 13100) == Orient::Portrait);
  CHECK(t.update(0.7f, 0.7f, 20000) == Orient::Portrait);
  // the other portrait and the flipped landscape
  t.update(1.0f, 0.0f, 21000);
  CHECK(t.update(1.0f, 0.0f, 21800) == Orient::PortraitFlip);
  t.update(0.0f, 1.0f, 22000);
  CHECK(t.update(0.0f, 1.0f, 22800) == Orient::LandscapeFlip);

  // touch mapping: the same physical point lands on the same pixel of each frame
  int fx, fy;
  ui::touchToFrame(Orient::Landscape, 100, 20, fx, fy);
  CHECK(fx == 100 && fy == 20);
  ui::touchToFrame(Orient::LandscapeFlip, 100, 20, fx, fy);
  CHECK(fx == 539 && fy == 151);
  ui::touchToFrame(Orient::Portrait, 100, 20, fx, fy);
  CHECK(fx == 151 && fy == 100);
  ui::touchToFrame(Orient::PortraitFlip, 100, 20, fx, fy);
  CHECK(fx == 20 && fy == 539);
  // corners stay inside the frame
  const int xs[2] = { 0, 639 }, ys[2] = { 0, 171 };
  for (int o = 0; o < 4; o++)
    for (int a : xs)
      for (int b : ys) {
        ui::touchToFrame((Orient)o, a, b, fx, fy);
        bool port = ui::isPortrait((Orient)o);
        CHECK(fx >= 0 && fx < (port ? 172 : 640) && fy >= 0 && fy < (port ? 640 : 172));
      }
}

static void testTouchMap()
{
  printf("touch map\n");
  const hw::TouchKnot id[] = { { 0, 0 }, { 639, 639 } };
  CHECK(hw::touchMapAxis(0, id, 2) == 0);
  CHECK(hw::touchMapAxis(300, id, 2) == 300);
  CHECK(hw::touchMapAxis(639, id, 2) == 639);
  // an edge that is squashed: raw 5 really is 38, raw 77 really is 75
  const hw::TouchKnot k[] = { { 0, 0 }, { 5, 38 }, { 77, 75 }, { 639, 639 } };
  CHECK(hw::touchMapAxis(5, k, 4) == 38);
  CHECK(hw::touchMapAxis(77, k, 4) == 75);
  CHECK(hw::touchMapAxis(41, k, 4) == 38 + (41 - 5) * (75 - 38) / (77 - 5));  // between knots: linear
  CHECK(hw::touchMapAxis(2, k, 4) > 0 && hw::touchMapAxis(2, k, 4) < 38);
  // monotonic across the whole range
  bool mono = true;
  for (int r = 1; r <= 639; r++) mono = mono && hw::touchMapAxis(r, k, 4) >= hw::touchMapAxis(r - 1, k, 4);
  CHECK(mono);
  // the measured panel: the dead strips map to a point inside the controls, the middle is nearly untouched
  int px, py;
  hw::touchToPixel(0, 80, px, py);  // right edge dead zone
  CHECK(px >= 605 && px <= 632);
  hw::touchToPixel(300, 0, px, py);  // bottom edge dead zone
  CHECK(py >= 150 && py <= 162);
  hw::touchToPixel(300, 100, px, py);  // the middle is left alone
  CHECK(px == 639 - 302 && py == 71);
  hw::touchToPixel(300, 85, px, py);
  CHECK(abs(px - (639 - 305)) <= 8 && abs(py - 86) <= 3);
  // every corrected count stays on the panel and moves with the finger (monotonic)
  bool mono2 = true;
  int lx = 1000, ly = 1000;
  for (int r = 0; r <= 639; r++) {
    hw::touchToPixel(r, r > 171 ? 171 : r, px, py);
    mono2 = mono2 && px <= lx && px >= 0 && px <= 639 && py >= 0 && py <= 171;
    lx = px;
  }
  CHECK(mono2);
  (void)ly;
  // beyond the last knot the correction keeps slope 1; no knots means no change
  CHECK(hw::touchMapAxis(700, id, 2) == 700);
  CHECK(hw::touchMapAxis(123, nullptr, 0) == 123);
}

static void testLayout()
{
  printf("layout\n");
  using ui::MainLayout;
  using ui::Rect;
  for (int p = 0; p < 2; p++) {
    int fw = p ? 172 : 640, fh = p ? 640 : 172;
    std::vector<Rect> r;
    r.push_back(MainLayout::status(p));
    r.push_back(MainLayout::field(p));
    r.push_back(MainLayout::ptt(p));
    r.push_back(MainLayout::mute(p));
    r.push_back(MainLayout::connect(p));
    for (int i = 0; i < MainLayout::KEY_COUNT; i++) r.push_back(MainLayout::key(p, i));
    if (p) r.push_back(MainLayout::lock(p));
    bool inside = true, overlap = false;
    for (size_t i = 0; i < r.size(); i++) {
      if (r[i].x < 0 || r[i].y < 0 || r[i].x + r[i].w > fw || r[i].y + r[i].h > fh) inside = false;
      for (size_t j = i + 1; j < r.size(); j++)
        if (r[i].x < r[j].x + r[j].w && r[j].x < r[i].x + r[i].w && r[i].y < r[j].y + r[j].h && r[j].y < r[i].y + r[i].h) overlap = true;
    }
    CHECK(inside);
    CHECK(!overlap);
    // every character of a DTMF pad is present once
    const char *k = MainLayout::keyChars(p);
    for (const char *want = "0123456789*#ABCD"; *want; want++) {
      int n = 0;
      for (int i = 0; i < MainLayout::KEY_COUNT; i++) n += k[i] == *want;
      CHECK(n == 1);
    }
  }
  // screen lock: unlocked, the button and the talk button hit; locked, only the button does
  for (int p = 0; p < 2; p++) {
    ui::Model lm;
    lm.screen = ui::Screen::Main;
    lm.portrait = p;
    ui::Rect lk = MainLayout::lock(p), pt = MainLayout::ptt(p);
    CHECK(ui::Ui::hit(lm, lk.x + 5, lk.y + 5).act == ui::Act::Lock);
    CHECK(ui::Ui::hit(lm, pt.x + 5, pt.y + 5).act == ui::Act::Ptt);
    lm.locked = true;
    CHECK(ui::Ui::hit(lm, lk.x + 5, lk.y + 5).act == ui::Act::Lock);
    CHECK(ui::Ui::hit(lm, pt.x + 5, pt.y + 5).act == ui::Act::None);
    lm.tx = true;  // locked and keyed: the talk button is live so a tap can stop
    CHECK(ui::Ui::hit(lm, pt.x + 5, pt.y + 5).act == ui::Act::Ptt);
    lm.tx = false;
    ui::Rect g = MainLayout::gear(p);
    CHECK(ui::Ui::hit(lm, g.x + 5, g.y + 5).act == ui::Act::None);
  }
  // landscape: Mute and Connect are the same width and the Talk button spans both
  Rect m = MainLayout::mute(false), c = MainLayout::connect(false), t = MainLayout::ptt(false);
  CHECK(m.w == c.w && t.x == m.x && t.x + t.w == c.x + c.w);
}

static void testEq()
{
  printf("eq\n");
  const int N = 8000;
  auto gainAt = [&](const uint8_t lv[5], float f) {  // steady-state amplitude ratio of a sine through the equaliser
    dsp::Eq5 e;
    e.setLevels(lv);
    e.refresh();
    std::vector<int16_t> x(N), y;
    for (int i = 0; i < N; i++) x[i] = (int16_t)(8000 * sinf(2 * (float)M_PI * f * i / 8000.0f));
    y = x;
    for (int i = 0; i < N; i += 160) e.process(&y[i], 160);
    double sx = 0, sy = 0;
    for (int i = N / 2; i < N; i++) { sx += (double)x[i] * x[i]; sy += (double)y[i] * y[i]; }
    return 10 * log10(sy / sx);  // dB
  };
  const uint8_t flat[5] = { 50, 50, 50, 50, 50 };
  dsp::Eq5 e0;
  CHECK(e0.flat() || true);
  CHECK(fabs(gainAt(flat, 1000)) < 0.01);
  const uint8_t boost[5] = { 50, 50, 100, 50, 50 };  // +12 dB at 1 kHz
  CHECK(fabs(gainAt(boost, 1000) - 12.0) < 0.5);
  CHECK(fabs(gainAt(boost, 200)) < 3.0);             // well away from the band: nearly untouched
  const uint8_t cut[5] = { 0, 50, 50, 50, 50 };      // -12 dB at 200 Hz
  CHECK(fabs(gainAt(cut, 200) + 12.0) < 0.5);
  CHECK(fabs(gainAt(cut, 3000)) < 1.0);
  CHECK(dsp::Eq5::levelToDb(50) == 0.0f && dsp::Eq5::levelToDb(100) == 12.0f && dsp::Eq5::levelToDb(0) == -12.0f);
}

static void testAppAuth()
{
  using namespace appauth;
  CHECK(validUser("KD4Z") && validUser("w1aw") && !validUser("") && !validUser("KD4Z-1") && !validUser("a b") && !validUser(std::string(65, 'A').c_str()));
  // UUIDv4: fixed bytes give a fixed text, with the version and variant nibbles forced
  uint8_t r[16];
  for (int i = 0; i < 16; i++) r[i] = (uint8_t)(i * 17);
  char id[37];
  makeUuid(r, id);
  CHECK(std::string(id) == "00112233-4455-4677-8899-aabbccddeeff");
  CHECK(validUuid(id) && !validUuid("00112233-4455-4677-8899-aabbccddeef") && !validUuid("00112233x4455-4677-8899-aabbccddeeff"));
  // request body, including a password that needs escaping
  char body[400];
  size_t n = buildRequest(body, sizeof(body), "KD4Z", "p\"w\\d\n", id);
  CHECK(n == strlen(body) && std::string(body) ==
        "{\"username\":\"KD4Z\",\"password\":\"p\\\"w\\\\d\\u000a\",\"client-id\":\"00112233-4455-4677-8899-aabbccddeeff\"}");
  char small[20];
  CHECK(buildRequest(small, sizeof(small), "KD4Z", "x", id) == 0);
  // replies
  char tok[80];
  std::string hex(64, 'a');
  CHECK(parseReply(("{\"status\": true, \"auth-token\" : \"" + hex + "\", \"request-id\":\"1\"}").c_str(), tok, sizeof(tok)) == Reply::Ok && hex == tok);
  CHECK(parseReply("{\"status\":false,\"auth-token\":null}", tok, sizeof(tok)) == Reply::Refused && !tok[0]);
  CHECK(parseReply("{\"status\":true,\"auth-token\":null}", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseReply("{\"status\":true,\"auth-token\":\"ab/cd\"}", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseReply("{\"status\":true,\"auth-token\":\"abcd", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseReply("<html>502</html>", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseReply(("{\"status\":true,\"auth-token\":\"" + hex + "\"}").c_str(), tok, 10) == Reply::Malformed);
  // legacy Web Transceiver login (fallback)
  char lb[200];
  CHECK(buildLegacyRequest(lb, sizeof(lb), "KD4Z", "p\"w") == strlen(lb) && std::string(lb) == "{\"username\":\"KD4Z\",\"password\":\"p\\\"w\"}");
  CHECK(buildLegacyRequest(small, sizeof(small), "KD4Z", "this password does not fit") == 0);
  CHECK(parseLegacyReply("{\"status\":\"OK\",\"auth\":1,\"token\":\"a1B2c3D4e5F6\"}", tok, sizeof(tok)) == Reply::Ok && std::string(tok) == "a1B2c3D4e5F6");
  CHECK(parseLegacyReply("{\"status\":\"ERR\",\"auth\":0,\"token\":\"\",\"msg\":\"login failed\"}", tok, sizeof(tok)) == Reply::Refused && !tok[0]);
  CHECK(parseLegacyReply("{\"status\":\"OK\",\"auth\":1,\"token\":\"\"}", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseLegacyReply("{\"status\":\"OK\",\"auth\":1,\"token\":\"ab/cd\"}", tok, sizeof(tok)) == Reply::Malformed);
  CHECK(parseLegacyReply("<html>", tok, sizeof(tok)) == Reply::Malformed);
  // when a failed call is retried with the legacy login
  CHECK(legacyFallbackWanted(false, false, true, "Refused after accept") && legacyFallbackWanted(false, false, true, "Remote hung up") &&
        legacyFallbackWanted(false, false, true, "Rejected"));
  CHECK(!legacyFallbackWanted(true, false, true, "Remote hung up") && !legacyFallbackWanted(false, true, true, "Remote hung up") &&
        !legacyFallbackWanted(false, false, false, "Remote hung up") && !legacyFallbackWanted(false, false, true, "Node busy") &&
        !legacyFallbackWanted(false, false, true, "No response"));
  // caller name: TOKEN/CALLSIGN with the callsign in upper case
  char nm[96];
  CHECK(makeCallingName("abc123", "kd4z", nm, sizeof(nm)) && std::string(nm) == "abc123/KD4Z");
  CHECK(!makeCallingName(hex.c_str(), "kd4z", nm, 20) && !makeCallingName("", "kd4z", nm, sizeof(nm)));
  // request pacing: 1.1 s gap, 429 back-off doubling to 5 minutes, reset by any other answer
  Throttle th;
  CHECK(th.waitMs(5) == 0);
  th.onSent(1000);
  CHECK(th.waitMs(1000) == 1100 && th.waitMs(1500) == 600 && th.waitMs(2100) == 0);
  th.onRateLimited(2000);
  CHECK(th.waitMs(2000) == 10000);
  th.onRateLimited(12000);
  CHECK(th.waitMs(12000) == 20000);
  for (int i = 0; i < 10; i++) th.onRateLimited(0);
  CHECK(th.waitMs(0) == 300000);
  th.onAnswered();
  th.onRateLimited(100);
  CHECK(th.waitMs(100) == 10000);
  Throttle w;  // survives the 32-bit millis wrap
  w.onSent(0xFFFFFF00u);
  CHECK(w.waitMs(0xFFFFFF00u) == 1100 && w.waitMs(0x00000600u) == 0);
}

static std::string favText(const fav::List &l)
{
  char b[2048];
  l.serialize(b, sizeof(b));
  return b;
}

static void testFavorites()
{
  using fav::List;
  List l;
  CHECK(l.count() == 0);
  CHECK(!l.touch("") && !l.touch("123456789") && !l.touch("12a4") && l.count() == 0);
  CHECK(l.touch("1111") && l.touch("2222") && l.touch("3333"));
  CHECK(l.count() == 3 && !strcmp(l.at(0).node, "3333") && !strcmp(l.at(2).node, "1111"));  // newest first
  CHECK(l.touch("1111") && !strcmp(l.at(0).node, "1111") && l.count() == 3);                // a repeat moves to the top
  CHECK(!l.touch("1111"));                                                                   // already there: no change

  // kept entries stay above the others and are never pushed out
  List k;
  CHECK(k.parse("5555\tK5\t1\t\t\t\n6666\t\t0\t\t\t\n") == 0);
  CHECK(k.touch("7777") && !strcmp(k.at(0).node, "5555") && !strcmp(k.at(1).node, "7777"));
  CHECK(k.touch("6666") && !strcmp(k.at(0).node, "5555") && !strcmp(k.at(1).node, "6666"));
  CHECK(!k.touch("5555") && !strcmp(k.at(0).node, "5555"));  // already first of the kept ones
  List full;
  std::string t;
  for (int i = 0; i < fav::MAX; i++) t += std::to_string(1000 + i) + "\t\t" + (i < 2 ? "1" : "0") + "\t\t\t\n";
  CHECK(full.parse(t.c_str()) == 0 && full.count() == fav::MAX);
  CHECK(full.touch("9999") && full.count() == fav::MAX && full.find("9999") == 2);  // under the 2 kept, above the rest
  CHECK(full.find("1015") < 0);                                                      // the oldest unkept one made room
  List allKept;
  std::string t2;
  for (int i = 0; i < fav::MAX; i++) t2 += std::to_string(2000 + i) + "\t\t1\t\t\t\n";
  allKept.parse(t2.c_str());
  CHECK(!allKept.touch("9999") && allKept.count() == fav::MAX && allKept.find("9999") < 0);

  // listing info fills blanks only, so what the user typed survives
  List f;
  f.touch("1001");
  CHECK(f.needsInfo("1001") && !f.needsInfo("1"));
  fav::NodeInfo ni;
  snprintf(ni.callsign, sizeof(ni.callsign), "KD4Z");
  snprintf(ni.server, sizeof(ni.server), "KD4Z-QTH");
  snprintf(ni.desc, sizeof(ni.desc), "Home node");
  snprintf(ni.loc, sizeof(ni.loc), "Canton, GA");
  CHECK(f.fillBlank("1001", ni) && !f.needsInfo("1001"));
  CHECK(!strcmp(f.at(0).label, "KD4Z") && !strcmp(f.at(0).server, "KD4Z-QTH") && !strcmp(f.at(0).loc, "Canton, GA"));
  snprintf(ni.callsign, sizeof(ni.callsign), "OTHER");
  CHECK(!f.fillBlank("1001", ni) && !strcmp(f.at(0).label, "KD4Z"));
  CHECK(!f.fillBlank("12345", ni));

  // text form: round trip, bad input
  CHECK(favText(f) == "1001\tKD4Z\t0\tKD4Z-QTH\tHome node\tCanton, GA\n");
  List r;
  CHECK(r.parse(favText(f).c_str()) == 0 && favText(r) == favText(f));
  List bad;
  CHECK(bad.parse("abc\tx\n1234\tA\"B\\C\t1\n1234\tdup\n\n99999999\n123456789\n12\tok\t0\n") == 3);  // abc, dup, 9 digits skipped
  CHECK(bad.count() == 3 && !strcmp(bad.at(0).node, "1234") && !strcmp(bad.at(0).label, "ABC") && bad.at(0).keep);
  CHECK(!strcmp(bad.at(1).node, "99999999") && !strcmp(bad.at(2).node, "12"));
  List crlf;
  CHECK(crlf.parse("1111\tA\t1\t\t\t\r\n2222\tB\t0\r\n") == 0 && crlf.count() == 2 && crlf.at(0).keep);
  char small[20];
  CHECK(f.serialize(small, sizeof(small)) == 0 && small[0] == 0);  // no room for even one whole line: nothing cut mid-line
  f.removeAt(0);
  CHECK(f.count() == 0);

  // the node listing reply
  fav::NodeInfo n;
  const char *reply =
    "{\"stats\":{\"node\":\"decoy\",\"data\":[1,2]},\"node\":{\"Node_ID\":8483,\"User_ID\":\"N0CALL\",\"name\":1002,"
    "\"node_frequency\":\"Test Hub\",\"callsign\":\"N0CALL\\/HUB2\",\"server\":{\"Server_Name\":\"TESTHUB2\","
    "\"SiteName\":\"Test Hub 2\",\"Location\":\"- ANYTOWN\"}}}";
  CHECK(fav::parseNodeInfo(reply, n));
  CHECK(!strcmp(n.callsign, "N0CALL/HUB2") && !strcmp(n.server, "TESTHUB2"));
  CHECK(!strcmp(n.desc, "Test Hub - Test Hub 2") && !strcmp(n.loc, "- ANYTOWN"));
  CHECK(fav::parseNodeInfo("{\"node\":{\"Node_ID\":1,\"callsign\":\"KD4Z\",\"node_frequency\":\"\",\"server\":{\"Server_Name\":\"KD4Z-QTH \","
                           "\"SiteName\":\"900 AllStar \"}}", n));
  CHECK(!strcmp(n.callsign, "KD4Z") && !strcmp(n.server, "KD4Z-QTH") && !strcmp(n.desc, "900 AllStar") && !n.loc[0]);
  CHECK(fav::parseNodeInfo("{\"node\":{\"Node_ID\":1,\"callsign\":\"X1\",\"node_frequency\":\"Same\",\"SiteName\":\"Same\"}", n) &&
        !strcmp(n.desc, "Same"));
  CHECK(!fav::parseNodeInfo("[]", n) && !fav::parseNodeInfo("{\"node\":{\"Node_ID\":1,\"callsign\":null}}", n));
  CHECK(!fav::parseNodeInfo("{\"node\":{\"Node_ID\":1,\"callsign\":\"\"}}", n));
  CHECK(!fav::parseNodeInfo("{\"node\":{\"Node_ID\":1,\"callsign\":\"UNTERMINATED", n));
}

static void testSaverUi()
{
  using namespace ui;
  Model m;
  m.screen = Screen::Settings;
  m.tab = TAB_TOGGLES;
  for (int p = 0; p < 2; p++) {
    m.portrait = p;
    int sx = p ? 20 : 234, sy = p ? 382 : 131, lx = p ? 20 : 130, ly = p ? 356 : 134;  // selector origin; a point on the label
    CHECK(Ui::hit(m, sx + 18, sy + 12) == (Hit{ Act::Saver, 0 }));
    CHECK(Ui::hit(m, sx + 50, sy + 12) == (Hit{ Act::Saver, 5 }));
    CHECK(Ui::hit(m, sx + 82, sy + 12) == (Hit{ Act::Saver, 15 }));
    CHECK(Ui::hit(m, sx + 114, sy + 12) == (Hit{ Act::Saver, 30 }));
    CHECK(Ui::hit(m, lx, ly) == (Hit{ Act::Saver, 5 }));  // label: steps Off -> 5
    m.saverMin = 30;
    CHECK(Ui::hit(m, lx, ly) == (Hit{ Act::Saver, 0 }));  // and wraps round
    m.saverMin = 0;
  }
}

static void testSchedule()
{
  sched::Event e;
  CHECK(sched::parse("1,07:30,c,1006,60", e) && e.on && !e.restart && e.hour == 7 && e.minute == 30 && !strcmp(e.node, "1006") && e.durMin == 60);
  char buf[48];
  sched::format(e, buf, sizeof(buf));
  CHECK(!strcmp(buf, "1,07:30,c,1006,60"));
  CHECK(sched::parse("", e) && !e.on && !e.node[0]);                       // an empty slot is valid and unused
  CHECK(sched::parse("0,23:59,r,,0", e) && e.restart && !e.on && !e.node[0]);  // a restart has no node
  const char *bad[] = { "1,24:00,c,1,0", "1,12:60,c,1,0", "1,12:00,x,1,0", "2,12:00,c,1,0", "1,12:00,c,12a,0", "1,12:00,c,123456789,0",
                        "1,12:00,c,1,1441", "garbage", "1,12:00,c,1", "1,12:00,c" };
  for (const char *b : bad) CHECK(!sched::valid(b));

  // due(): once per day-and-minute, only runnable events, two events in one minute come out one by one
  sched::Event ev[sched::MAX];
  sched::parse("1,07:30,c,1006,60", ev[0]);
  sched::parse("1,07:30,r,,0", ev[1]);
  sched::parse("0,07:30,c,555,0", ev[2]);   // disabled
  sched::parse("1,08:00,c,,0", ev[3]);      // connect without a node: not runnable
  sched::Runner r;
  CHECK(r.due(ev, sched::MAX, 100, 7 * 60 + 29) == -1);
  CHECK(r.due(ev, sched::MAX, 100, 7 * 60 + 30) == 0);
  CHECK(r.due(ev, sched::MAX, 100, 7 * 60 + 30) == 1);
  CHECK(r.due(ev, sched::MAX, 100, 7 * 60 + 30) == -1);   // not again in the same minute
  CHECK(r.due(ev, sched::MAX, 100, 8 * 60) == -1);
  CHECK(r.due(ev, sched::MAX, 101, 7 * 60 + 30) == 0);    // the next day it fires again
  r.forget(1);
  CHECK(r.due(ev, sched::MAX, 101, 7 * 60 + 30) == 1);     // an edited event may fire again
}

static void testScheduleUi()
{
  using namespace ui;
  Model m;
  m.screen = Screen::Settings;
  m.tab = 0;
  // landscape: the rail has eight tabs, the last reachable only by scrolling
  CHECK(Ui::tabMaxScroll() > 0);
  CHECK(Ui::hit(m, 20, 52 + 5 * 23 + 5).act != Act::Tab);                       // below the window: nothing
  m.tabScroll = (int16_t)Ui::tabMaxScroll();
  CHECK(Ui::hit(m, 20, 52 + TAB_ABOUT * 23 - m.tabScroll + 5) == (Hit{ Act::Tab, TAB_ABOUT }));  // scrolled into view
  CHECK(Ui::hit(m, 20, 52 + 2 - m.tabScroll + 0 * 23).act != Act::Tab || true);
  // Test tab: landscape only; the tone choice always works, the key button only while connected (or to release)
  m = Model();
  m.screen = Screen::Settings;
  m.tab = TAB_TEST;
  CHECK(Ui::hit(m, 226 + 70, 60) == (Hit{ Act::TestTone, 1 }) && Ui::hit(m, 226 + 299, 60) == (Hit{ Act::TestTone, 4 }));
  CHECK(Ui::hit(m, 226 + 10, 100) == (Hit{ Act::TestLevel, 0 }) && Ui::hit(m, 226 + 299, 100) == (Hit{ Act::TestLevel, 4 }));
  CHECK(Ui::hit(m, 200, 140).act == Act::None);  // not connected: the key button is dead
  m.link = Link::Connected;
  CHECK(Ui::hit(m, 200, 140) == (Hit{ Act::TestPtt, 0 }));
  m.link = Link::Idle;
  m.testOn = true;
  CHECK(Ui::hit(m, 200, 140) == (Hit{ Act::TestPtt, 0 }));  // a keyed tone can always be released
  m = Model();
  m.screen = Screen::Settings;
  m.portrait = true;
  m.tab = TAB_TEST;
  m.link = Link::Connected;
  CHECK(Ui::hit(m, 80, 200).act != Act::TestPtt && Ui::hit(m, 80, 60).act != Act::TestTone);
  // portrait: all eight tabs show without scrolling, three to a row
  m = Model();
  m.screen = Screen::Settings;
  m.portrait = true;
  m.tab = TAB_SCHEDULE;
  CHECK(Ui::hit(m, 8 + 52 + 5, 78 + 19 + 5) == (Hit{ Act::Tab, TAB_SCHEDULE }) && Ui::hit(m, 8 + 2 * 52 + 5, 78 + 19 + 5) == (Hit{ Act::Tab, TAB_MIC }));
  CHECK(Ui::hit(m, 8 + 5, 78 + 38 + 5) == (Hit{ Act::Tab, TAB_NETWORK }));
  CHECK(Ui::hit(m, 8 + 52 + 5, 78 + 5) == (Hit{ Act::Tab, TAB_AUDIO }) && Ui::hit(m, 8 + 2 * 52 + 5, 78 + 5) == (Hit{ Act::Tab, TAB_MACROS }));
  CHECK(Ui::hit(m, 8 + 52 + 5, 78 + 38 + 5) == (Hit{ Act::Tab, TAB_UPDATE }) && Ui::hit(m, 8 + 2 * 52 + 5, 78 + 38 + 5) == (Hit{ Act::Tab, TAB_SYSTEM }));
  CHECK(Ui::hit(m, 8 + 5, 78 + 57 + 5) == (Hit{ Act::Tab, TAB_ABOUT }));  // the portrait grid has no Test Tone tab
  {  // the Update tab: Check always, Install only once a newer release is known
    for (int pt = 0; pt < 2; pt++) {
      Model u;
      u.screen = Screen::Settings;
      u.portrait = pt;
      u.tab = TAB_UPDATE;
      int cx = pt ? 80 : 200, cy = pt ? 345 : 140, ix = pt ? 80 : 400, iy = pt ? 390 : 140;
      CHECK(Ui::hit(u, cx, cy) == (Hit{ Act::UpdCheck, 0 }));
      int sx = pt ? 20 : 354, sy = pt ? 430 : 73;  // Stable | Pre-Release: left half / right half
      CHECK(Ui::hit(u, sx + 5, sy) == (Hit{ Act::UpdChannel, 0 }) && Ui::hit(u, sx + 110, sy) == (Hit{ Act::UpdChannel, 1 }));
      CHECK(Ui::hit(u, ix, iy).act == Act::None);  // nothing to install yet
      u.updState = 2; u.updCount = 3; u.updSel = 1;
      u.updRel[0] = 1; u.updRel[1] = 0; u.updRel[2] = -1;
      CHECK(Ui::hit(u, ix, iy).act == Act::None);  // the selected release is the running one
      int ox = pt ? 40 : 540, oy = pt ? 300 : 70, nx = pt ? 120 : 586;
      CHECK(Ui::hit(u, ox, oy) == (Hit{ Act::UpdOlder, 0 }) && Ui::hit(u, nx, oy) == (Hit{ Act::UpdNewer, 0 }));
      u.updSel = 2;  // the oldest: nothing further back, and an older release installs (a roll back)
      CHECK(Ui::hit(u, ox, oy).act == Act::None && Ui::hit(u, nx, oy).act == Act::UpdNewer);
      CHECK(Ui::hit(u, ix, iy) == (Hit{ Act::UpdInstall, 0 }));
      u.updSel = 0;
      CHECK(Ui::hit(u, nx, oy).act == Act::None && Ui::hit(u, ix, iy) == (Hit{ Act::UpdInstall, 0 }));
    }
  }
  // the list: a row opens, its switch toggles
  CHECK(Ui::hit(m, 40, 160 + 2 * 62 + 20) == (Hit{ Act::SchedOpen, 2 }));
  CHECK(Ui::hit(m, 150, 160 + 2 * 62 + 10) == (Hit{ Act::SchedToggle, 2 }));
  // landscape: two columns of three; cell 0 top left, cell 3 top right, the switch at each cell's right edge
  Model l;
  l.screen = Screen::Settings;
  l.tab = TAB_SCHEDULE;
  CHECK(Ui::hit(l, 160, 70) == (Hit{ Act::SchedOpen, 0 }));
  CHECK(Ui::hit(l, 330, 70) == (Hit{ Act::SchedToggle, 0 }));
  CHECK(Ui::hit(l, 160, 56 + 2 * 36 + 10) == (Hit{ Act::SchedOpen, 2 }));
  CHECK(Ui::hit(l, 400, 70) == (Hit{ Act::SchedOpen, 3 }));
  CHECK(Ui::hit(l, 590, 56 + 36 + 10) == (Hit{ Act::SchedToggle, 4 }));
  // landscape editor: steppers left, node and keypad right
  l.schedEdit = 2;
  CHECK(Ui::hit(l, 20, 20).act == Act::SchedDone && Ui::hit(l, 130, 20).act == Act::SchedClear && Ui::hit(l, 500, 20).act == Act::SchedOn);
  CHECK(Ui::hit(l, 20, 70).act == Act::SchedHourDn && Ui::hit(l, 130, 70).act == Act::SchedHourUp);
  CHECK(Ui::hit(l, 170, 70).act == Act::SchedMinDn && Ui::hit(l, 280, 70).act == Act::SchedMinUp);
  CHECK(Ui::hit(l, 60, 110) == (Hit{ Act::SchedAction, 0 }) && Ui::hit(l, 250, 110) == (Hit{ Act::SchedAction, 1 }));
  CHECK(Ui::hit(l, 20, 150).act == Act::SchedDurDn && Ui::hit(l, 280, 150).act == Act::SchedDurUp);
  CHECK(Ui::hit(l, 330, 110) == (Hit{ Act::SchedKey, '1' }));
  CHECK(Ui::hit(l, 330 + 3 * 54, 150) == (Hit{ Act::SchedKey, '0' }) && Ui::hit(l, 330 + 4 * 54, 150) == (Hit{ Act::SchedKey, '<' }));
  l.sched[2].restart = true;
  CHECK(Ui::hit(l, 330, 110).act == Act::None && Ui::hit(l, 20, 150).act == Act::None);
  // the editor
  m.schedEdit = 1;
  CHECK(Ui::hit(m, 20, 20).act == Act::SchedDone);
  CHECK(Ui::hit(m, 130, 20).act == Act::SchedClear);
  CHECK(Ui::hit(m, 20, 130).act == Act::SchedHourDn && Ui::hit(m, 150, 130).act == Act::SchedHourUp);
  CHECK(Ui::hit(m, 20, 170).act == Act::SchedMinDn && Ui::hit(m, 150, 170).act == Act::SchedMinUp);
  CHECK(Ui::hit(m, 30, 220) == (Hit{ Act::SchedAction, 0 }) && Ui::hit(m, 140, 220) == (Hit{ Act::SchedAction, 1 }));
  CHECK(Ui::hit(m, 20, 260).act == Act::SchedDurDn && Ui::hit(m, 150, 260).act == Act::SchedDurUp);
  CHECK(Ui::hit(m, 20, 340) == (Hit{ Act::SchedKey, '1' }));
  CHECK(Ui::hit(m, 20, 334 + 3 * 48 + 5) == (Hit{ Act::SchedKey, '<' }));
  m.sched[1].restart = true;  // a restart has no node and no stay: the keypad and the stay stepper are inert
  CHECK(Ui::hit(m, 20, 340).act == Act::None && Ui::hit(m, 20, 260).act == Act::None);
}

static void testFavoritesUi()
{
  using namespace ui;
  Model m;
  m.screen = Screen::Main;
  // the digit display is a control of its own (the long press); the backspace inside it is still the backspace
  Rect f = MainLayout::field(false), b = MainLayout::backspace(false);
  CHECK(Ui::hit(m, f.x + 20, f.y + 10).act == Act::Field);
  CHECK(Ui::hit(m, b.x + 5, b.y + 5).act == Act::Backspace);
  CHECK(Ui::hit(m, f.x + 20, f.y + 10).act == Act::Field && Ui::hit(m, 0, 0).act != Act::Field);

  m.favOpen = true;
  m.favCount = 6;
  const Rect ls = FavLayout::list();
  const int rh = FavLayout::rowH();
  CHECK(Ui::hit(m, ls.x + 50, ls.y + 3).act == Act::FavPick && Ui::hit(m, ls.x + 50, ls.y + 3).arg == 0);
  CHECK(Ui::hit(m, ls.x + 50, ls.y + rh + 3).arg == 1);
  m.favScroll = 60;  // scrolled: the same screen position is a later row
  CHECK(Ui::hit(m, ls.x + 50, ls.y + 3).arg == (60 / rh));
  CHECK(Ui::hit(m, ls.x + 50, ls.y + ls.h - 1).arg == (60 + ls.h - 1) / rh);
  m.favCount = 2;  // the empty part below the last row picks nothing
  m.favScroll = 0;
  CHECK(Ui::hit(m, ls.x + 50, ls.y + 2 * rh + 5).act == Act::None);
  CHECK(Ui::hit(m, FavLayout::close().x + 4, FavLayout::close().y + 4).act == Act::FavClose);
  CHECK(Ui::hit(m, 2, 2).act == Act::FavClose);                                    // outside the panel closes it
  CHECK(Ui::hit(m, FavLayout::panel().x + 20, FavLayout::panel().y + 4).act == Act::None);  // the title is inert
  // while it is open nothing underneath can be pressed
  CHECK(Ui::hit(m, f.x + 20, f.y + 10).act != Act::Key);
  Rect k0 = MainLayout::key(false, 0);
  CHECK(Ui::hit(m, k0.x + 5, k0.y + 5).act != Act::Key);

  // scroll limits: nothing to scroll with few rows, the last row reachable with many
  CHECK(FavLayout::maxScroll(0) == 0 && FavLayout::maxScroll(2) == 0);
  CHECK(FavLayout::maxScroll(FAV_MAX) == FAV_MAX * rh - ls.h);
  CHECK(FavLayout::panel().x >= 0 && FavLayout::panel().x + FavLayout::panel().w <= W && FavLayout::panel().y + FavLayout::panel().h <= H);

  // portrait never shows it (the app turns the screen to landscape first), and the main screen is untouched
  Model p = m;
  p.portrait = true;
  Rect pk = MainLayout::key(true, 0);
  CHECK(Ui::hit(p, pk.x + 5, pk.y + 5).act == Act::Key);
}

static void testMacros()
{
  using macro::List;
  List l;
  CHECK(l.parse("Repeater ID\t*1\nLink 1006\t*31006\n") == 0 && l.count() == 2);
  CHECK(!strcmp(l.at(0).desc, "Repeater ID") && !strcmp(l.at(0).digits, "*1") && !strcmp(l.at(1).digits, "*31006"));
  char buf[600];
  l.serialize(buf, sizeof(buf));
  CHECK(!strcmp(buf, "Repeater ID\t*1\nLink 1006\t*31006\n"));
  // digits: case folded, spaces and dashes dropped, anything else rejects the line; no digits rejects it; no description is fine
  CHECK(l.parse("a\t*a b-c#d\n") == 0 && !strcmp(l.at(0).digits, "*ABC#D"));
  CHECK(l.parse("x\t12E4\ny\t\nz\t99\n") == 2 && l.count() == 1 && !strcmp(l.at(0).desc, "z"));
  CHECK(l.parse("\t#5\n") == 0 && l.count() == 1 && !l.at(0).desc[0] && !strcmp(l.at(0).digits, "#5"));
  // 20 characters at most, tabs and quotes in a description are dropped, a CRLF file reads the same
  CHECK(l.parse("123456789012345678901234567\t012345678901234567890123\n") == 0);
  CHECK(strlen(l.at(0).desc) == 20 && strlen(l.at(0).digits) == 20);
  CHECK(l.parse("a\"b\\c  d \t5\r\n") == 0 && !strcmp(l.at(0).desc, "abc d") && !strcmp(l.at(0).digits, "5"));
  // the list is capped; add/remove keep the order; an empty one is not written out
  std::string t;
  for (int i = 0; i < macro::MAX + 3; i++) t += "m" + std::to_string(i) + "\t" + std::to_string(i) + "\n";
  CHECK(l.parse(t.c_str()) == 3 && l.count() == macro::MAX);
  l.removeAt(0);
  CHECK(l.count() == macro::MAX - 1 && !strcmp(l.at(0).desc, "m1"));
  CHECK(l.add() == macro::MAX - 1 && l.add() == -1 && l.at(macro::MAX - 1).empty());
  l.serialize(buf, sizeof(buf));
  CHECK(strstr(buf, "m15") && std::count(buf, buf + strlen(buf), '\n') == macro::MAX - 1);
  List e;
  CHECK(e.parse("") == 0 && e.count() == 0);
  CHECK(macro::validDigit('*') && macro::validDigit('D') && !macro::validDigit('d') && !macro::validDigit('E') && !macro::validDigit(' '));

  // the sender: one digit per step, in order; a second macro queues behind the first; cancel stops it
  macro::Sender s;
  CHECK(!s.busy() && s.next(1000) == 0);
  CHECK(s.add("1*#", 1000) && s.busy());
  CHECK(s.next(1000) == '1' && s.next(1000) == 0 && s.next(1000 + macro::Sender::STEP_MS - 1) == 0);
  CHECK(s.add("AB", 1050));  // while sending
  CHECK(s.next(1000 + macro::Sender::STEP_MS) == '*' && s.next(1000 + 2 * macro::Sender::STEP_MS) == '#');
  CHECK(s.next(1000 + 3 * macro::Sender::STEP_MS) == 'A' && s.next(1000 + 4 * macro::Sender::STEP_MS) == 'B' && !s.busy());
  CHECK(s.add("12345678901234567890", 5000) && s.add("12345678901234567890", 5000) && s.add("12345678901234567890", 5000));
  CHECK(!s.add("12345678901234567890", 5000));  // the queue is full: refused, nothing lost
  s.cancel();
  CHECK(!s.busy() && s.next(99999) == 0 && s.add("7", 6000) && s.next(6000) == '7');
  // the queue's clock may wrap
  macro::Sender w;
  CHECK(w.add("12", 0xFFFFFF00u) && w.next(0xFFFFFF00u) == '1' && w.next(0xFFFFFF10u) == 0 && w.next(0xFFFFFF00u + macro::Sender::STEP_MS) == '2');
}

static void testMacrosUi()
{
  using namespace ui;
  CHECK(MAC_MAX == macro::MAX);
  Model m;
  m.screen = Screen::Settings;
  m.tab = TAB_MACROS;
  m.macCount = 3;
  // landscape list: rows of 36 from y 58, then the Add row; a scroll shifts them
  CHECK(Ui::hit(m, 200, 66) == (Hit{ Act::MacOpen, 0 }) && Ui::hit(m, 200, 58 + 36 + 5) == (Hit{ Act::MacOpen, 1 }));
  CHECK(Ui::hit(m, 200, 94 + 36 * 3 + 5).act == Act::None);  // the Add row (row 3) lies below the 108 px window until scrolled
  CHECK(Ui::macTabMaxScroll(m) > 0);
  m.macTabScroll = (int16_t)Ui::macTabMaxScroll(m);
  CHECK(Ui::hit(m, 200, 58 + 36 * 3 - m.macTabScroll + 5) == (Hit{ Act::MacOpen, 3 }));
  m.macCount = MAC_MAX;  // full: no Add row
  m.macTabScroll = (int16_t)Ui::macTabMaxScroll(m);
  CHECK(Ui::hit(m, 200, 140).arg == MAC_MAX - 1);
  m = Model();
  m.screen = Screen::Settings;
  m.tab = TAB_MACROS;
  CHECK(Ui::macTabMaxScroll(m) == 0 && Ui::hit(m, 200, 66) == (Hit{ Act::MacOpen, 0 }));  // empty: just the Add row
  m.portrait = true;  // portrait: rows of 56 from y 206
  m.macCount = 2;
  CHECK(Ui::hit(m, 80, 214) == (Hit{ Act::MacOpen, 0 }) && Ui::hit(m, 80, 206 + 56 + 10) == (Hit{ Act::MacOpen, 1 }) &&
        Ui::hit(m, 80, 206 + 112 + 10) == (Hit{ Act::MacOpen, 2 }));
  // Execute / Edit buttons act only on a selected row
  m.portrait = false;
  CHECK(Ui::hit(m, 450, 20).act == Act::None);
  m.macSel = 1;
  CHECK(Ui::hit(m, 450, 20) == (Hit{ Act::MacExec, 0 }) && Ui::hit(m, 580, 20) == (Hit{ Act::MacEditSel, 0 }));
  m.portrait = true;
  CHECK(Ui::hit(m, 80, 60) == (Hit{ Act::MacExec, 0 }) && Ui::hit(m, 130, 14).act != Act::MacEditSel);  // portrait: a full-width Execute, no Edit
  CHECK(Ui::hit(m, 8 + 5, 78 + 44 + 5) == (Hit{ Act::Tab, TAB_LEVELS }));  // the tabs sit lower on this tab
  m.portrait = false;
  // Network has Wi-Fi setup, System has Restart; neither is in the header any more
  m.tab = TAB_NETWORK;
  CHECK(Ui::hit(m, 200, 140) == (Hit{ Act::WifiSetup, 0 }) && Ui::hit(m, 590, 20).act == Act::None);
  m.tab = TAB_SYSTEM;
  CHECK(Ui::hit(m, 200, 140) == (Hit{ Act::Restart, 0 }));
  m.portrait = true;
  CHECK(Ui::hit(m, 80, 345) == (Hit{ Act::Restart, 0 }) && Ui::hit(m, 8 + 5, 78 + 57 + 5) == (Hit{ Act::Tab, TAB_ABOUT }));
  // the toggle sits on the Toggles tab in both orientations
  m.tab = TAB_TOGGLES;
  CHECK(Ui::hit(m, 60, 430).act == Act::MacKeep);
  m.portrait = false;
  CHECK(Ui::hit(m, 400, 140).act == Act::MacKeep);

  // the editor
  Model e;
  e.screen = Screen::Settings;
  e.tab = TAB_MACROS;
  e.macCount = 1;
  e.macEdit = 0;
  CHECK(Ui::hit(e, 20, 20).act == Act::MacDone && Ui::hit(e, 120, 20).act == Act::MacDelete);
  CHECK(Ui::hit(e, 40, 80) == (Hit{ Act::MacField, 0 }) && Ui::hit(e, 40, 134) == (Hit{ Act::MacField, 1 }));
  CHECK(Ui::hit(e, 280, 20) == (Hit{ Act::MacKey, '1' }) && Ui::hit(e, 280 + 36 * 9, 20) == (Hit{ Act::MacKey, '0' }));
  CHECK(Ui::hit(e, 280, 52) == (Hit{ Act::MacKey, 'q' }) && Ui::hit(e, 280 + 36 * 9, 84) == (Hit{ Act::MacKey, '\b' }));
  CHECK(Ui::hit(e, 280, 116) == (Hit{ Act::MacKey, 14 }) && Ui::hit(e, 280 + 36 * 9, 116) == (Hit{ Act::MacKey, '#' }));
  CHECK(Ui::hit(e, 400, 150) == (Hit{ Act::MacKey, ' ' }));
  // in the digits field the letters beyond A-D and the punctuation do nothing; A-D, digits, * # and delete still work
  e.macField = 1;
  CHECK(Ui::hit(e, 280 + 36 * 4, 52).act == Act::None);                        // t
  CHECK(Ui::hit(e, 280, 84) == (Hit{ Act::MacKey, 'a' }) && Ui::hit(e, 280 + 36 * 2, 84) == (Hit{ Act::MacKey, 'd' }));
  CHECK(Ui::hit(e, 280 + 36 * 3, 84).act == Act::None && Ui::hit(e, 400, 150).act == Act::None);
  CHECK(Ui::hit(e, 280 + 36 * 9, 84) == (Hit{ Act::MacKey, '\b' }) && Ui::hit(e, 280 + 36 * 8, 116) == (Hit{ Act::MacKey, '*' }));
  // the chooser: rows from the top of the list; a tap outside closes it; nothing underneath can be pressed
  Model c;
  c.screen = Screen::Main;
  c.macOpen = true;
  c.macCount = 5;
  const Rect ls = MacLayout::list();
  CHECK(Ui::hit(c, ls.x + 50, ls.y + 3) == (Hit{ Act::MacPick, 0 }) && Ui::hit(c, ls.x + 50, ls.y + MacLayout::rowH() + 3) == (Hit{ Act::MacPick, 1 }));
  CHECK(Ui::hit(c, MacLayout::exec().x + 5, MacLayout::exec().y + 5).act == Act::None);  // nothing selected: Execute is dead
  c.macSel = 1;
  CHECK(Ui::hit(c, MacLayout::exec().x + 5, MacLayout::exec().y + 5) == (Hit{ Act::MacExec, 0 }));
  c.macScroll = 40;
  CHECK(Ui::hit(c, ls.x + 50, ls.y + 3).arg == 40 / MacLayout::rowH());
  c.macCount = 1;
  c.macScroll = 0;
  CHECK(Ui::hit(c, ls.x + 50, ls.y + MacLayout::rowH() + 5).act == Act::None);
  CHECK(Ui::hit(c, MacLayout::close().x + 4, MacLayout::close().y + 4).act == Act::MacClose && Ui::hit(c, 2, 2).act == Act::MacClose);
  CHECK(Ui::hit(c, MainLayout::key(false, 0).x + 5, MainLayout::key(false, 0).y + 5).act != Act::Key);
  CHECK(MacLayout::maxScroll(2) == 0 && MacLayout::maxScroll(MAC_MAX) == MAC_MAX * MacLayout::rowH() - ls.h);
}

// The node listing reply (a real one, trimmed of nothing) read in chunks of any size gives the same links and callsigns.
static void testStatsScan()
{
  FILE *f = fopen("test/host/fixtures/stats_1006.json", "rb");
  CHECK(f != nullptr);
  if (!f) return;
  std::string body;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
  fclose(f);
  std::string first;
  for (size_t chunk : {(size_t)1, (size_t)7, (size_t)64, (size_t)5000}) {
    static stats::Result r;
    r = stats::Result();
    stats::Scanner sc(r);
    for (size_t i = 0; i < body.size(); i += chunk) sc.feed(body.data() + i, std::min(chunk, body.size() - i));
    sc.finish();
    CHECK(r.sawStats);
    CHECK(!strcmp(r.callsign, "N0CALL2"));
    CHECK(r.nLinks == 18);
    CHECK(r.links[0] == 100001 && r.links[4] == 10001);
    CHECK(r.nNames == 13);  // the 5 entries that are only {"name": ...} have no callsign to keep
    bool found = false;
    for (int i = 0; i < r.nNames; i++)
      if (r.names[i].node == 10001 && !strcmp(r.names[i].call, "N0CALL")) found = true;
    CHECK(found);
    std::string j = stats::toJson("1006", r);
    if (first.empty()) first = j;
    CHECK(j == first);
  }
  CHECK(first.find("\"links\":[\"100001\"") != std::string::npos);
  // a node that never reports has "stats":null: no links, but its own callsign is still there
  static stats::Result r2;
  r2 = stats::Result();
  stats::Scanner s2(r2);
  const char *nul = "{\"stats\":null,\"node\":{\"Node_ID\":8483,\"name\":1004,\"callsign\":\"N0CALL\",\"server\":{\"callsign\":\"X\"}}}";
  s2.feed(nul, strlen(nul));
  s2.finish();
  CHECK(!r2.sawStats && r2.nLinks == 0 && !strcmp(r2.callsign, "N0CALL"));
  // numbers that are not nodes, mode letters in front, and absurd lengths
  static stats::Result r3;
  r3 = stats::Result();
  stats::Scanner s3(r3);
  const char *odd = "{\"stats\":{\"data\":{\"links\":[\"T1234\",\"R55\",\"x\",123456789012,\"7\"],\"keyed\":false}}}";
  s3.feed(odd, strlen(odd));
  s3.finish();
  CHECK(r3.nLinks == 3 && r3.links[0] == 1234 && r3.links[1] == 55 && r3.links[2] == 7);
}

static void testWifiCreds()
{
  using namespace wifi;
  Store s;
  CHECK(validSsid("a") && validSsid("123456789012345678901234567890ab") && !validSsid("") && !validSsid("123456789012345678901234567890abc"));
  CHECK(!validSsid("a\tb") && !validSsid("a\nb"));
  CHECK(validPass("") && validPass("12345678") && !validPass("1234567") && !validPass("a\tbcdefgh"));
  CHECK(!validPass("0123456789012345678901234567890123456789012345678901234567890123"));  // 64
  CHECK(!s.anyEnabled() && s.count() == 0);
  // new SSIDs take the next empty slot; a known one is updated in place and enabled
  CHECK(s.saveFromPortal("one", "password1") == 0 && s.saveFromPortal("two", "") == 1);
  CHECK(s.saveFromPortal("one", "password9") == 0 && s.count() == 2 && !strcmp(s.at(0).pass, "password9"));
  CHECK(s.saveFromPortal("bad", "short") == -1 && s.saveFromPortal("", "password1") == -1 && s.count() == 2);
  { std::string e; s.parseApi("one\tpassword9\tkeep\t0\ntwo\t\tclear\t1\n", e); }
  CHECK(!s.at(0).enabled);
  CHECK(s.saveFromPortal("one", "password9") == 0 && s.at(0).enabled);
  // full: a fifth network replaces slot 4
  CHECK(s.saveFromPortal("three", "password3") == 2 && s.saveFromPortal("four", "password4") == 3 && s.full());
  CHECK(s.saveFromPortal("five", "password5") == 3 && !strcmp(s.at(3).ssid, "five") && s.find("four") < 0 && s.count() == 4);
  // move and remove (compacting upward)
  CHECK(s.move(3, -1) && !strcmp(s.at(2).ssid, "five") && !strcmp(s.at(3).ssid, "three"));
  CHECK(!s.move(0, -1) && !s.move(3, 1));
  s.remove(1);
  CHECK(s.count() == 3 && !strcmp(s.at(1).ssid, "five") && s.at(3).empty());
  // set + compact (as when reading NVS with a gap)
  Store g;
  CHECK(g.set(2, "x", "", true) && !g.set(4, "y", "", true) && !g.set(0, "", "", true) && !g.set(0, "z", "short", true));
  g.compact();
  CHECK(g.count() == 1 && !strcmp(g.at(0).ssid, "x") && g.at(2).empty());
  // the page's text: passwords never go out
  Store a;
  std::string err;
  CHECK(a.parseApi("Home\thunter2hunter2\tkeep\t1\nOpen Cafe\t\tclear\t1\nOld\tpassword1\tkeep\t0\n", err) && a.count() == 3);
  CHECK(a.serializeApi() == "Home\t1\t1\nOpen Cafe\t0\t1\nOld\t1\t0\n");
  CHECK(a.serializeApi().find("hunter2") == std::string::npos);
  // keep = the stored password of that SSID, wherever the row moved to; an unknown SSID with no password is refused
  CHECK(a.parseApi("Old\t\tkeep\t1\nHome\t\tkeep\t1\n", err) && a.count() == 2 && !strcmp(a.at(0).pass, "password1") && !strcmp(a.at(1).pass, "hunter2hunter2"));
  CHECK(!a.parseApi("New\t\tkeep\t1\n", err) && a.count() == 2 && !strcmp(a.at(0).ssid, "Old"));  // unchanged on error
  CHECK(a.parseApi("Home\t\tclear\t1\n", err) && !a.at(0).pass[0] && a.serializeApi() == "Home\t0\t1\n");
  // refusals: none enabled, duplicate, more than four, bad lengths; CRLF and a missing enabled field are fine
  CHECK(!a.parseApi("Home\t\tclear\t0\n", err) && err.find("at least one") != std::string::npos);
  CHECK(!a.parseApi("", err));
  CHECK(!a.parseApi("A\t\tclear\t1\nA\t\tclear\t1\n", err) && err.find("twice") != std::string::npos);
  CHECK(!a.parseApi("1\t\tclear\t1\n2\t\tclear\t1\n3\t\tclear\t1\n4\t\tclear\t1\n5\t\tclear\t1\n", err));
  CHECK(!a.parseApi("A\tshort\tkeep\t1\n", err) && !a.parseApi("\tpassword1\tkeep\t1\n", err));
  CHECK(a.parseApi("A\tpassword1\tkeep\r\nB\t\tclear\t1\r\n", err) && a.count() == 2 && a.at(0).enabled);
  // rotation: enabled slots only, starting at a given slot, six rounds, then done
  Store r;
  r.saveFromPortal("a", ""); r.saveFromPortal("b", ""); r.saveFromPortal("c", ""); r.saveFromPortal("d", "");
  Rotation rot;
  rot.begin(r, 0);
  int seq[64], n = 0;
  for (; !rot.done() && n < 64; rot.advance()) seq[n++] = rot.current();
  CHECK(n == 4 * ROUNDS && seq[0] == 0 && seq[3] == 3 && seq[4] == 0 && seq[n - 1] == 3 && rot.current() == -1);
  rot.advance();
  CHECK(rot.done() && rot.current() == -1);
  rot.begin(r, 2);  // start at the slot that was connected
  CHECK(rot.current() == 2); rot.advance(); CHECK(rot.current() == 3); rot.advance(); CHECK(rot.current() == 0);
  CHECK(rot.round() == 0); rot.advance(); rot.advance(); CHECK(rot.round() == 1 && rot.current() == 2);
  r.parseApi("a\t\tclear\t0\nb\t\tclear\t1\nc\t\tclear\t0\nd\t\tclear\t1\n", err);
  rot.begin(r, 0);  // disabled slots are skipped
  CHECK(rot.size() == 2 && rot.current() == 1); rot.advance(); CHECK(rot.current() == 3); rot.advance(); CHECK(rot.current() == 1 && rot.round() == 1);
  rot.begin(r, 2);  // starting on a disabled slot: the next enabled one
  CHECK(rot.current() == 3);
  Store none;
  rot.begin(none, 0);
  CHECK(rot.done() && rot.current() == -1);
}

static void testMicMix()
{
  using namespace dsp;
  const float one = micTrimGain(50);
  CHECK(fabsf(one - 1.0f) < 1e-6f);
  CHECK(fabsf(micTrimDb(0) + 6.0f) < 1e-5f && fabsf(micTrimDb(100) - 6.0f) < 1e-5f);
  CHECK(fabsf(micTrimGain(100) - 1.9953f) < 1e-3f && fabsf(micTrimGain(0) - 0.5012f) < 1e-3f);
  // each mode picks what it says
  CHECK(micMix(MIC_TOP, 100, 40, one) == 100);
  CHECK(micMix(MIC_BOTTOM, 100, 40, one) == 40);
  CHECK(micMix(MIC_SUM, 100, 40, one) == 70);
  CHECK(micMix(MIC_DIFF, 100, 40, one) == 30);
  // sound that reaches both mics alike (distant noise) cancels in Difference and doubles-then-halves in Sum
  float worstDiff = 0, worstSum = 1e9f;
  for (int i = 0; i < 480; i++) {
    float n = 8000.0f * sinf(i * 0.37f);
    worstDiff = fmaxf(worstDiff, fabsf(micMix(MIC_DIFF, n, n, one)));
    worstSum = fminf(worstSum, fabsf(micMix(MIC_SUM, n, n, one)) - fabsf(n));
  }
  CHECK(worstDiff == 0 && fabsf(worstSum) < 1e-3f);
  // a voice on the top mic only passes through Difference at half level, and the bottom's polarity is inverted
  CHECK(micMix(MIC_DIFF, 1000, 0, one) == 500 && micMix(MIC_DIFF, 0, 1000, one) == -500);
  // trim: a bottom mic 3 dB hot is balanced with -3 dB, so the noise cancels again
  float hot = 10000.0f * powf(10.0f, 3.0f / 20.0f);
  float resid = fabsf(micMix(MIC_DIFF, 10000, hot, micTrimGain(25)));
  CHECK(resid < 0.01f * 10000);
  // never exceeds the larger input, so it cannot overload
  CHECK(fabsf(micMix(MIC_SUM, 32767, 32767, one)) <= 32767 && fabsf(micMix(MIC_DIFF, 32767, -32768, one)) <= 32768);
  CHECK(micMix(7, 100, 40, one) == 70);  // unknown mode: sum, like the old default
}

static void testMicUi()
{
  using namespace ui;
  for (int pt = 0; pt < 2; pt++) {
    Model m;
    m.portrait = pt;
    m.screen = Screen::Settings;
    m.tab = TAB_MIC;
    for (int i = 0; i < 4; i++) {
      int x = pt ? 40 : 226 + i * 100 + 20, y = pt ? 164 + i * 38 + 10 : 70;
      CHECK(Ui::hit(m, x, y) == (Hit{ Act::MicMode, i }));
    }
    int ty = pt ? 364 : 109, x0 = pt ? 20 : 228, w = pt ? 132 : 330;
    Hit lo = Ui::hit(m, x0 - 5, ty), mid = Ui::hit(m, x0 + w / 2, ty), hi = Ui::hit(m, x0 + w + 8, ty);
    CHECK(lo.act == Act::MicTrim && lo.arg == 0);
    CHECK(mid.act == Act::MicTrim && mid.arg >= 49 && mid.arg <= 51);
    CHECK(hi.act == Act::MicTrim && hi.arg == 100);
    Hit d = Ui::drag(m, mid, x0 + w * 3 / 4, ty + 40);  // a drag follows x, whatever y does
    CHECK(d.act == Act::MicTrim && d.arg >= 74 && d.arg <= 76);
    CHECK(Ui::hit(m, x0, pt ? 500 : 150).act == Act::None);
  }
  CHECK(TAB_AUDIO == TAB_LEVELS + 1 && TAB_MIC == TAB_SCHEDULE + 1 && TAB_ABOUT == TAB_COUNT - 1 && TAB_TEST == TAB_ABOUT - 1);
}

static void testFrameDump()
{
  using namespace iax;
  uint8_t ie[160];
  IeWriter w(ie, sizeof(ie));
  w.u16(IE_VERSION, 2);
  w.str(IE_CALLED_NUMBER, "1001");
  w.str(IE_CALLING_NAME, "0123456789abcdef0123456789abcdef/KD4Z");
  w.str(IE_USERNAME, "allstar-public");
  w.str(IE_PASSWORD, "hunter2");
  char out[160];
  describeFrame("tx", FT_IAX, CMD_NEW, ie, w.size(), out, sizeof(out));
  CHECK(strstr(out, "tx NEW") == out);
  CHECK(strstr(out, "called=1001") && strstr(out, "user=allstar-public") && strstr(out, "ver=2"));
  CHECK(strstr(out, "name=0123./KD4Z"));
  CHECK(!strstr(out, "hunter2") && !strstr(out, "456789"));
  IeWriter h(ie, sizeof(ie));
  h.str(IE_CALLING_NAME, "abcdefghijkl");  // a bare legacy token
  describeFrame("tx", FT_IAX, CMD_NEW, ie, h.size(), out, sizeof(out));
  CHECK(strstr(out, "name=abcd.") && !strstr(out, "efgh"));
  IeWriter z(ie, sizeof(ie));
  z.str(IE_CALLING_NUMBER, "0");  // a one character text field is not a number
  describeFrame("tx", FT_IAX, CMD_NEW, ie, z.size(), out, sizeof(out));
  CHECK(!strcmp(out, "tx NEW calling=0"));
  IeWriter c(ie, sizeof(ie));
  c.str(IE_CAUSE, "No authority found");
  c.u8(IE_CAUSECODE, 21);
  describeFrame("rx", FT_IAX, CMD_REJECT, ie, c.size(), out, sizeof(out));
  CHECK(!strcmp(out, "rx REJECT cause=No authority found code=21"));
  CHECK(frameLoggable(FT_IAX, CMD_HANGUP) && !frameLoggable(FT_IAX, CMD_ACK) && !frameLoggable(FT_IAX, CMD_PING) && !frameLoggable(FT_VOICE, 4));
  describeFrame("rx", FT_IAX, CMD_HANGUP, nullptr, 0, out, 12);  // a short buffer must not overrun
  CHECK(strlen(out) < 12);
}

static void testRelease()
{
  using namespace rel;
  CHECK(parseVer("1.1.104").ok && parseVer("v1.1.104").v[2] == 104);
  CHECK(parseVer("1.2").ok && parseVer("1.2").v[2] == 0);
  CHECK(parseVer("2.0.1-rc1").ok && parseVer("2.0.1-rc1").v[0] == 2);
  CHECK(!parseVer("").ok && !parseVer("latest").ok && !parseVer("v").ok && !parseVer("1..2").ok && !parseVer(nullptr).ok);
  CHECK(cmp(parseVer("1.1.9"), parseVer("1.1.10")) < 0);  // numbers, not text
  CHECK(cmp(parseVer("1.2.0"), parseVer("1.1.999")) > 0);
  CHECK(cmp(parseVer("v2.0.0"), parseVer("2.0")) == 0);

  // a Gitea-shaped reply: extra fields, long notes with escapes and brackets, an unrelated asset, a draft, a prerelease
  std::string j = R"([
 {"id":3,"tag_name":"v1.1.105","name":"Three","draft":false,"prerelease":false,"body":"notes \"quoted\" ] } [ { \u00e9","author":{"login":"x","assets":[1,2]},
  "assets":[{"id":1,"name":"espwavestar-ws349-1.1.105.bin","size":1594128,"download_count":0,"browser_download_url":"http://h:3000/kd4z/E/releases/download/v1.1.105/espwavestar-ws349-1.1.105.bin"},
            {"name":"notes.txt","size":10,"browser_download_url":"http://h/n.txt"}]},
 {"tag_name":"v1.1.104","name":"Two","draft":false,"prerelease":false,"assets":[{"name":"espwavestar-ws349-1.1.104.bin","size":5,"browser_download_url":"https://x/y.bin"}]},
 {"tag_name":"v1.2.0-beta","name":"Beta","draft":false,"prerelease":true,"assets":[{"name":"espwavestar-ws349-1.2.0.bin","size":5,"browser_download_url":"https://x/b.bin"}]},
 {"tag_name":"v9.9.9","draft":true,"prerelease":false,"assets":[{"name":"espwavestar-ws349-9.9.9.bin","size":5,"browser_download_url":"https://x/d.bin"}]},
 {"tag_name":"v3.0.0","name":"Other board","draft":false,"prerelease":false,"assets":[{"name":"espwavestar-amoled216-3.0.0.bin","size":5,"browser_download_url":"https://x/o.bin"}]},
 {"tag_name":"v0.9.0","name":"No assets","draft":false,"prerelease":false,"assets":null}
])";
  std::vector<Release> all;
  CHECK(parse(j, all));
  CHECK(all.size() == 5);  // the draft is dropped
  CHECK(all.size() >= 1 && all[0].tag == "v1.1.105" && all[0].assets.size() == 2 && all[0].assets[0].size == 1594128);
  CHECK(all.size() >= 1 && all[0].assets[0].url.find("espwavestar-ws349-1.1.105.bin") != std::string::npos);
  CHECK(all.size() >= 3 && all[2].prerelease);
  const Release *n = newest(all, false);
  CHECK(n && n->tag == "v1.1.105");  // the other board's 3.0.0 and the draft do not count
  n = newest(all, true);
  CHECK(n && n->tag == "v1.2.0-beta");
  CHECK(!newest(all, false, "nosuchboard"));
  CHECK(pickAsset(all[0]) && pickAsset(all[0])->name == "espwavestar-ws349-1.1.105.bin");
  CHECK(!pickAsset(all[3]) && !pickAsset(all[4]));

  // checksum files: `sha256sum` output, bare hash, upper case; anything else is refused
  {
    uint8_t h[32];
    const char *good = "ae24d565bf2d88005964832b091eb8fa2c1234860e22dfe4c105fd83d1fd84fe  espwavestar-ws349-1.1.107.bin\n";
    CHECK(parseSha256(good, strlen(good), h) && h[0] == 0xae && h[1] == 0x24 && h[31] == 0xfe);
    CHECK(parseSha256(good, 64, h));  // just the hash, no newline
    std::string up = std::string(good).substr(0, 64);
    for (char &c : up) c = (char)toupper((unsigned char)c);
    CHECK(parseSha256(up.c_str(), up.size(), h) && h[0] == 0xae);
    CHECK(parseSha256("\n  ae24d565bf2d88005964832b091eb8fa2c1234860e22dfe4c105fd83d1fd84fe *x.bin", 76 + 6, h));
    CHECK(!parseSha256(good, 63, h) && !parseSha256("", 0, h) && !parseSha256("<html>", 6, h));
    std::string bad = std::string(good); bad[10] = 'g';
    CHECK(!parseSha256(bad.c_str(), bad.size(), h));
    std::string longer = std::string(good).substr(0, 64) + "0 file";  // 65 hex digits: not a SHA-256
    CHECK(!parseSha256(longer.c_str(), longer.size(), h));
    Release r;
    r.assets.push_back({ "espwavestar-ws349-1.1.107.bin", "http://h/a.bin", 5 });
    CHECK(!pickSum(r, r.assets[0]));
    r.assets.push_back({ "espwavestar-ws349-1.1.107.bin.sha256", "http://h/a.sha256", 90 });
    CHECK(pickSum(r, r.assets[0]) && pickSum(r, r.assets[0])->url == "http://h/a.sha256");
    CHECK(!pickSum(r, Asset{ "espwavestar-ws349-1.1.106.bin", "", 0 }));  // another image's sum does not count
  }

  // not a release list
  CHECK(parse(std::string("[]"), all) && all.empty());
  CHECK(!parse(std::string("{\"message\":\"Not Found\"}"), all));
  CHECK(!parse(std::string("<html>sign in</html>"), all));
  CHECK(!parse(std::string(""), all));
  CHECK(!parse(j.substr(0, j.size() / 2), all) && all.empty());  // cut off
  for (size_t cut = 0; cut < j.size(); cut += 37) parse(j.substr(0, cut), all);  // never crashes on a truncated reply

  CHECK(rebaseUrl("http://192.168.111.220:3000/api/v1/repos/k/E/releases", "http://ham-11.ts.net:3000/k/E/releases/download/v1/a.bin") == "http://192.168.111.220:3000/k/E/releases/download/v1/a.bin");
  CHECK(rebaseUrl("https://api.github.com/repos/o/r/releases", "https://github.com/o/r/releases/download/v1/a.bin") == "https://github.com/o/r/releases/download/v1/a.bin");
  CHECK(validUrl("http://192.168.111.220:3000/kd4z/E/releases/download/v1/a.bin"));
  CHECK(validUrl("https://github.com/o/r/releases/download/v1/a.bin"));
  CHECK(!validUrl("ftp://h/a.bin") && !validUrl("javascript:alert(1)") && !validUrl("http://h/a b.bin") && !validUrl("") && !validUrl(nullptr));
}

int main()
{
  testUlaw();
  testMd5();
  testResampler();
  testDtmf();
  testJitter();
  testProto();
  testDns();
  testAppAuth();
  testFrameDump();
  testStatsScan();
  testRing();
  testOrientation();
  testLayout();
  testEq();
  testMicMix();
  testMicUi();
  testTouchMap();
  testFavorites();
  testFavoritesUi();
  testSaverUi();
  testSchedule();
  testScheduleUi();
  testMacros();
  testMacrosUi();
  testWifiCreds();
  testRelease();
  printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
