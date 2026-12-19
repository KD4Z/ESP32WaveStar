#pragma once
// A small anti-aliased 2D drawing kit over an RGB565 frame buffer. Portable (no Arduino): the UI is rendered by the same
// code on the board and in the host preview tool.
#include <stdint.h>
#include <stddef.h>
#include "Font.h"

namespace gfx {

using Color = uint16_t;  // RGB565

constexpr Color rgb(uint8_t r, uint8_t g, uint8_t b) { return (Color)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
constexpr Color hex(uint32_t v) { return rgb((v >> 16) & 255, (v >> 8) & 255, v & 255); }

// alpha 0..255 of b over a
Color mix(Color a, Color b, int alpha);

enum class Align : uint8_t { Left, Center, Right };

class Canvas {
 public:
  Canvas(uint16_t *px, int w, int h) : px_(px), w_(w), h_(h) { clip_ = { 0, 0, w, h }; }
  int width() const { return w_; }
  int height() const { return h_; }
  uint16_t *data() { return px_; }
  const uint16_t *data() const { return px_; }

  // Everything is clipped to this rectangle (and the canvas).
  void setClip(int x, int y, int w, int h);
  void resetClip();

  void clear(Color c);
  void blend(int x, int y, Color c, int alpha);
  void fillRect(int x, int y, int w, int h, Color c, int alpha = 255);
  void hline(int x, int y, int w, Color c, int alpha = 255) { fillRect(x, y, w, 1, c, alpha); }
  void vline(int x, int y, int h, Color c, int alpha = 255) { fillRect(x, y, 1, h, c, alpha); }
  void fillRoundRect(int x, int y, int w, int h, int r, Color c, int alpha = 255);
  // Vertical gradient from top to bottom colour inside a rounded rectangle.
  void fillRoundRectGradient(int x, int y, int w, int h, int r, Color top, Color bottom);
  void strokeRoundRect(int x, int y, int w, int h, int r, float thick, Color c, int alpha = 255);
  void fillCircle(float cx, float cy, float r, Color c, int alpha = 255);
  void ring(float cx, float cy, float r, float thick, Color c, int alpha = 255);
  void line(float x0, float y0, float x1, float y1, float thick, Color c, int alpha = 255);
  void fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c, int alpha = 255);
  // Soft shadow under a rounded rectangle (cheap: a few expanding translucent layers).
  void shadow(int x, int y, int w, int h, int r, int spread, Color c, int alpha);

  // y is the top of the text line (not the baseline). Returns the advance width in pixels.
  int text(int x, int y, const char *utf8, const Font &f, Color c, Align a = Align::Left, int alpha = 255);
  static int textWidth(const char *utf8, const Font &f);

 private:
  struct Rect { int x, y, w, h; };
  uint16_t *px_;
  int w_, h_;
  Rect clip_;
  template <class Cov> void shape(int x0, int y0, int x1, int y1, Color c, int alpha, Cov cov);
};

}  // namespace gfx
