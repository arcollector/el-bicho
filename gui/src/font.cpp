#include "gui/font.h"

#include <cmath>

#include "stb/stb_truetype.h"

struct Font::Impl {
  stbtt_fontinfo info{};
  bool ok = false;
  int asc = 0, desc = 0, gap = 0;
  std::unordered_map<uint64_t, Glyph> cache;
  std::unordered_map<uint32_t, int> index_cache;

  int index(uint32_t cp) {
    auto it = index_cache.find(cp);
    if (it != index_cache.end()) return it->second;
    int g = stbtt_FindGlyphIndex(&info, (int)cp);
    index_cache.emplace(cp, g);
    return g;
  }
  float scale(float px) const { return stbtt_ScaleForMappingEmToPixels(&info, px); }
};

Font::Font() : d_(new Impl) {}
Font::~Font() = default;

bool Font::load(const unsigned char* ttf, int index) {
  if (!ttf) return false;
  int off = stbtt_GetFontOffsetForIndex(ttf, index);
  if (off < 0 || !stbtt_InitFont(&d_->info, ttf, off)) return false;
  // Métricas verticales: si la fuente pide usar las "typo" (USE_TYPO_METRICS), como hace el navegador;
  // si no, las de la tabla hhea.
  stbtt_GetFontVMetrics(&d_->info, &d_->asc, &d_->desc, &d_->gap);
  d_->ok = true;
  return true;
}

float Font::ascent(float px) const { return d_->asc * d_->scale(px); }
float Font::descent(float px) const { return -d_->desc * d_->scale(px); }

bool Font::has(uint32_t cp) const { return d_->ok && d_->index(cp) != 0; }

Font* Font::resolve(uint32_t cp) {
  // Cadena de reserva con límite: puede haber ciclos (DM Sans -> Space Mono -> DM Sans).
  Font* f = this;
  for (int i = 0; i < 4 && f; ++i, f = f->fallback_)
    if (f->has(cp)) return f;
  if (Font* s = font_system_find(cp)) return s;
  return this;
}

float Font::advance(uint32_t cp, float px) const {
  int adv = 0, lsb = 0;
  stbtt_GetGlyphHMetrics(&d_->info, d_->index(cp), &adv, &lsb);
  return adv * d_->scale(px);
}

float Font::kern(uint32_t a, uint32_t b, float px) const {
  return stbtt_GetGlyphKernAdvance(&d_->info, d_->index(a), d_->index(b)) * d_->scale(px);
}

const Glyph& Font::glyph(uint32_t cp, float px, int subx) {
  int gi = d_->index(cp);
  uint64_t key = ((uint64_t)gi << 32) | ((uint64_t)std::lround(px * 64) << 2) | (uint64_t)(subx & 3);
  auto it = d_->cache.find(key);
  if (it != d_->cache.end()) return it->second;

  Glyph g;
  float s = d_->scale(px);
  float shift = subx * 0.25f;
  int x0, y0, x1, y1;
  stbtt_GetGlyphBitmapBoxSubpixel(&d_->info, gi, s, s, shift, 0, &x0, &y0, &x1, &y1);
  g.x0 = x0;
  g.y0 = y0;
  g.w = x1 - x0;
  g.h = y1 - y0;
  if (g.w > 0 && g.h > 0) {
    g.bmp.assign((size_t)g.w * g.h, 0);
    stbtt_MakeGlyphBitmapSubpixel(&d_->info, g.bmp.data(), g.w, g.h, g.w, s, s, shift, 0, gi);
  }
  return d_->cache.emplace(key, std::move(g)).first->second;
}

uint32_t utf8_next(const char* s, size_t n, size_t& i) {
  unsigned char c = (unsigned char)s[i++];
  if (c < 0x80) return c;
  int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : -1;
  if (extra < 0) return 0xFFFD;
  uint32_t cp = c & (0x3F >> extra);
  for (int k = 0; k < extra; ++k) {
    if (i >= n || ((unsigned char)s[i] & 0xC0) != 0x80) return 0xFFFD;
    cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
  }
  return cp;
}
