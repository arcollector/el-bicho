#include "gui/image.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "stb/stb_image.h"

Image image_decode(const unsigned char* data, size_t size) {
  Image img;
  int w, h, n;
  unsigned char* p = stbi_load_from_memory(data, (int)size, &w, &h, &n, 4);
  if (!p) return img;
  img.w = w;
  img.h = h;
  img.rgba.assign(p, p + (size_t)w * h * 4);
  stbi_image_free(p);
  return img;
}

Image image_scale(const Image& src, int w, int h) {
  Image out;
  if (src.empty() || w <= 0 || h <= 0) return out;
  out.w = w;
  out.h = h;
  out.rgba.assign((size_t)w * h * 4, 0);
  float sx = (float)src.w / w, sy = (float)src.h / h;
  for (int y = 0; y < h; ++y) {
    float y0 = y * sy, y1 = (y + 1) * sy;
    for (int x = 0; x < w; ++x) {
      float x0 = x * sx, x1 = (x + 1) * sx;
      double acc[4] = {0, 0, 0, 0}, total = 0;
      for (int yy = (int)y0; yy < (int)std::ceil(y1) && yy < src.h; ++yy) {
        float wy = std::min<float>(yy + 1, y1) - std::max<float>(yy, y0);
        for (int xx = (int)x0; xx < (int)std::ceil(x1) && xx < src.w; ++xx) {
          float wx = std::min<float>(xx + 1, x1) - std::max<float>(xx, x0);
          float wgt = wx * wy;
          const uint8_t* p = &src.rgba[((size_t)yy * src.w + xx) * 4];
          // Promediar con alfa premultiplicado para que los bordes transparentes no oscurezcan.
          double a = p[3] / 255.0;
          acc[0] += p[0] * a * wgt;
          acc[1] += p[1] * a * wgt;
          acc[2] += p[2] * a * wgt;
          acc[3] += a * wgt;
          total += wgt;
        }
      }
      uint8_t* q = &out.rgba[((size_t)y * w + x) * 4];
      double a = total > 0 ? acc[3] / total : 0;
      for (int c = 0; c < 3; ++c) q[c] = (uint8_t)std::clamp(a > 0 ? acc[c] / acc[3] : 0.0, 0.0, 255.0);
      q[3] = (uint8_t)std::lround(a * 255);
    }
  }
  return out;
}

Image image_placeholder_cover(int size) {
  Image img;
  img.w = img.h = size;
  img.rgba.resize((size_t)size * size * 4);
  uint32_t seed = 0x1234567u;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      seed = seed * 1664525u + 1013904223u;
      float t = (float)(x + y) / (2 * size);
      int noise = (int)(seed >> 27) - 16;
      uint8_t* p = &img.rgba[((size_t)y * size + x) * 4];
      p[0] = (uint8_t)std::clamp(int(120 - 90 * t) + noise, 0, 255);
      p[1] = (uint8_t)std::clamp(int(40 - 25 * t) + noise / 2, 0, 255);
      p[2] = (uint8_t)std::clamp(int(30 - 20 * t) + noise / 2, 0, 255);
      p[3] = 255;
    }
  }
  return img;
}
