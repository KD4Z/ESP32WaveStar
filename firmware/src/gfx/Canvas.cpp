#include "Canvas.h"
#include <math.h>

namespace gfx {

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

Color mix(Color a, Color b, int alpha)
{
  if (alpha <= 0) return a;
  if (alpha >= 255) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  int inv = 255 - alpha;
  int r = (ar * inv + br * alpha + 127) / 255;
  int g = (ag * inv + bg * alpha + 127) / 255;
  int bl = (ab * inv + bb * alpha + 127) / 255;
  return (Color)((r << 11) | (g << 5) | bl);
}

void Canvas::setClip(int x, int y, int w, int h)
{
  int x1 = clampi(x + w, 0, w_), y1 = clampi(y + h, 0, h_);
  x = clampi(x, 0, w_);
  y = clampi(y, 0, h_);
  clip_ = { x, y, x1 - x, y1 - y };
}

void Canvas::resetClip() { clip_ = { 0, 0, w_, h_ }; }

void Canvas::clear(Color c)
{
  for (int i = 0; i < w_ * h_; i++) px_[i] = c;
}

void Canvas::blend(int x, int y, Color c, int alpha)
{
  if (x < clip_.x || y < clip_.y || x >= clip_.x + clip_.w || y >= clip_.y + clip_.h) return;
  uint16_t &d = px_[y * w_ + x];
  d = mix(d, c, alpha);
}

void Canvas::fillRect(int x, int y, int w, int h, Color c, int alpha)
{
  int x0 = clampi(x, clip_.x, clip_.x + clip_.w), x1 = clampi(x + w, clip_.x, clip_.x + clip_.w);
  int y0 = clampi(y, clip_.y, clip_.y + clip_.h), y1 = clampi(y + h, clip_.y, clip_.y + clip_.h);
  for (int yy = y0; yy < y1; yy++) {
    uint16_t *row = px_ + yy * w_;
    if (alpha >= 255) {
      for (int xx = x0; xx < x1; xx++) row[xx] = c;
    } else {
      for (int xx = x0; xx < x1; xx++) row[xx] = mix(row[xx], c, alpha);
    }
  }
}

// Walks a bounding box and blends the colour with the coverage the functor returns (0..1).
template <class Cov>
void Canvas::shape(int x0, int y0, int x1, int y1, Color c, int alpha, Cov cov)
{
  x0 = clampi(x0, clip_.x, clip_.x + clip_.w);
  x1 = clampi(x1, clip_.x, clip_.x + clip_.w);
  y0 = clampi(y0, clip_.y, clip_.y + clip_.h);
  y1 = clampi(y1, clip_.y, clip_.y + clip_.h);
  for (int y = y0; y < y1; y++) {
    uint16_t *row = px_ + y * w_;
    for (int x = x0; x < x1; x++) {
      float k = cov(x + 0.5f, y + 0.5f);
      if (k <= 0.003f) continue;
      int a = (int)(k * alpha + 0.5f);
      row[x] = a >= 255 ? c : mix(row[x], c, a);
    }
  }
}

// Signed distance from the point to a rounded rectangle: negative inside.
static inline float rrDist(float px, float py, float cx, float cy, float hw, float hh, float r)
{
  float dx = fabsf(px - cx) - (hw - r), dy = fabsf(py - cy) - (hh - r);
  float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
  float outside = (ox > 0 && oy > 0) ? sqrtf(ox * ox + oy * oy) : (ox > oy ? ox : oy);
  if (ox == 0 && oy == 0) outside = (dx > dy ? dx : dy);  // inside the straight part: negative distance to the edge
  return outside - r;
}

void Canvas::fillRoundRect(int x, int y, int w, int h, int r, Color c, int alpha)
{
  if (r <= 0) return fillRect(x, y, w, h, c, alpha);
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  float cx = x + w / 2.0f, cy = y + h / 2.0f, hw = w / 2.0f, hh = h / 2.0f;
  shape(x, y, x + w, y + h, c, alpha, [=](float px, float py) {
    float d = rrDist(px, py, cx, cy, hw, hh, (float)r);
    return clampf(0.5f - d, 0.0f, 1.0f);
  });
}

void Canvas::fillRoundRectGradient(int x, int y, int w, int h, int r, Color top, Color bottom)
{
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  float cx = x + w / 2.0f, cy = y + h / 2.0f, hw = w / 2.0f, hh = h / 2.0f;
  int x0 = clampi(x, clip_.x, clip_.x + clip_.w), x1 = clampi(x + w, clip_.x, clip_.x + clip_.w);
  int y0 = clampi(y, clip_.y, clip_.y + clip_.h), y1 = clampi(y + h, clip_.y, clip_.y + clip_.h);
  for (int yy = y0; yy < y1; yy++) {
    Color rowc = mix(top, bottom, (yy - y) * 255 / (h > 1 ? h - 1 : 1));
    for (int xx = x0; xx < x1; xx++) {
      float d = rrDist(xx + 0.5f, yy + 0.5f, cx, cy, hw, hh, (float)r);
      float k = clampf(0.5f - d, 0.0f, 1.0f);
      if (k <= 0.003f) continue;
      uint16_t &p = px_[yy * w_ + xx];
      p = k >= 0.997f ? rowc : mix(p, rowc, (int)(k * 255 + 0.5f));
    }
  }
}

void Canvas::strokeRoundRect(int x, int y, int w, int h, int r, float thick, Color c, int alpha)
{
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  float cx = x + w / 2.0f, cy = y + h / 2.0f, hw = w / 2.0f, hh = h / 2.0f;
  shape(x, y, x + w, y + h, c, alpha, [=](float px, float py) {
    float d = rrDist(px, py, cx, cy, hw, hh, (float)r);
    // band between -thick and 0
    float outer = clampf(0.5f - d, 0.0f, 1.0f), inner = clampf(0.5f - (d + thick), 0.0f, 1.0f);
    return outer - inner;
  });
}

void Canvas::fillCircle(float cx, float cy, float r, Color c, int alpha)
{
  shape((int)(cx - r - 1), (int)(cy - r - 1), (int)(cx + r + 2), (int)(cy + r + 2), c, alpha, [=](float px, float py) {
    float d = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy)) - r;
    return clampf(0.5f - d, 0.0f, 1.0f);
  });
}

void Canvas::ring(float cx, float cy, float r, float thick, Color c, int alpha)
{
  shape((int)(cx - r - 1), (int)(cy - r - 1), (int)(cx + r + 2), (int)(cy + r + 2), c, alpha, [=](float px, float py) {
    float d = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy)) - r;
    float outer = clampf(0.5f - d, 0.0f, 1.0f), inner = clampf(0.5f - (d + thick), 0.0f, 1.0f);
    return outer - inner;
  });
}

void Canvas::line(float x0, float y0, float x1, float y1, float thick, Color c, int alpha)
{
  float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy, half = thick / 2;
  float minx = (x0 < x1 ? x0 : x1) - half - 1, maxx = (x0 > x1 ? x0 : x1) + half + 1;
  float miny = (y0 < y1 ? y0 : y1) - half - 1, maxy = (y0 > y1 ? y0 : y1) + half + 1;
  shape((int)minx, (int)miny, (int)maxx + 1, (int)maxy + 1, c, alpha, [=](float px, float py) {
    float t = len2 > 0 ? clampf(((px - x0) * dx + (py - y0) * dy) / len2, 0.0f, 1.0f) : 0.0f;
    float qx = x0 + t * dx - px, qy = y0 + t * dy - py;
    float d = sqrtf(qx * qx + qy * qy);
    return clampf(half + 0.5f - d, 0.0f, 1.0f);
  });
}

void Canvas::fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c, int alpha)
{
  auto edge = [](float ax, float ay, float bx, float by, float px, float py) { return (px - ax) * (by - ay) - (py - ay) * (bx - ax); };
  float area = edge(x0, y0, x1, y1, x2, y2);
  if (area == 0) return;
  float s = area > 0 ? 1.0f : -1.0f;
  float minx = fminf(x0, fminf(x1, x2)), maxx = fmaxf(x0, fmaxf(x1, x2));
  float miny = fminf(y0, fminf(y1, y2)), maxy = fmaxf(y0, fmaxf(y1, y2));
  shape((int)minx - 1, (int)miny - 1, (int)maxx + 2, (int)maxy + 2, c, alpha, [=](float px, float py) {
    int in = 0;
    for (int sy = 0; sy < 4; sy++)
      for (int sx = 0; sx < 4; sx++) {
        float qx = px - 0.5f + (sx + 0.5f) / 4, qy = py - 0.5f + (sy + 0.5f) / 4;
        if (s * edge(x0, y0, x1, y1, qx, qy) >= 0 && s * edge(x1, y1, x2, y2, qx, qy) >= 0 && s * edge(x2, y2, x0, y0, qx, qy) >= 0) in++;
      }
    return in / 16.0f;
  });
}

void Canvas::shadow(int x, int y, int w, int h, int r, int spread, Color c, int alpha)
{
  for (int i = spread; i >= 1; i--) {
    int a = alpha * (spread - i + 1) / (spread * (spread + 1) / 2 + 1);
    fillRoundRect(x - i, y - i + spread / 2, w + 2 * i, h + 2 * i, r + i, c, a);
  }
}

static uint32_t nextCp(const char *&s)
{
  uint8_t b = (uint8_t)*s++;
  if (b < 0x80) return b;
  int extra = b >= 0xF0 ? 3 : (b >= 0xE0 ? 2 : 1);
  uint32_t cp = b & (0x3F >> extra);
  while (extra-- && ((uint8_t)*s & 0xC0) == 0x80) cp = (cp << 6) | ((uint8_t)*s++ & 0x3F);
  return cp;
}

int Canvas::textWidth(const char *s, const Font &f)
{
  int w = 0;
  while (*s) {
    const Glyph *g = f.find(nextCp(s));
    if (g) w += g->adv;
  }
  return w;
}

int Canvas::text(int x, int y, const char *s, const Font &f, Color c, Align a, int alpha)
{
  int total = textWidth(s, f);
  if (a == Align::Center) x -= total / 2;
  else if (a == Align::Right) x -= total;
  int pen = x, base = y + f.ascent;
  while (*s) {
    const Glyph *g = f.find(nextCp(s));
    if (!g) continue;
    const uint8_t *bm = f.bitmap + g->off;
    for (int gy = 0; gy < g->h; gy++) {
      int py = base + g->y + gy;
      if (py < clip_.y || py >= clip_.y + clip_.h) continue;
      for (int gx = 0; gx < g->w; gx++) {
        int px = pen + g->x + gx;
        if (px < clip_.x || px >= clip_.x + clip_.w) continue;
        int cov = bm[gy * g->w + gx];
        if (!cov) continue;
        uint16_t &d = px_[py * w_ + px];
        int ca = alpha >= 255 ? cov : cov * alpha / 255;
        d = ca >= 255 ? c : mix(d, c, ca);
      }
    }
    pen += g->adv;
  }
  return total;
}

}  // namespace gfx
