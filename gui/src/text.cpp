#include "gui/text.h"

#include <cmath>

namespace {

// Recorre `s` llamando a fn(font, cp, x) con el avance ya aplicado entre caracteres (con kerning).
template <class Fn>
float walk(const TextStyle& st, std::string_view s, Fn fn) {
  float x = 0;
  uint32_t prev = 0;
  Font* prev_font = nullptr;
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = utf8_next(s.data(), s.size(), i);
    Font* f = st.font->resolve(cp);
    if (prev && f == prev_font) x += f->kern(prev, cp, st.size);
    fn(f, cp, x);
    x += f->advance(cp, st.size);
    prev = cp;
    prev_font = f;
  }
  return x;
}

}  // namespace

float text_width(const TextStyle& st, std::string_view s) {
  return walk(st, s, [](Font*, uint32_t, float) {});
}

float draw_text(Canvas& cv, const TextStyle& st, float x, float baseline, std::string_view s, const Ink& ink) {
  int by = (int)std::lround(baseline);
  return walk(st, s, [&](Font* f, uint32_t cp, float gx) {
    float px = x + gx;
    int ix = (int)std::floor(px);
    int sub = (int)std::floor((px - ix) * 4);
    const Glyph& g = f->glyph(cp, st.size, sub);
    if (!g.bmp.empty())
      cv.blend_mask(ix + g.x0, by + g.y0, g.bmp.data(), g.w, g.h, g.w, ink.color, ink.opacity, ink.lut);
  });
}

float baseline_for(const TextStyle& st, float line_top, float line_height) {
  float asc = st.font->ascent(st.size), desc = st.font->descent(st.size);
  float half_leading = (line_height - (asc + desc)) / 2;
  return line_top + half_leading + asc;
}

std::string ellipsize(const TextStyle& st, std::string_view s, float max_w) {
  if (text_width(st, s) <= max_w) return std::string(s);
  const char* dots = "\xE2\x80\xA6";  // …
  float dw = text_width(st, dots);
  // Cortar en límites de carácter UTF-8 hasta que entre.
  std::vector<size_t> cuts;
  size_t i = 0;
  while (i < s.size()) {
    cuts.push_back(i);
    utf8_next(s.data(), s.size(), i);
  }
  for (size_t k = cuts.size(); k-- > 0;) {
    std::string_view head = s.substr(0, cuts[k]);
    if (text_width(st, head) + dw <= max_w) {
      std::string out(head);
      while (!out.empty() && out.back() == ' ') out.pop_back();
      return out + dots;
    }
  }
  return dots;
}

std::string ellipsize_middle(const TextStyle& st, std::string_view s, float max_w) {
  if (text_width(st, s) <= max_w) return std::string(s);
  const char* dots = "…";
  float room = max_w - text_width(st, dots);
  if (room <= 0) return dots;
  std::vector<size_t> cuts;
  size_t i = 0;
  while (i < s.size()) {
    cuts.push_back(i);
    utf8_next(s.data(), s.size(), i);
  }
  cuts.push_back(s.size());
  // La cola (el nombre del archivo) se lleva hasta el 60% del lugar; la cabeza, lo que sobra.
  size_t t = cuts.size() - 1;
  while (t > 0 && text_width(st, s.substr(cuts[t - 1])) <= room * 0.6f) --t;
  std::string_view tail = s.substr(cuts[t]);
  float left = room - text_width(st, tail);
  size_t h = 0;
  while (h + 1 < t && text_width(st, s.substr(0, cuts[h + 1])) <= left) ++h;
  return std::string(s.substr(0, cuts[h])) + dots + std::string(tail);
}

float ch_width(const TextStyle& st) { return st.font->advance('0', st.size); }

// --- Párrafos ----------------------------------------------------------------

namespace {

struct Word {
  int span;
  std::string text;
  float width;
  bool space_before;  // hay un espacio (colapsado) antes de esta palabra
};

}  // namespace

ParagraphLayout layout_paragraph(const std::vector<Span>& spans, const TextStyle& base, float max_w) {
  // 1. Partir en palabras, colapsando espacios como HTML.
  std::vector<Word> words;
  bool pending_space = false;
  for (int si = 0; si < (int)spans.size(); ++si) {
    const std::string& t = spans[si].text;
    size_t i = 0;
    while (i < t.size()) {
      if (t[i] == ' ' || t[i] == '\n' || t[i] == '\t') {
        pending_space = !words.empty();
        ++i;
        continue;
      }
      size_t j = i;
      while (j < t.size() && t[j] != ' ' && t[j] != '\n' && t[j] != '\t') ++j;
      std::string w = t.substr(i, j - i);
      words.push_back(Word{si, w, text_width(spans[si].style, w), pending_space});
      pending_space = false;
      i = j;
    }
    if (!words.empty() && words.back().span == si && spans[si].margin_right > 0) {
      words.back().width += spans[si].margin_right;
    }
  }

  // 2. Agrupar palabras pegadas (sin espacio entre medio): no se pueden separar entre líneas.
  ParagraphLayout lay;
  lay.line_height = base.line_height;
  lay.lines.emplace_back();
  float x = 0;
  size_t k = 0;
  while (k < words.size()) {
    size_t e = k + 1;
    float group_w = words[k].width;
    while (e < words.size() && !words[e].space_before) group_w += words[e++].width;
    float space = 0;
    if (words[k].space_before && !lay.lines.back().pieces.empty())
      space = text_width(spans[words[k].span].style, " ");
    if (!lay.lines.back().pieces.empty() && x + space + group_w > max_w) {
      lay.lines.back().width = x;
      lay.lines.emplace_back();
      x = 0;
      space = 0;
    }
    x += space;
    for (size_t m = k; m < e; ++m) {
      lay.lines.back().pieces.push_back({words[m].span, words[m].text, x});
      x += words[m].width;
    }
    k = e;
  }
  lay.lines.back().width = x;
  return lay;
}

void draw_paragraph(Canvas& cv, const std::vector<Span>& spans, const TextStyle& base, const ParagraphLayout& lay,
                    float x, float y) {
  for (size_t li = 0; li < lay.lines.size(); ++li) {
    float top = y + li * lay.line_height;
    float bl = std::round(baseline_for(base, top, lay.line_height));
    for (const auto& p : lay.lines[li].pieces) {
      const Span& sp = spans[p.span];
      draw_text(cv, sp.style, x + p.x, bl, p.text, sp.ink);
    }
  }
}
