#include "ui/palette.h"

#include <cmath>

namespace {

void fill_lut(uint8_t* lut, float exponent) {
  for (int i = 0; i < 256; ++i) lut[i] = (uint8_t)std::lround(255.0 * std::pow(i / 255.0, exponent));
}

// El tema del bicho: oscuro, con el acento amarillo (mockups/el_bicho_dj_cola_winamp.html). Al lado, los
// nombres de Tailwind del mock (dark-...).
Theme make_bicho() {
  Theme t{};
  t.name = "bicho";
  t.bg = 0x120E0B;          // surface
  t.sidebar = 0x1B1511;     // surface-container-low: columna, barra y menús
  t.hover = 0x261D17;       // surface-container-high
  t.line = 0x3C2E24;        // outline-variant
  t.text = 0xF7EFE6;        // on-surface
  t.text2 = 0xB29B88;       // on-surface-variant
  t.accent = 0xFFE600;      // primary
  t.close_bg = 0xFFB4AB;
  t.close_fg = 0x690004;
  t.error = 0xFFB4AB;       // error
  t.selection = 0x3A320A;   // secondary-container
  t.bar_bg = 0x1B1511;      // la barra de reproducción, como la columna
  t.bar_fg = 0xF7EFE6;
  t.bar_line = 0x3C2E24;
  t.disc_line = 0xFFE600;   // sin uso: el CD va sin borde
  t.accent_bg = 0x2D2507;   // primary-container
  t.accent_fg = 0xFFF380;   // on-primary-container
  t.on_accent = 0x141002;   // on-primary
  t.raised = 0x261D17;      // surface-container-high: burbujas, el campo del chat
  fill_lut(t.text_lut, 1.0f);  // texto claro sobre oscuro ya se ve grueso: sin corrección
  return t;
}

}  // namespace

const Theme& theme_bicho() {
  static const Theme t = make_bicho();
  return t;
}
