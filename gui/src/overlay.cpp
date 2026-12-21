// Lo del overlay que no depende del sistema.
#include <algorithm>

#include "gui/overlay.h"

Image image_from_black_white(const Canvas& b, const Canvas& w) {
  Image img;
  if (b.width() != w.width() || b.height() != w.height()) return img;
  img.w = b.width();
  img.h = b.height();
  img.rgba.resize((size_t)img.w * img.h * 4);
  const uint32_t* pb = b.pixels();
  const uint32_t* pw = w.pixels();
  for (size_t i = 0; i < (size_t)img.w * img.h; ++i) {
    // Sobre negro queda color·a; sobre blanco, color·a + 255·(1 - a): la diferencia es 255·(1 - a).
    int a = 0, c[3];
    for (int k = 0; k < 3; ++k) {
      int sh = 16 - 8 * k;
      int vb = (pb[i] >> sh) & 0xFF, vw = (pw[i] >> sh) & 0xFF;
      a = std::max(a, 255 - std::max(0, vw - vb));
      c[k] = vb;
    }
    uint8_t* o = &img.rgba[i * 4];
    for (int k = 0; k < 3; ++k) o[k] = a ? (uint8_t)std::min(255, c[k] * 255 / a) : 0;
    o[3] = (uint8_t)a;
  }
  return img;
}
