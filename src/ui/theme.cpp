#include "ui/theme.h"

#include <cmath>

namespace {

void fill_lut(uint8_t* lut, float exponent) {
  for (int i = 0; i < 256; ++i) lut[i] = (uint8_t)std::lround(255.0 * std::pow(i / 255.0, exponent));
}

Theme make_light() {
  Theme t{};
  t.name = "claro";
  t.bg = 0xFFFFFF;
  t.sidebar = 0xF3F4F6;
  t.hover = 0xE7E8EA;
  t.line = 0xBDC9C6;
  t.text = 0x191C1E;
  t.text2 = 0x3E4947;
  t.accent = 0x005C55;
  t.close_bg = 0xBA1A1A;
  t.close_fg = 0xFFFFFF;
  t.error = 0xBA1A1A;
  t.selection = 0xA3FAEF;
  t.bar_bg = 0x2E3132;
  t.bar_fg = 0xF0F1F3;
  t.bar_line = 0xBDC9C6;
  fill_lut(t.text_lut, 0.80f);  // texto oscuro sobre claro: un poco más grueso, como el navegador en Windows
  return t;
}

Theme make_dark() {
  Theme t{};
  t.name = "oscuro";
  t.bg = 0x0C0F10;
  t.sidebar = 0x191C1E;
  t.hover = 0x282A2C;
  t.line = 0x3E4947;
  t.text = 0xE1E2E4;
  t.text2 = 0xBDC9C6;
  t.accent = 0x80D5CB;
  t.close_bg = 0xFFB4AB;
  t.close_fg = 0x690005;
  t.error = 0xFFB4AB;
  t.selection = 0x0F766E;
  t.bar_bg = 0x191C1E;
  t.bar_fg = 0xE1E2E4;
  t.bar_line = 0x3E4947;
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
