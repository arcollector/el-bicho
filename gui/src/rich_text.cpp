#include "gui/rich_text.h"

#include <algorithm>
#include <cmath>

Color ink_color(const Theme& th, InkRole r) {
  switch (r) {
    case InkRole::Text: return th.text;
    case InkRole::Text2: return th.text2;
    case InkRole::Accent: return th.accent;
    case InkRole::Error: return th.error;
    case InkRole::Line: return th.line;
  }
  return th.text;
}

namespace {

bool same_style(const TextStyle& a, const TextStyle& b) {
  return a.font == b.font && a.size == b.size && a.line_height == b.line_height;
}

int count_chars(std::string_view s) {
  int n = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) ++n;
  return n;
}

}  // namespace

void RichText::append(std::string_view s, const TextStyle& st, InkRole role, int link) {
  if (s.empty()) return;
  text.append(s.data(), s.size());
  chars += count_chars(s);
  if (!runs.empty() && same_style(runs.back().style, st) && runs.back().role == role && runs.back().link == link) {
    runs.back().end = chars;
    return;
  }
  RichRun r;
  r.end = chars;
  r.style = st;
  r.role = role;
  r.link = link;
  runs.push_back(r);
}

const RichRun& RichText::run_at(int ch) const {
  auto it = std::upper_bound(runs.begin(), runs.end(), ch, [](int c, const RichRun& r) { return c < r.end; });
  if (it == runs.end()) return runs.back();
  return *it;
}

// --- Layout --------------------------------------------------------------------

RichLayout layout_rich(const RichText& t, const TextStyle& base, float max_w, float indent) {
  RichLayout L;
  L.max_w = max_w;
  L.indent = indent;
  int n = t.chars;
  L.x.resize(n);
  L.adv.resize(n);
  L.line_of.resize(n);
  L.cps.resize(n);
  L.byte.resize(n + 1);
  std::vector<int> run_of(n);

  // 1. Medir cada carácter. El kerning con el siguiente se suma al avance de este.
  {
    size_t bi = 0;
    int ri = 0;
    uint32_t prev = 0;
    Font* prev_font = nullptr;
    float prev_size = 0;
    for (int i = 0; i < n; ++i) {
      while (ri + 1 < (int)t.runs.size() && i >= t.runs[ri].end) ++ri;
      L.byte[i] = (uint32_t)bi;
      uint32_t cp = utf8_next(t.text.data(), t.text.size(), bi);
      L.cps[i] = cp;
      run_of[i] = ri;
      const TextStyle& st = t.runs.empty() ? base : t.runs[ri].style;
      if (cp == '\n') {
        L.adv[i] = 0;
        prev = 0;
        continue;
      }
      Font* f;
      float a;
      if (cp == '\t') {
        f = st.font->resolve(' ');
        a = 4 * f->advance(' ', st.size);
      } else {
        f = st.font->resolve(cp);
        a = f->advance(cp, st.size);
      }
      if (prev && f == prev_font && st.size == prev_size) L.adv[i - 1] += f->kern(prev, cp, st.size);
      L.adv[i] = a;
      prev = cp;
      prev_font = f;
      prev_size = st.size;
    }
    L.byte[n] = (uint32_t)t.text.size();
  }

  auto is_space = [&](int i) { return L.cps[i] == ' ' || L.cps[i] == '\t'; };

  // 2. Cortar en líneas.
  std::vector<std::pair<int, int>> ranges;
  int first = 0;
  while (true) {
    if (first >= n) {
      // Texto vacío, o terminado en '\n': queda una línea vacía para el caret.
      if (ranges.empty() || L.cps[n - 1] == '\n') ranges.push_back({n, n});
      break;
    }
    float x = first == 0 ? indent : 0;
    int brk = -1;  // corte posible: el primer carácter después de una tira de espacios
    int i = first;
    int end = n;
    for (; i < n; ++i) {
      uint32_t cp = L.cps[i];
      if (cp == '\n') {
        end = i + 1;
        break;
      }
      if (is_space(i)) {
        x += L.adv[i];  // los espacios cuelgan: nunca fuerzan un corte
        continue;
      }
      if (i > first && is_space(i - 1)) brk = i;
      if (x + L.adv[i] > max_w + 0.01f && i > first) {
        end = brk > first ? brk : i;
        break;
      }
      x += L.adv[i];
    }
    if (i >= n) end = n;
    ranges.push_back({first, end});
    first = end;
    if (first >= n && L.cps[n - 1] != '\n') break;
  }

  // 3. Posiciones y métricas de cada línea.
  float top = 0;
  for (auto [a, b] : ranges) {
    RichLayout::Line ln;
    ln.first = a;
    ln.last = b;
    ln.top = top;
    float h = base.line_height;
    for (int i = a; i < b; ++i) h = std::max(h, t.runs[run_of[i]].style.line_height);
    ln.height = h;
    float bl = baseline_for(base, top, h);
    int last_run = -1;
    for (int i = a; i < b; ++i) {
      if (run_of[i] == last_run) continue;
      last_run = run_of[i];
      bl = std::max(bl, baseline_for(t.runs[last_run].style, top, h));
    }
    ln.baseline = std::round(bl);
    float x = a == 0 ? indent : 0;
    for (int i = a; i < b; ++i) {
      L.x[i] = x;
      L.line_of[i] = (int)L.lines.size();
      x += L.adv[i];
      if (!is_space(i) && L.cps[i] != '\n') ln.width = x;
    }
    L.width = std::max(L.width, ln.width);
    L.lines.push_back(ln);
    top += h;
  }
  L.height = top;
  return L;
}

// Rango de posiciones de caret válidas en una línea: [first, end]. En una línea cortada por
// ancho, la posición `last` pertenece al principio de la siguiente; antes de un '\n' termina ahí.
static int caret_end(const RichLayout& L, int li) {
  const RichLayout::Line& ln = L.lines[li];
  if (li + 1 == (int)L.lines.size()) return ln.last;
  return std::max(ln.first, ln.last - 1);
}

static int line_at_y(const RichLayout& L, float py) {
  if (L.lines.empty()) return -1;
  if (py < 0) return 0;
  for (int li = 0; li < (int)L.lines.size(); ++li)
    if (py < L.lines[li].top + L.lines[li].height) return li;
  return (int)L.lines.size() - 1;
}

int RichLayout::hit(float px, float py) const {
  int li = line_at_y(*this, py);
  if (li < 0) return 0;
  const Line& ln = lines[li];
  int e = caret_end(*this, li);
  for (int i = ln.first; i < e; ++i)
    if (px < x[i] + adv[i] / 2) return i;
  return e;
}

int RichLayout::char_at(float px, float py) const {
  if (py < 0 || py >= height) return -1;
  int li = line_at_y(*this, py);
  if (li < 0) return -1;
  const Line& ln = lines[li];
  for (int i = ln.first; i < ln.last; ++i)
    if (cps[i] != '\n' && px >= x[i] && px < x[i] + adv[i]) return i;
  return -1;
}

void RichLayout::caret(int i, float& cx, int& line) const {
  int n = chars();
  if (i < n) {
    cx = x[i];
    line = line_of[i];
    return;
  }
  line = (int)lines.size() - 1;
  const Line& ln = lines[line];
  cx = n == 0 ? indent : ln.first >= n ? 0 : x[n - 1] + adv[n - 1];
}

std::vector<Rect> RichLayout::selection_rects(int a, int b, float ox, float oy) const {
  std::vector<Rect> out;
  if (a > b) std::swap(a, b);
  if (a == b) return out;
  for (const Line& ln : lines) {
    if (ln.last <= a || ln.first >= b) continue;
    int s = std::max(a, ln.first), e = std::min(b, ln.last);
    float x0 = x[s];
    float x1 = x[e - 1] + adv[e - 1];
    if (cps[e - 1] == '\n') x1 += 5;  // el salto de línea seleccionado se ve como un espacio
    int rx0 = (int)std::floor(ox + x0), rx1 = (int)std::ceil(ox + x1);
    int ry0 = (int)std::round(oy + ln.top), ry1 = (int)std::round(oy + ln.top + ln.height);
    out.push_back(Rect{rx0, ry0, std::max(1, rx1 - rx0), ry1 - ry0});
  }
  return out;
}

std::string RichLayout::slice(const std::string& text, int a, int b) const {
  if (a > b) std::swap(a, b);
  a = std::clamp(a, 0, chars());
  b = std::clamp(b, 0, chars());
  return text.substr(byte[a], byte[b] - byte[a]);
}

// --- Dibujo --------------------------------------------------------------------

void draw_rich(Canvas& cv, const RichText& t, const RichLayout& L, float ox, float oy, const RichDraw& d) {
  const Theme& th = *d.theme;
  const Rect& clip = cv.clip();
  if (d.sel_a != d.sel_b)
    for (const Rect& r : L.selection_rects(d.sel_a, d.sel_b, ox, oy)) cv.fill_rect(r, th.selection);

  int ri = 0;
  for (const RichLayout::Line& ln : L.lines) {
    if (oy + ln.top > clip.bottom()) break;
    if (oy + ln.top + ln.height < clip.y) continue;
    int by = (int)std::lround(oy + ln.baseline);
    // Subrayado de links: un tramo continuo por línea y por link.
    int ul_link = -1;
    float ul_x0 = 0, ul_x1 = 0;
    auto flush_ul = [&]() {
      if (ul_link < 0) return;
      Color c = th.accent;
      float op = ul_link == d.hover_link ? 1.0f : 0.5f;
      cv.fill_rect(Rect{(int)std::round(ox + ul_x0), by + 2, (int)std::round(ul_x1 - ul_x0), 1}, c, op * d.opacity);
      ul_link = -1;
    };
    for (int i = ln.first; i < ln.last; ++i) {
      while (ri > 0 && i < t.runs[ri - 1].end) --ri;
      while (ri + 1 < (int)t.runs.size() && i >= t.runs[ri].end) ++ri;
      const RichRun& run = t.runs[ri];
      uint32_t cp = L.cps[i];
      if (run.link != ul_link) {
        flush_ul();
        if (run.link >= 0 && cp != '\n') {
          ul_link = run.link;
          ul_x0 = L.x[i];
        }
      }
      if (ul_link >= 0 && cp != ' ' && cp != '\n' && cp != '\t') ul_x1 = L.x[i] + L.adv[i];
      if (cp == ' ' || cp == '\n' || cp == '\t') continue;
      float px = ox + L.x[i];
      if (px > clip.right()) continue;
      Font* f = run.style.font->resolve(cp);
      int ix = (int)std::floor(px);
      int sub = (int)std::floor((px - ix) * 4);
      const Glyph& g = f->glyph(cp, run.style.size, sub);
      if (g.bmp.empty()) continue;
      Color c = ink_color(th, run.role);
      float op = d.opacity;
      if (run.link >= 0 && run.link == d.hover_link) op *= 0.8f;
      cv.blend_mask(ix + g.x0, by + g.y0, g.bmp.data(), g.w, g.h, g.w, c, op, th.text_lut);
    }
    flush_ul();
  }
}

// --- Palabras --------------------------------------------------------------------

bool is_word_char(uint32_t cp) {
  if (cp < 0x80) return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || cp == '_';
  switch (cp) {
    case 0xA0: case 0xA1: case 0xAB: case 0xB7: case 0xBB: case 0xBF:  // nbsp ¡ « · » ¿
    case 0x2013: case 0x2014: case 0x2018: case 0x2019: case 0x201C: case 0x201D: case 0x2026:
      return false;
  }
  return true;
}

namespace {
// Clase de carácter: 0 espacio, 1 palabra, 2 puntuación, 3 salto de línea.
int cls(uint32_t cp) {
  if (cp == '\n') return 3;
  if (cp == ' ' || cp == '\t') return 0;
  return is_word_char(cp) ? 1 : 2;
}
}  // namespace

void word_range(const RichLayout& L, int i, int& a, int& b) {
  int n = L.chars();
  if (n == 0) { a = b = 0; return; }
  if (i >= n) i = n - 1;
  if (L.cps[i] == '\n' && i > 0) --i;
  int c = cls(L.cps[i]);
  a = i;
  b = i + 1;
  if (c == 3) return;
  while (a > 0 && cls(L.cps[a - 1]) == c) --a;
  while (b < n && cls(L.cps[b]) == c) ++b;
}

int prev_word(const RichLayout& L, int i) {
  while (i > 0 && cls(L.cps[i - 1]) == 0) --i;
  if (i > 0) {
    int c = cls(L.cps[i - 1]);
    if (c == 3) return i - 1;
    while (i > 0 && cls(L.cps[i - 1]) == c) --i;
  }
  return i;
}

int next_word(const RichLayout& L, int i) {
  int n = L.chars();
  if (i < n) {
    int c = cls(L.cps[i]);
    if (c == 3) return i + 1;
    while (i < n && cls(L.cps[i]) == c && c != 0) ++i;
  }
  while (i < n && cls(L.cps[i]) == 0) ++i;
  return i;
}

void para_range(const RichLayout& L, int i, int& a, int& b) {
  int n = L.chars();
  a = std::min(i, n);
  while (a > 0 && L.cps[a - 1] != '\n') --a;
  b = std::min(i, n);
  while (b < n && L.cps[b] != '\n') ++b;
  if (b < n) ++b;  // incluye el salto
}
