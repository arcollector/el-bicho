#include "ui/palette.h"

#include <cmath>

namespace {

void fill_lut(uint8_t* lut, float exponent) {
  for (int i = 0; i < 256; ++i) lut[i] = (uint8_t)std::lround(255.0 * std::pow(i / 255.0, exponent));
}

// Paleta del mock de escanear (crema y marrón): los nombres de Tailwind van al lado.
Theme make_light() {
  Theme t{};
  t.name = "claro";
  t.bg = 0xFFF8F5;         // surface
  t.sidebar = 0xEDE0D7;    // surface-container-highest
  t.hover = 0xF3E6DD;      // surface-container-high
  t.line = 0xD6C3B7;       // outline-variant
  t.text = 0x201A15;       // on-surface
  t.text2 = 0x51443B;      // on-surface-variant
  t.accent = 0x5E340E;     // primary
  t.close_bg = 0xBA1A1A;
  t.close_fg = 0xFFFFFF;
  t.error = 0xBA1A1A;
  t.selection = 0xFFBE8D;  // on-primary-container
  t.bar_bg = 0x692B00;     // on-secondary-container: la barra marrón
  t.bar_fg = 0xFFFFFF;     // on-primary
  t.bar_line = 0x84746A;   // outline (raya de abajo de la barra)
  t.disc_line = 0xD6C3B7;  // outline-variant (borde del CD)
  fill_lut(t.text_lut, 0.80f);  // texto oscuro sobre claro: un poco más grueso, como el navegador en Windows
  return t;
}

Theme make_dark() {
  Theme t{};
  t.name = "oscuro";
  t.bg = 0x18120D;         // surface
  t.sidebar = 0x251E19;    // surface-container
  t.hover = 0x2F2923;      // surface-container-high
  t.line = 0x51443B;       // outline-variant
  t.text = 0xEDE0D7;       // on-surface
  t.text2 = 0xD6C3B7;      // on-surface-variant
  t.accent = 0xF9B988;     // primary
  t.close_bg = 0xFFB4AB;
  t.close_fg = 0x690004;
  t.error = 0xFFB4AB;
  t.selection = 0x7A4B23;  // primary-container
  t.bar_bg = 0x4D2602;     // on-primary: marrón oscuro
  t.bar_fg = 0xEDE0D7;
  t.bar_line = 0x51443B;
  t.disc_line = 0x9E8E83;  // outline
  fill_lut(t.text_lut, 1.0f);  // texto claro sobre oscuro ya se ve grueso: sin corrección
  return t;
}

}  // namespace

const Theme& theme_light() {
  static const Theme t = make_light();
  return t;
}

const Theme& theme_dark() {
  static const Theme t = make_dark();
  return t;
}
