#include "gui/widgets.h"

#include <algorithm>
#include <cctype>
#include <cmath>

int Zones::hit(int x, int y) const {
  for (auto it = list_.rbegin(); it != list_.rend(); ++it)
    if (it->r.contains(x, y)) return it->id;
  return 0;
}

const Zone* Zones::find(int id) const {
  for (auto it = list_.rbegin(); it != list_.rend(); ++it)
    if (it->id == id) return &*it;
  return nullptr;
}

void Zones::clip(size_t from, const Rect& view) {
  for (size_t i = from; i < list_.size();) {
    Rect& r = list_[i].r;
    int t = std::max(r.y, view.y), b = std::min(r.bottom(), view.bottom());
    if (b <= t) {
      list_.erase(list_.begin() + i);
      continue;
    }
    r = Rect{r.x, t, r.w, b - t};
    ++i;
  }
}

int Zones::next_stop(int current, bool back, size_t from, size_t to, const std::function<bool(int)>& ok) const {
  std::vector<int> ids;
  for (size_t i = from; i < std::min(to, stops_.size()); ++i) {
    int id = stops_[i].id;
    if ((!ok || ok(id)) && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
  }
  if (ids.empty()) return 0;
  int n = (int)ids.size(), i = -1;
  for (int k = 0; k < n; ++k)
    if (ids[k] == current) i = k;
  if (i < 0) return back ? ids[n - 1] : ids[0];
  return ids[(i + (back ? n - 1 : 1)) % n];
}

const Zone* Zones::stop(int id) const {
  for (const Zone& z : stops_)
    if (z.id == id) return &z;
  return nullptr;
}

float scroll_to_show(const Rect& r, const Rect& view, float margin) {
  if (r.y < view.y + margin) return r.y - (view.y + margin);
  if (r.bottom() > view.bottom() - margin) return r.bottom() - (view.bottom() - margin);
  return 0;
}

void Gui::button_zone(const Rect& r, int zone) {
  zones.add_stop(r, zone);
  if (zone && zone == focus) cv.stroke_round_rect(Rect{r.x - 2, r.y - 1, r.w + 4, r.h + 2}, 4, th.accent);
}

float Gui::text(const TextStyle& s, float x, float top, std::string_view t, Color c, float op) {
  return draw_text(cv, s, x, std::round(baseline_for(s, top)), t, ink(c, op));
}

float Gui::tracked(const TextStyle& s, float x, float top, std::string_view t, float spacing, Color c) {
  // Letra por letra (UTF-8 entero: "TENÉS"), en mayúsculas las ASCII.
  float tx = x;
  for (size_t i = 0; i < t.size();) {
    size_t start = i;
    utf8_next(t.data(), t.size(), i);
    std::string ch(t.substr(start, i - start));
    if (ch.size() == 1) ch[0] = (char)std::toupper((unsigned char)ch[0]);
    tx += text(s, tx, top, ch, c) + spacing;
  }
  return tx - x;
}

void Gui::icon_centered(uint32_t cp, const TextStyle& s, const Rect& box, Color c, float op) {
  // Los íconos son simétricos dentro de su em: centrar el dibujo da lo mismo que centrar la caja.
  const Glyph& g = s.font->glyph(cp, s.size, 0);
  if (g.bmp.empty()) return;
  int gx = box.x + (box.w - g.w + 1) / 2, gy = box.y + (box.h - g.h + 1) / 2;
  cv.blend_mask(gx, gy, g.bmp.data(), g.w, g.h, g.w, c, op);
}

void Gui::icon(uint32_t cp, const TextStyle& s, float x, float y, Color c, float op) {
  int e = (int)std::round(s.size);
  icon_centered(cp, s, Rect{(int)std::round(x), (int)std::round(y), e, e}, c, op);
}

float Gui::modes(const TextStyle& s, float x, float baseline, const std::vector<std::string>& items, int active,
                 bool align_right, int zone_base, uint32_t off) {
  constexpr float kGap = 16;
  float slash = text_width(s, "/");
  std::vector<float> w;
  float total = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    w.push_back(text_width(s, items[i]));
    total += w.back() + (i + 1 < items.size() ? kGap + slash + kGap : 0);
  }
  float cx = align_right ? x - total : x;
  Ink line{th.line, 1.0f, th.text_lut};
  for (size_t i = 0; i < items.size(); ++i) {
    bool dim = i < 32 && (off >> i & 1);
    bool on = (int)i == active && !dim;
    bool hot = hover == zone_base + (int)i && !dim;
    Color c = on ? th.accent : hot ? th.text : th.text2;
    draw_text(cv, s, cx, baseline, items[i], Ink{c, dim ? 0.4f : 1.0f, th.text_lut});
    // Subrayado 4 px debajo de la línea base, de 1 px.
    if (on) cv.fill_rect(Rect{(int)std::round(cx), (int)baseline + 4, (int)std::round(w[i]), 1}, th.accent);
    // La zona: el alto de la línea más un poco, para que sea fácil de clickear.
    if (!dim) button_zone(Rect{(int)std::floor(cx) - 2, (int)baseline - 13, (int)std::ceil(w[i]) + 4, 20}, zone_base + (int)i);
    cx += w[i];
    if (i + 1 < items.size()) {
      cx += kGap;
      draw_text(cv, s, cx, baseline, "/", line);
      cx += slash + kGap;
    }
  }
  return total;
}

void Gui::field(TextEdit& f, int zone, float x, float top, float w, bool focused, bool caret_on) {
  f.set_width(w);
  f.draw(cv, x, top, th, focused, caret_on);
  zones.add_stop(Rect{(int)x, (int)top, (int)std::ceil(w), (int)std::ceil(f.height())}, zone);
}

float Gui::action(const TextStyle& label, const TextStyle& icons, float right, float top, std::string_view t,
                  uint32_t lead, uint32_t trail, int zone, const Color* color) {
  bool hot = zone != 0 && hover == zone;
  float e = std::round(icons.size), gap = 6;
  float iy = top + std::round((label.line_height - e) / 2);  // el ícono, centrado en la línea
  float cx = right;
  if (trail) {
    cx -= e;
    icon(trail, icons, cx, iy, th.text2);
    cx -= gap;
  }
  cx -= text_width(label, t);
  text(label, cx, top, t, color ? *color : hot ? th.accent : th.text);
  if (lead) {
    cx -= gap + e;
    icon(lead, icons, cx, iy, th.accent);
  }
  if (zone) button_zone(Rect{(int)cx - 2, (int)top - 2, (int)(right - cx) + 4, 20}, zone);
  return right - cx;
}

void Gui::progress(float x, float y, float w, float h, float p) {
  // Redondeada en las puntas (rounded-full); lo hecho, en acento.
  float r = h / 2;
  cv.fill_round_rect(Rect{(int)x, (int)y, (int)w, (int)h}, r, th.hover);
  p = std::min(1.0f, std::max(0.0f, p));
  if (p > 0) cv.fill_round_rect(Rect{(int)x, (int)y, std::max((int)h, (int)std::round(w * p)), (int)h}, r, th.accent);
}
