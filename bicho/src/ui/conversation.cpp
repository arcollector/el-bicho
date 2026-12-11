#include "ui/conversation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "ui/markup.h"
#include "ui/ui.h"

namespace {

// Medianoche (hora local) del día de `t`.
int64_t local_midnight(int64_t t) {
  std::time_t tt = (std::time_t)t;
  std::tm tm = *std::localtime(&tt);  // solo desde el hilo de la ventana
  tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return (int64_t)std::mktime(&tm);
}

// "hace un minuto", "hace una hora", "hace 10 minutos".
std::string plural(int64_t n, const char* one, const char* many) {
  return "hace " + std::string(n == 1 ? one : std::to_string(n) + " " + many);
}

// Íconos del pie de cada respuesta (Material Symbols, assets/gen/icons.ttf).
constexpr uint32_t kFootIcons[FOOT_ACTIONS] = {0xE14D /* content_copy */, 0xF097 /* edit */, 0xE92E /* delete */};
constexpr uint32_t ICON_SPEED = 0xE9E4, ICON_TOLL = 0xE8E0, ICON_TIMER = 0xE425;
constexpr int kFootIcon = 16, kFootIconGap = 8, kFootGap = 16, kFootStatGap = 12;
constexpr int kFootLine2 = 2;  // entre las dos líneas del pie

}  // namespace

std::string answer_time(double total_ms) {
  if (total_ms <= 0) return "";
  long s = std::lround(total_ms / 1000.0);
  if (s < 1) s = 1;
  char buf[48];
  if (s < 60) std::snprintf(buf, sizeof buf, "%ld s en responder", s);
  else std::snprintf(buf, sizeof buf, "%ld min %ld s en responder", s / 60, s % 60);
  return buf;
}

std::string tok_rate(int tokens, double gen_ms) {
  if (tokens <= 0 || gen_ms <= 0) return "";
  double r = tokens / (gen_ms / 1000.0);
  char buf[32];
  // Con coma decimal por debajo de 10 ("4,8 tok/s"); arriba, entero ("48 tok/s").
  if (r < 9.95) {
    std::snprintf(buf, sizeof buf, "%.1f tok/s", r);
    for (char* p = buf; *p; ++p)
      if (*p == '.') *p = ',';
  } else {
    std::snprintf(buf, sizeof buf, "%.0f tok/s", r);
  }
  return buf;
}

// "15.200 → 340 tokens": lo que leyó y lo que escribió (sin lo leído, "340 tokens"). Con punto de miles.
std::string tok_count(int in, int out) {
  auto group = [](int n) {
    std::string s = std::to_string(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ".");
    return s;
  };
  return (in > 0 ? group(in) + " \xE2\x86\x92 " : "") + group(out) + " tokens";
}

int Conversation::request_of(int k) const {
  for (int i = std::min(k, (int)msgs.size() - 1); i >= 0; --i)
    if (msgs[i].kind == Message::User) return i;
  return -1;
}

int Conversation::answer_end(int k) const {
  int i = k;
  while (i + 1 < (int)msgs.size() && msgs[i + 1].kind != Message::User) ++i;
  return i;
}

std::string Conversation::answer_text(int k) const {
  int from = request_of(k) + 1, to = answer_end(k);
  std::string out;
  for (int i = from; i <= to && i < (int)msgs.size(); ++i) {
    const Message& m = msgs[i];
    if (m.kind == Message::User) continue;
    if (!out.empty()) out += "\n\n";
    out += m.lay.slice(m.rich.text, 0, m.lay.chars());
  }
  return out;
}

std::string time_ago(int64_t t, int64_t now) {
  int64_t d = std::max<int64_t>(1, now - t);
  if (d < 60) return "hace un instante";
  if (d < 3600) return plural(d / 60, "un minuto", "minutos");
  // Días de calendario (no de 24 horas): ayer a la noche es "ayer" aunque hayan pasado 2 horas.
  int64_t days = (int64_t)std::llround((local_midnight(now) - local_midnight(t)) / 86400.0);
  std::time_t tt = (std::time_t)t;
  std::tm tm = *std::localtime(&tt);
  if (days <= 0) return plural(d / 3600, "una hora", "horas");
  char buf[32];
  if (days == 1) {
    std::snprintf(buf, sizeof buf, "ayer %02d:%02d", tm.tm_hour, tm.tm_min);
    return buf;
  }
  if (days < 7) return plural(days, "un d\xC3\xAD" "a", "d\xC3\xAD" "as");
  static const char* kMonths[] = {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"};
  std::time_t nn = (std::time_t)now;
  int this_year = std::localtime(&nn)->tm_year;
  if (tm.tm_year == this_year) std::snprintf(buf, sizeof buf, "%d %s", tm.tm_mday, kMonths[tm.tm_mon]);
  else std::snprintf(buf, sizeof buf, "%d %s %d", tm.tm_mday, kMonths[tm.tm_mon], tm.tm_year + 1900);
  return buf;
}

namespace {

constexpr float MD = 16, XL = 32, SM = 8, XS = 4;
constexpr float kTrackLine = 20;  // mono-sm (16) + gap-1 (4) entre temas
constexpr float kModesH = 16;
constexpr float kWheelStep = 48;  // píxeles por muesca de la rueda

// Separación entre un mensaje y el siguiente (sacada del mock).
float gap_between(const Message& a, const Message& b) {
  if (a.kind == Message::Bicho && b.kind == Message::Tracks) return MD;
  return XL;
}

const char* kModes[2] = {"reemplazar lista", "encolar (/ADD)"};

}  // namespace

void Conversation::add(Message m) {
  bool stick = msgs.empty() || at_bottom();
  msgs.push_back(std::move(m));
  dirty_ = true;
  if (stick) scroll = 1e9f;  // se ajusta en layout()
}

void Conversation::remove(int i) {
  if (i < 0 || i >= (int)msgs.size()) return;
  msgs.erase(msgs.begin() + i);
  anchor = caret = ConvoPos{};
  hover_msg = hover_link = -1;
  dirty_ = true;
}

void Conversation::clear() {
  msgs.clear();
  anchor = caret = ConvoPos{};
  scroll = 0;
  dirty_ = true;
}

void Conversation::layout(const Ui& ui, float width) {
  if (!dirty_ && width == width_) return;
  bool stick = at_bottom() || scroll >= 1e8f;
  width_ = width;
  dirty_ = false;

  MarkupStyles bicho{ui.body_md, ui.body_md_bold, ui.mono_md, InkRole::Text2};
  float user_w = std::min(width, 65 * ch_width(ui.body_lg));  // max-w-prose
  float bicho_w = std::min(width, 65 * ch_width(ui.body_md));
  float mark_w = text_width(ui.mono_sm, ">") + SM;
  TextStyle track = ui.mono_sm;
  track.line_height = kTrackLine;

  float y = 0;
  for (size_t i = 0; i < msgs.size(); ++i) {
    Message& m = msgs[i];
    if (m.rich.chars == 0 || m.rich.text.empty()) {
      m.rich.clear();
      switch (m.kind) {
        case Message::User:
          m.rich.append(m.src, ui.body_lg, InkRole::Text);
          break;
        case Message::Bicho:
          markup_append(m.rich, m.src, bicho);
          break;
        case Message::Tracks:
          for (size_t k = 0; k < m.tracks.size(); ++k) {
            m.rich.append(m.tracks[k], track, InkRole::Text);
            if (k + 1 < m.tracks.size()) m.rich.append("\n", track, InkRole::Text);
          }
          break;
      }
    }
    switch (m.kind) {
      case Message::User:
        m.lay = layout_rich(m.rich, ui.body_lg, user_w, mark_w);
        m.text_h = m.h = m.lay.height;
        break;
      case Message::Bicho:
        m.lay = layout_rich(m.rich, ui.body_md, bicho_w);
        m.text_h = m.h = m.lay.height;
        break;
      case Message::Tracks:
        m.lay = layout_rich(m.rich, track, width);
        m.text_h = m.lay.height - (kTrackLine - 16);  // la última línea no lleva el gap de abajo
        m.h = m.text_h + MD + kModesH;
        break;
    }
    // Modelo y hora, debajo de la última parte de cada respuesta (gap-md después de los modos,
    // gap-xs pegado al texto).
    m.foot_y = -1;
    bool last_of_answer = m.kind != Message::User && (i + 1 == msgs.size() || msgs[i + 1].kind == Message::User);
    if (last_of_answer && (!m.meta.empty() || m.time != 0)) {
      m.foot_y = m.h + (m.kind == Message::Tracks ? MD : SM);
      m.h = m.foot_y + 16;
      // Segunda línea: cuánto tardó, tok/s y tokens.
      if (m.total_ms > 0 || !tok_rate(m.tokens, m.gen_ms).empty()) m.h += kFootLine2 + 16;
    }
    if (i > 0) y += gap_between(msgs[i - 1], m);
    m.y = y;
    y += m.h;
  }
  content_h_ = y;
  if (stick) scroll = 1e9f;
  clamp_scroll();
}

void Conversation::set_view_height(float h) {
  bool stick = at_bottom();
  view_h_ = h;
  if (stick) scroll = 1e9f;
  clamp_scroll();
}

int64_t Conversation::newest_time() const {
  int64_t t = 0;
  for (const Message& m : msgs)
    if (m.foot_y >= 0) t = std::max(t, m.time);
  return t;
}

void Conversation::clamp_scroll() { scroll = std::clamp(scroll, 0.0f, std::max(0.0f, content_h_ - view_h_)); }

void Conversation::scroll_by(float notches) {
  scroll -= notches * kWheelStep;
  clamp_scroll();
}

void Conversation::scroll_to_bottom() {
  scroll = 1e9f;
  clamp_scroll();
}

// --- Hit-test y selección --------------------------------------------------------

namespace {
// Las listas de temas se dibujan 2 px más arriba: el interlineado de 20 centra el texto,
// pero en el mock cada tema es una línea de 16 con 4 de separación debajo.
float text_dy(const Message& m) { return m.kind == Message::Tracks ? -(kTrackLine - 16) / 2 : 0; }
}  // namespace

ConvoPos Conversation::hit(float x, float y) const {
  float cy = y + scroll;
  if (msgs.empty()) return {};
  for (int k = 0; k < (int)msgs.size(); ++k) {
    const Message& m = msgs[k];
    if (cy < m.y) {
      // En el hueco antes de este mensaje: final del anterior.
      if (k == 0) return {0, 0};
      return {k - 1, msgs[k - 1].lay.chars()};
    }
    if (cy < m.y + m.h) {
      if (cy >= m.y + m.text_h) return {k, m.lay.chars()};  // fila de modos
      return {k, m.lay.hit(x, cy - m.y - text_dy(m))};
    }
  }
  return {(int)msgs.size() - 1, msgs.back().lay.chars()};
}

std::string Conversation::link_at(float x, float y, int* msg, int* link) const {
  float cy = y + scroll;
  for (int k = 0; k < (int)msgs.size(); ++k) {
    const Message& m = msgs[k];
    if (cy < m.y || cy >= m.y + m.text_h || m.rich.links.empty()) continue;
    int ch = m.lay.char_at(x, cy - m.y - text_dy(m));
    if (ch < 0) return {};
    int l = m.rich.run_at(ch).link;
    if (l < 0) return {};
    if (msg) *msg = k;
    if (link) *link = l;
    return m.rich.links[l];
  }
  return {};
}

bool Conversation::text_at(float x, float y) const {
  float cy = y + scroll;
  for (const Message& m : msgs)
    if (cy >= m.y && cy < m.y + m.text_h) return x >= 0 && x < m.lay.max_w;
  return false;
}

void Conversation::mouse_down(float x, float y, int clicks, bool shift) {
  ConvoPos p = hit(x, y);
  drag_mode_ = std::min(clicks, 3);
  if (clicks >= 2 && !msgs.empty()) {
    int a, b;
    if (clicks == 2) word_range(msgs[p.msg].lay, p.ch, a, b);
    else para_range(msgs[p.msg].lay, p.ch, a, b);
    drag_a_ = {p.msg, a};
    drag_b_ = {p.msg, b};
    anchor = drag_a_;
    caret = drag_b_;
    return;
  }
  caret = p;
  if (!shift) anchor = p;
}

void Conversation::mouse_drag(float x, float y) {
  ConvoPos p = hit(x, y);
  if (drag_mode_ >= 2 && !msgs.empty()) {
    int a, b;
    if (drag_mode_ == 2) word_range(msgs[p.msg].lay, p.ch, a, b);
    else para_range(msgs[p.msg].lay, p.ch, a, b);
    if (p < drag_a_) {
      anchor = drag_b_;
      caret = {p.msg, a};
    } else {
      anchor = drag_a_;
      caret = std::max(ConvoPos{p.msg, b}, drag_b_);
    }
    return;
  }
  caret = p;
}

void Conversation::select_all() {
  if (msgs.empty()) return;
  anchor = {0, 0};
  caret = {(int)msgs.size() - 1, msgs.back().lay.chars()};
}

std::string Conversation::selected_text() const {
  if (!has_selection()) return {};
  ConvoPos a = std::min(anchor, caret), b = std::max(anchor, caret);
  std::string out;
  for (int k = a.msg; k <= b.msg && k < (int)msgs.size(); ++k) {
    const Message& m = msgs[k];
    int from = k == a.msg ? a.ch : 0;
    int to = k == b.msg ? b.ch : m.lay.chars();
    if (k > a.msg) out += "\n\n";
    out += m.lay.slice(m.rich.text, from, to);
  }
  return out;
}

// --- Dibujo ------------------------------------------------------------------------

void Conversation::draw(Canvas& cv, Ui& ui, const Theme& th, const Rect& view, int hover_zone, int zone_base,
                        int act_base) const {
  cv.push_clip(view);
  int64_t now = (int64_t)std::time(nullptr);
  ConvoPos a = std::min(anchor, caret), b = std::max(anchor, caret);
  float x = (float)view.x;
  for (int k = 0; k < (int)msgs.size(); ++k) {
    const Message& m = msgs[k];
    float top = view.y + m.y - scroll;
    if (top > view.bottom()) break;
    if (top + m.h < view.y) continue;

    RichDraw d;
    d.theme = &th;
    if (k >= a.msg && k <= b.msg && a != b) {
      d.sel_a = k == a.msg ? a.ch : 0;
      d.sel_b = k == b.msg ? b.ch : m.lay.chars();
    }
    if (k == hover_msg) d.hover_link = hover_link;

    if (m.kind == Message::User) {
      // ">" en mono, gris, sobre la línea base de la primera línea.
      draw_text(cv, ui.mono_sm, x, top + m.lay.lines[0].baseline, ">", Ink{th.text2, 1.0f, th.text_lut});
    }
    draw_rich(cv, m.rich, m.lay, x, top + text_dy(m), d);

    if (m.kind == Message::Tracks) {
      float my = top + m.text_h + MD;
      float bl = std::round(baseline_for(ui.mono_sm, my));
      Gui g{cv, th, ui.zones_, hover_zone};
      g.modes(ui.mono_sm, x, bl, {kModes[0], kModes[1]}, m.mode, false, zone_base + 2 * k);
    }
    if (m.foot_y >= 0) {
      // Copiar · editar el pedido · borrar, después "ollama · qwen3 4B · hace un instante"; abajo, alineado
      // con el modelo, "⏱ 15 s en responder  ⏲ 48 tok/s  ◎ 824 tokens". Líneas de 16, en gris (los íconos
      // se oscurecen con el mouse).
      float fy = top + m.foot_y;
      float fx = x;
      // Los íconos van centrados con el medio de las cifras del texto (no con la caja de la línea: así
      // quedan a la altura de lo que se lee).
      float bl = std::round(baseline_for(ui.mono_sm, fy));
      const Glyph& digit = ui.mono_sm.font->glyph('0', ui.mono_sm.size, 0);
      float mid = digit.y0 / 2.0f;  // del medio de un "0" a la línea base (negativo: arriba)
      auto icon_y = [&](float baseline, const Glyph& g) { return (int)std::round(baseline + mid - g.h / 2.0f); };
      for (int a = 0; a < FOOT_ACTIONS; ++a) {
        int zone = act_base + FOOT_ACTIONS * k + a;
        Rect box{(int)std::round(fx), (int)std::round(fy), kFootIcon, kFootIcon};
        const Glyph& g = ui.icon_14.font->glyph(kFootIcons[a], ui.icon_14.size, 0);
        if (!g.bmp.empty())
          cv.blend_mask(box.x + (box.w - g.w + 1) / 2, icon_y(bl, g), g.bmp.data(), g.w, g.h, g.w,
                        hover_zone == zone ? th.text : th.text2, 1.0f);
        Rect hit = Rect{box.x - 2, box.y - 2, box.w + 4, box.h + 4}.intersect(view);
        if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, zone);
        fx += kFootIcon + kFootIconGap;
      }
      fx += kFootGap - kFootIconGap;
      std::string f = m.meta;
      if (m.time) f += (f.empty() ? "" : " \xC2\xB7 ") + time_ago(m.time, now);
      Ink ink{th.text2, 1.0f, th.text_lut};
      // Como un space-between: los íconos a la izquierda; el modelo y la hora contra el borde derecho.
      float right = x + width_;
      f = ellipsize(ui.mono_sm, f, std::max(0.0f, right - fx));
      draw_text(cv, ui.mono_sm, right - text_width(ui.mono_sm, f), bl, f, ink);
      std::string rate = tok_rate(m.tokens, m.gen_ms);
      std::vector<std::pair<uint32_t, std::string>> stats;
      std::string took = answer_time(m.total_ms);
      if (!took.empty()) stats.push_back({ICON_TIMER, took});
      if (!rate.empty()) {
        stats.push_back({ICON_SPEED, rate});
        stats.push_back({ICON_TOLL, tok_count(m.tokens_in, m.tokens)});
      }
      fy += 16 + kFootLine2;
      bl = std::round(baseline_for(ui.mono_sm, fy));
      // Abajo, también contra el borde derecho. Lo que no entra, no va (se sacan desde el final).
      auto stats_w = [&] {
        float w = 0;
        for (size_t s = 0; s < stats.size(); ++s) w += (s ? kFootStatGap : 0) + 12 + XS + text_width(ui.mono_sm, stats[s].second);
        return w;
      };
      while (stats.size() > 1 && stats_w() > width_) stats.pop_back();
      fx = right - stats_w();
      for (size_t s = 0; s < stats.size(); ++s) {
        if (s) fx += kFootStatGap;
        const Glyph& g = ui.icon_12.font->glyph(stats[s].first, ui.icon_12.size, 0);
        if (!g.bmp.empty())
          cv.blend_mask((int)std::round(fx) + (12 - g.w + 1) / 2, icon_y(bl, g),
                        g.bmp.data(), g.w, g.h, g.w, th.text2, 1.0f);
        fx += 12 + XS;
        fx += draw_text(cv, ui.mono_sm, fx, bl, stats[s].second, ink);
      }
    }
  }

  cv.pop_clip();

  // Barra de scroll fina en el margen derecho, solo si no entra todo.
  if (content_h_ > view_h_ + 0.5f && view_h_ > 0) {
    float frac = view_h_ / content_h_;
    int bh = std::max(24, (int)std::round(view.h * frac));
    int by = view.y + (int)std::round((view.h - bh) * (scroll / (content_h_ - view_h_)));
    cv.fill_rect(Rect{view.right() + 14, by, 3, bh}, th.line);
  }
}
