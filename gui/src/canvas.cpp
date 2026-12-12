#include "gui/canvas.h"

#include <algorithm>
#include <cmath>

Rect Rect::intersect(const Rect& o) const {
  int x0 = std::max(x, o.x), y0 = std::max(y, o.y);
  int x1 = std::min(right(), o.right()), y1 = std::min(bottom(), o.bottom());
  if (x1 <= x0 || y1 <= y0) return Rect{x0, y0, 0, 0};
  return Rect{x0, y0, x1 - x0, y1 - y0};
}

void Canvas::resize(int w, int h) {
  w_ = std::max(w, 1);
  h_ = std::max(h, 1);
  px_.assign(static_cast<size_t>(w_) * h_, 0);
  clip_.assign(1, Rect{0, 0, w_, h_});
}

void Canvas::push_clip(const Rect& r) { clip_.push_back(clip_.back().intersect(r)); }

void Canvas::pop_clip() {
  if (clip_.size() > 1) clip_.pop_back();
}

void Canvas::clear(Color c) { std::fill(px_.begin(), px_.end(), c & 0xFFFFFF); }

static inline uint32_t mix(uint32_t dst, Color src, unsigned a /*0..256*/) {
  unsigned dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
  unsigned sr = (src >> 16) & 0xFF, sg = (src >> 8) & 0xFF, sb = src & 0xFF;
  dr += ((int)(sr - dr) * (int)a) >> 8;
  dg += ((int)(sg - dg) * (int)a) >> 8;
  db += ((int)(sb - db) * (int)a) >> 8;
  return (dr << 16) | (dg << 8) | db;
}

void Canvas::fill_rect(const Rect& r, Color c, float opacity) {
  Rect d = r.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  unsigned a = (unsigned)std::lround(std::clamp(opacity, 0.0f, 1.0f) * 256);
  for (int y = d.y; y < d.bottom(); ++y) {
    uint32_t* row = &px_[(size_t)y * w_];
    if (a >= 256) {
      std::fill(row + d.x, row + d.right(), c & 0xFFFFFF);
    } else {
      for (int x = d.x; x < d.right(); ++x) row[x] = mix(row[x], c, a);
    }
  }
}

void Canvas::blend_mask(int x, int y, const uint8_t* mask, int mw, int mh, int stride, Color c, float opacity,
                        const uint8_t* lut) {
  Rect d = Rect{x, y, mw, mh}.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  unsigned op = (unsigned)std::lround(std::clamp(opacity, 0.0f, 1.0f) * 256);
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    const uint8_t* m = mask + (size_t)(yy - y) * stride - x;
    for (int xx = d.x; xx < d.right(); ++xx) {
      unsigned cov = m[xx];
      if (!cov) continue;
      if (lut) cov = lut[cov];
      unsigned a = (cov * op) >> 8;   // 0..255
      row[xx] = mix(row[xx], c, a + (a >> 7));  // 255 -> 256
    }
  }
}

void Canvas::draw_disc(const Image& img, float cx, float cy, float angle, float opacity) {
  if (img.empty()) return;
  float r = img.w / 2.0f;
  Rect d = Rect{(int)std::floor(cx - r), (int)std::floor(cy - r), (int)std::ceil(2 * r) + 2,
                (int)std::ceil(2 * r) + 2}.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  float op = std::clamp(opacity, 0.0f, 1.0f);
  float cs = std::cos(angle), sn = std::sin(angle);
  float ocx = img.w / 2.0f - 0.5f, ocy = img.h / 2.0f - 0.5f;
  auto at = [&](int ix, int iy, int ch) {
    ix = std::clamp(ix, 0, img.w - 1);
    iy = std::clamp(iy, 0, img.h - 1);
    return (float)img.rgba[((size_t)iy * img.w + ix) * 4 + ch];
  };
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    float dy = yy + 0.5f - cy;
    for (int xx = d.x; xx < d.right(); ++xx) {
      float dx = xx + 0.5f - cx;
      float cover = std::clamp(r - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
      if (cover <= 0) continue;
      // Girar el punto al revés para saber qué píxel de la imagen cae acá.
      float sx = cs * dx + sn * dy + ocx, sy = -sn * dx + cs * dy + ocy;
      int x0 = (int)std::floor(sx), y0 = (int)std::floor(sy);
      float fx = sx - x0, fy = sy - y0;
      float ch[4];
      for (int k = 0; k < 4; ++k)
        ch[k] = (at(x0, y0, k) * (1 - fx) + at(x0 + 1, y0, k) * fx) * (1 - fy) +
                (at(x0, y0 + 1, k) * (1 - fx) + at(x0 + 1, y0 + 1, k) * fx) * fy;
      float a = ch[3] / 255.0f * op * cover;
      if (a <= 0) continue;
      Color c = ((Color)std::lround(ch[0]) << 16) | ((Color)std::lround(ch[1]) << 8) | (Color)std::lround(ch[2]);
      row[xx] = mix(row[xx], c, (unsigned)std::lround(a * 256));
    }
  }
}

void Canvas::fill_ring(float cx, float cy, float r_in, float r_out, Color c, float opacity) {
  Rect d = Rect{(int)std::floor(cx - r_out) - 1, (int)std::floor(cy - r_out) - 1, (int)std::ceil(2 * r_out) + 3,
                (int)std::ceil(2 * r_out) + 3}.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  float op = std::clamp(opacity, 0.0f, 1.0f);
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    float dy = yy + 0.5f - cy;
    for (int xx = d.x; xx < d.right(); ++xx) {
      float dx = xx + 0.5f - cx;
      float dist = std::sqrt(dx * dx + dy * dy);
      float cover = std::clamp(r_out - dist + 0.5f, 0.0f, 1.0f);
      if (r_in > 0) cover -= std::clamp(r_in - dist + 0.5f, 0.0f, 1.0f);
      float a = cover * op;
      if (a <= 0) continue;
      row[xx] = mix(row[xx], c, (unsigned)std::lround(a * 256));
    }
  }
}

void Canvas::draw_image(const Image& img, int x, int y, int radius, float opacity) {
  if (img.empty()) return;
  Rect d = Rect{x, y, img.w, img.h}.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  float op = std::clamp(opacity, 0.0f, 1.0f);
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    int iy = yy - y;
    for (int xx = d.x; xx < d.right(); ++xx) {
      int ix = xx - x;
      const uint8_t* p = &img.rgba[((size_t)iy * img.w + ix) * 4];
      float a = p[3] / 255.0f * op;
      if (radius > 0) {
        // Esquinas redondeadas con antialiasing: distancia al centro del arco.
        float cx = -1, cy = -1;
        if (ix < radius) cx = radius - 0.5f; else if (ix >= img.w - radius) cx = img.w - radius - 0.5f;
        if (iy < radius) cy = radius - 0.5f; else if (iy >= img.h - radius) cy = img.h - radius - 0.5f;
        if (cx >= 0 && cy >= 0) {
          float dx = ix - cx, dy = iy - cy;
          float dist = std::sqrt(dx * dx + dy * dy);
          float cover = std::clamp(radius - dist + 0.5f, 0.0f, 1.0f);
          a *= cover;
        }
      }
      if (a <= 0) continue;
      Color c = ((Color)p[0] << 16) | ((Color)p[1] << 8) | p[2];
      row[xx] = mix(row[xx], c, (unsigned)std::lround(a * 256));
    }
  }
}

namespace {
// Cuánto del píxel (px, py) (su centro) cae adentro del rectángulo [x0, x1) x [y0, y1) con esas esquinas.
float round_cover(float px, float py, float x0, float y0, float x1, float y1, const float rad[4]) {
  if (px < x0 || px > x1 || py < y0 || py > y1) return 0;
  // La esquina en la que cae, si cae en una: su radio y el centro del arco.
  float r = 0, cx = 0, cy = 0;
  if (px < x0 + rad[0] && py < y0 + rad[0]) r = rad[0], cx = x0 + r, cy = y0 + r;
  else if (px > x1 - rad[1] && py < y0 + rad[1]) r = rad[1], cx = x1 - r, cy = y0 + r;
  else if (px > x1 - rad[2] && py > y1 - rad[2]) r = rad[2], cx = x1 - r, cy = y1 - r;
  else if (px < x0 + rad[3] && py > y1 - rad[3]) r = rad[3], cx = x0 + r, cy = y1 - r;
  float edge = std::min(std::min(px - x0, x1 - px), std::min(py - y0, y1 - py)) + 0.5f;
  float cover = std::clamp(edge, 0.0f, 1.0f);
  if (r > 0) {
    float dx = px - cx, dy = py - cy;
    cover = std::min(cover, std::clamp(r - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f));
  }
  return cover;
}
}  // namespace

void Canvas::fill_round_rect(const Rect& r, float tl, float tr, float br, float bl, Color c, float opacity) {
  Rect d = r.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  float half = std::min(r.w, r.h) / 2.0f;
  const float rad[4] = {std::min(tl, half), std::min(tr, half), std::min(br, half), std::min(bl, half)};
  float op = std::clamp(opacity, 0.0f, 1.0f);
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    for (int xx = d.x; xx < d.right(); ++xx) {
      float a = round_cover(xx + 0.5f, yy + 0.5f, (float)r.x, (float)r.y, (float)r.right(), (float)r.bottom(), rad) * op;
      if (a <= 0) continue;
      row[xx] = a >= 1 ? (c & 0xFFFFFF) : mix(row[xx], c, (unsigned)std::lround(a * 256));
    }
  }
}

void Canvas::stroke_round_rect(const Rect& r, float tl, float tr, float br, float bl, Color c, float width,
                               float opacity) {
  Rect d = r.intersect(clip());
  if (d.w <= 0 || d.h <= 0) return;
  float half = std::min(r.w, r.h) / 2.0f;
  const float out[4] = {std::min(tl, half), std::min(tr, half), std::min(br, half), std::min(bl, half)};
  float in[4];
  for (int i = 0; i < 4; ++i) in[i] = std::max(0.0f, out[i] - width);
  float op = std::clamp(opacity, 0.0f, 1.0f);
  for (int yy = d.y; yy < d.bottom(); ++yy) {
    uint32_t* row = &px_[(size_t)yy * w_];
    for (int xx = d.x; xx < d.right(); ++xx) {
      float px = xx + 0.5f, py = yy + 0.5f;
      float a = round_cover(px, py, (float)r.x, (float)r.y, (float)r.right(), (float)r.bottom(), out) -
                round_cover(px, py, r.x + width, r.y + width, r.right() - width, r.bottom() - width, in);
      a *= op;
      if (a <= 0) continue;
      row[xx] = a >= 1 ? (c & 0xFFFFFF) : mix(row[xx], c, (unsigned)std::lround(a * 256));
    }
  }
}
