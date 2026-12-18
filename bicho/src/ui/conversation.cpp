#include "ui/conversation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "core/i18n.h"
#include "core/strutil.h"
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


// Íconos del pie de cada respuesta (Material Symbols, assets/gen/icons.ttf).
constexpr uint32_t kFootIcons[FOOT_ACTIONS] = {0xE14D /* content_copy */, 0xF097 /* edit */, 0xE92E /* delete */,
                                               0xE5D5 /* refresh */};
constexpr uint32_t ICON_SPEED = 0xE9E4, ICON_TOLL = 0xE8E0, ICON_TIMER = 0xE425;
constexpr int kFootIcon = 16, kFootIconGap = 8, kFootGap = 16, kFootStatGap = 12;
constexpr int kFootLine2 = 2;  // entre las dos líneas del pie
// Los botones de abajo de una respuesta (mock: px-2.5 py-1 rounded-lg border, gap-1.5, ícono + mono-sm).
constexpr uint32_t ICON_PLAY = 0xE037, ICON_PLAYLIST_ADD = 0xE03B, ICON_LIBRARY = 0xE030, ICON_CHECK = 0xE668;
constexpr float kQuickH = 26, kQuickPadX = 10, kQuickIcon = 14, kQuickGap = 6, kQuickTop = 10;

std::string g_player;  // "winamp": para "sonando en winamp"

}  // namespace

std::string answer_time(double total_ms) {
  if (total_ms <= 0) return "";
  long s = std::lround(total_ms / 1000.0);
  if (s < 1) s = 1;
  if (s < 60) return t("foot.answer_s", {{"s", std::to_string(s)}});
  return t("foot.answer_min", {{"min", std::to_string(s / 60)}, {"s", std::to_string(s % 60)}});
}

std::string tok_rate(int tokens, double gen_ms) {
  if (tokens <= 0 || gen_ms <= 0) return "";
  double r = tokens / (gen_ms / 1000.0);
  // Con un decimal por debajo de 10 ("4,8 tok/s"); arriba, entero ("48 tok/s").
  return (r < 9.95 ? num1(r) : num(std::llround(r))) + " tok/s";
}

// "15.200 → 340 tokens": lo que leyó y lo que escribió (sin lo leído, "340 tokens"). Con el separador de miles del idioma.
std::string tok_count(int in, int out) {
  return (in > 0 ? num(in) + " \xE2\x86\x92 " : "") + num(out) + " tokens";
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

// Lo que se copia de una lista: un renglón por tema.
static std::string list_text(const Message& m) {
  std::string out;
  for (const std::string& l : m.tracks) out += (out.empty() ? "" : "\n") + l;
  return out;
}

std::string list_meta(const Message& m) {
  int total = 0;
  for (const MsgTrack& tr : m.play) total += std::max(0, tr.duration_s);
  std::string own = m.own ? t("list.own") + " \xC2\xB7 " : "";
  if (m.own && m.play.empty()) return own + t("list.own_empty");
  std::string s = own + t("common.tracks", (int64_t)(m.play.empty() ? m.tracks.size() : m.play.size()));
  return total > 0 ? s + " \xC2\xB7 " + format_time(total) : s;
}

std::string Conversation::answer_text(int k) const {
  int from = request_of(k) + 1, to = answer_end(k);
  std::string out;
  for (int i = from; i <= to && i < (int)msgs.size(); ++i) {
    const Message& m = msgs[i];
    if (m.kind == Message::User) continue;
    if (!out.empty()) out += "\n\n";
    out += m.kind == Message::Tracks ? list_text(m) : m.lay.slice(m.rich.text, 0, m.lay.chars());
  }
  return out;
}

std::string time_ago(int64_t when, int64_t now) {
  int64_t d = std::max<int64_t>(1, now - when);
  if (d < 60) return t("time.now");
  if (d < 3600) return t("time.minutes", d / 60);
  // Días de calendario (no de 24 horas): ayer a la noche es "ayer" aunque hayan pasado 2 horas.
  int64_t days = (int64_t)std::llround((local_midnight(now) - local_midnight(when)) / 86400.0);
  std::time_t tt = (std::time_t)when;
  std::tm tm = *std::localtime(&tt);
  if (days <= 0) return t("time.hours", d / 3600);
  char hm[16];
  std::snprintf(hm, sizeof hm, "%02d:%02d", tm.tm_hour, tm.tm_min);
  if (days == 1) return t("time.yesterday", {{"time", hm}});
  if (days < 7) return t("time.days", days);
  // Los meses van en una sola clave, separados por coma ("ene,feb,...").
  std::vector<std::string> months = split(t("time.months"), ',');
  std::string month = tm.tm_mon < (int)months.size() ? months[tm.tm_mon] : std::to_string(tm.tm_mon + 1);
  std::time_t nn = (std::time_t)now;
  int this_year = std::localtime(&nn)->tm_year;
  std::string day = std::to_string(tm.tm_mday);
  if (tm.tm_year == this_year) return t("time.date", {{"day", day}, {"month", month}});
  return t("time.date_year", {{"day", day}, {"month", month}, {"year", std::to_string(tm.tm_year + 1900)}});
}

namespace {

constexpr float MD = 16, XL = 32, SM = 8, XS = 4;
constexpr float kWheelStep = 48;  // píxeles por muesca de la rueda
// Medidas del mock (mockups/el_bicho_dj_cola_winamp.html).
constexpr float kAvatar = 40;                     // la carita del bicho: w-10 h-10, redonda
constexpr float kIndent = kAvatar + MD;           // las respuestas, a la derecha de la carita (gap-md)
constexpr float kBubbleMax = 512;                 // tu mensaje: max-w-lg
constexpr float kBubblePadX = 16, kBubblePadY = 10;  // px-4 py-2.5
constexpr float kBusyDots = 16, kBusyX = 28;  // el globo pasando a texto: tres puntitos de 4 (gap 2) y la ✕
constexpr float kListH = 28, kListPad = 10;       // la pastilla de una lista: "‹ 5 temas · 18:24"

// Separación entre un mensaje y el siguiente (sacada del mock).
float gap_between(const Message& a, const Message& b) {
  if (a.kind == Message::Bicho && b.kind == Message::Tracks) return SM;
  return XL;
}

}  // namespace

void quick_set_player(const std::string& name) { g_player = name; }

std::string quick_label(const QuickAction& a) {
  if (!a.done) return a.label;
  switch (a.kind) {
    case QuickAction::Play: return t("answer.done_play", {{"player", g_player}});
    case QuickAction::Queue: return t("answer.done_queue");
    case QuickAction::Band: return t("answer.done_band");
  }
  return a.label;
}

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

  // Lo del bicho en gris, con las negritas en amarillo (font-extrabold text-primary del mock).
  MarkupStyles bicho{ui.body_md, ui.body_md_bold, ui.mono_md, InkRole::Text2, true};
  float body_w = std::max(80.0f, width - kIndent);
  float user_max = std::min(kBubbleMax, width) - 2 * (kBubblePadX + 1);
  float bicho_w = std::min(body_w, 65 * ch_width(ui.body_md));  // max-w-prose

  float y = 0;
  bool answer_starts = true;  // lo que viene es la primera parte de una respuesta
  for (size_t i = 0; i < msgs.size(); ++i) {
    Message& m = msgs[i];
    if (m.rich.chars == 0 || m.rich.text.empty()) {
      m.rich.clear();
      switch (m.kind) {
        case Message::User:
          m.rich.append(m.src, ui.body_md, InkRole::Text);
          break;
        case Message::Bicho:
          markup_append(m.rich, m.src, bicho);
          break;
        case Message::Tracks:
          break;  // los temas están en la columna
      }
    }
    m.avatar = m.kind != Message::User && answer_starts;
    answer_starts = m.kind == Message::User;
    switch (m.kind) {
      case Message::User:
        // Burbuja a la derecha, del ancho del texto (hasta max-w-lg), con borde de 1.
        m.lay = layout_rich(m.rich, ui.body_md, user_max);
        m.box_w = std::ceil(std::min(user_max, m.lay.width)) + 2 * (kBubblePadX + 1);
        m.tx = width - m.box_w + 1 + kBubblePadX;
        m.ty = 1 + kBubblePadY;
        m.text_h = m.h = m.lay.height + 2 * (kBubblePadY + 1);
        if (m.busy) {  // los puntitos y la ✕, sin texto
          m.box_w = 2 * (kBubblePadX + 1) + kBusyDots + SM + kBusyX;
          m.tx = width - m.box_w + 1 + kBubblePadX;
          m.text_h = m.h = kBusyX + 2 * (kBubblePadY - 4 + 1);
        }
        break;
      case Message::Bicho:
        m.lay = layout_rich(m.rich, ui.body_md, bicho_w);
        m.tx = kIndent;
        m.ty = 0;
        m.text_h = m.h = m.lay.height;
        if (m.busy) m.text_h = m.h = kAvatar;  // el bicho bailando, los puntitos y la ✕
        // Los botones, debajo del texto, de izquierda a derecha; los que no entran, al renglón de abajo.
        m.quick.clear();
        if (!m.busy && !m.actions.empty()) {
          float qx = 0, qy = m.h + kQuickTop;
          for (size_t q = 0; q < m.actions.size() && q < (size_t)kQuickMax; ++q) {
            float w = std::ceil(2 * (1 + kQuickPadX) + kQuickIcon + XS + text_width(ui.mono_sm, quick_label(m.actions[q])));
            if (qx > 0 && qx + w > bicho_w) {
              qx = 0;
              qy += kQuickH + kQuickGap;
            }
            m.quick.push_back({kIndent + qx, qy, w});
            qx += w + kQuickGap;
          }
          m.h = qy + kQuickH;
        }
        break;
      case Message::Tracks:
        // La lista está en la columna: acá va una pastilla que la muestra.
        m.lay = layout_rich(m.rich, ui.body_md, bicho_w);
        m.tx = kIndent;
        m.ty = 0;
        m.box_w = std::ceil(1 + kListPad - 4 + 14 + XS + text_width(ui.mono_sm, list_meta(m)) + kListPad + 1);
        m.text_h = m.h = kListH;
        break;
    }
    // Modelo y hora, debajo de la última parte de cada respuesta (gap-md después de los modos,
    // gap-xs pegado al texto).
    m.foot_y = -1;
    bool last_of_answer = m.kind != Message::User && (i + 1 == msgs.size() || msgs[i + 1].kind == Message::User);
    if (last_of_answer && (!m.meta.empty() || m.time != 0)) {
      m.foot_y = m.h + SM;
      m.h = m.foot_y + 16;
      // Segunda línea: cuánto tardó, tok/s y tokens.
      if (m.total_ms > 0 || !tok_rate(m.tokens, m.gen_ms).empty()) m.h += kFootLine2 + 16;
    }
    // Debajo de cada pedido (contra la derecha, como el globo): copiar y volver a mandar.
    if (m.kind == Message::User && !m.busy) {
      m.foot_y = m.h + XS;
      m.h = m.foot_y + 16;
    }
    if (m.avatar) m.h = std::max(m.h, kAvatar);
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
      if (cy >= m.y + m.text_h) return {k, m.lay.chars()};
      return {k, m.lay.hit(x - m.tx, cy - m.y - m.ty)};
    }
  }
  return {(int)msgs.size() - 1, msgs.back().lay.chars()};
}

std::string Conversation::link_at(float x, float y, int* msg, int* link) const {
  float cy = y + scroll;
  for (int k = 0; k < (int)msgs.size(); ++k) {
    const Message& m = msgs[k];
    if (cy < m.y || cy >= m.y + m.text_h || m.rich.links.empty()) continue;
    int ch = m.lay.char_at(x - m.tx, cy - m.y - m.ty);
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
    if (cy >= m.y && cy < m.y + m.text_h) return x >= m.tx && x < m.tx + m.lay.max_w;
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
    // Una lista va entera si la selección sale de ella o la atraviesa.
    out += m.kind == Message::Tracks ? (a.msg != b.msg ? list_text(m) : "") : m.lay.slice(m.rich.text, from, to);
  }
  return out;
}

// --- Dibujo ------------------------------------------------------------------------

void Conversation::draw(Canvas& cv, Ui& ui, const Theme& th, const Rect& view, int hover_zone, int list_base,
                        int act_base, int quick_base) const {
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

    if (m.avatar) {
      // La carita del bicho en un círculo (bg-surface-container-high, p-1).
      float cx = x + kAvatar / 2, cy = top + kAvatar / 2;
      cv.fill_ring(cx, cy, 0, kAvatar / 2, th.raised);
      const Image& face = m.busy && !ui.dance.empty()
                              ? ui.dance[(size_t)(m.busy_ms * Ui::kDanceFps / 1000.0) % ui.dance.size()]
                              : ui.avatar;
      if (!face.empty())
        cv.draw_image(face, (int)std::round(cx - face.w / 2.0f), (int)std::round(cy - face.h / 2.0f));
    }
    if (m.kind == Message::User) {
      // Tu mensaje: burbuja a la derecha, redondeada salvo la esquina de abajo a la derecha (rounded-br-sm).
      Rect box{(int)std::round(x + width_ - m.box_w), (int)std::round(top), (int)m.box_w, (int)std::round(m.text_h)};
      cv.fill_round_rect(box, 16, 16, 4, 16, th.raised);
      cv.stroke_round_rect(box, 16, 16, 4, 16, th.line);
      if (m.busy) {
        float cy = box.y + box.h / 2.0f;
        // animate-pulse (opacidad 1 → 0,5 → 1 en 2 s), corridos 150 ms.
        for (int i = 0; i < 3; ++i) {
          float op = 0.75f + 0.25f * (float)std::cos((m.busy_ms - 150.0 * i) / 2000.0 * 6.2831853);
          Rect dot{(int)std::round(x + m.tx) + 6 * i, (int)std::round(cy) - 2, 4, 4};
          cv.fill_round_rect(dot, 2, th.accent, op);
        }
        Rect xb{(int)std::round(x + m.tx + kBusyDots + SM), (int)std::round(cy - kBusyX / 2), (int)kBusyX, (int)kBusyX};
        bool hot = hover_zone == Z_STT_CANCEL;
        cv.fill_round_rect(xb, 8, th.bg);
        cv.stroke_round_rect(xb, 8, hot ? th.text2 : th.line);
        const Glyph& g = ui.icon_14.font->glyph(0xE5CD, ui.icon_14.size, 0);  // close
        if (!g.bmp.empty())
          cv.blend_mask(xb.x + (xb.w - g.w) / 2, xb.y + (xb.h - g.h) / 2, g.bmp.data(), g.w, g.h, g.w, hot ? th.text : th.text2, 1.0f);
        Rect hit = xb.intersect(view);
        if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, Z_STT_CANCEL);
      }
    } else if (m.kind == Message::Bicho && m.busy) {
      // Pensando: los tres puntitos y la ✕, a la altura de la carita.
      float cy = top + kAvatar / 2;
      for (int i = 0; i < 3; ++i) {
        float op = 0.75f + 0.25f * (float)std::cos((m.busy_ms - 150.0 * i) / 2000.0 * 6.2831853);
        Rect dot{(int)std::round(x + m.tx) + 6 * i, (int)std::round(cy) - 2, 4, 4};
        cv.fill_round_rect(dot, 2, th.accent, op);
      }
      Rect xb{(int)std::round(x + m.tx + kBusyDots + SM), (int)std::round(cy - kBusyX / 2), (int)kBusyX, (int)kBusyX};
      bool hot = hover_zone == Z_BRAIN_CANCEL;
      cv.fill_round_rect(xb, 8, th.bg);
      cv.stroke_round_rect(xb, 8, hot ? th.text2 : th.line);
      const Glyph& g = ui.icon_14.font->glyph(0xE5CD, ui.icon_14.size, 0);  // close
      if (!g.bmp.empty())
        cv.blend_mask(xb.x + (xb.w - g.w) / 2, xb.y + (xb.h - g.h) / 2, g.bmp.data(), g.w, g.h, g.w, hot ? th.text : th.text2, 1.0f);
      Rect hit = xb.intersect(view);
      if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, Z_BRAIN_CANCEL);
    } else if (m.kind == Message::Tracks) {
      // "‹ 5 temas · 18:24": la lista, a la columna. En amarillo si es la que está ahí.
      Rect pill{(int)std::round(x + kIndent), (int)std::round(top), (int)m.box_w, (int)kListH};
      int z = list_base + k;
      bool shown = k == shown_list, hot = hover_zone == z;
      bool selected = a.msg != b.msg && k >= a.msg && k <= b.msg;
      if (selected || shown) cv.fill_round_rect(pill, 8, selected ? th.selection : th.accent_bg);
      cv.stroke_round_rect(pill, 8, shown ? th.accent : hot ? th.text2 : th.line, 1.0f, shown ? 0.6f : 1.0f);
      Color c = shown ? th.accent_fg : hot ? th.text : th.text2;
      const Glyph& g = ui.icon_14.font->glyph(0xE5CB, ui.icon_14.size, 0);  // chevron_left
      float ix = pill.x + 1 + kListPad - 4;
      if (!g.bmp.empty())
        cv.blend_mask((int)ix + (14 - g.w) / 2, pill.y + (pill.h - g.h) / 2, g.bmp.data(), g.w, g.h, g.w, c, 1.0f);
      draw_text(cv, ui.mono_sm, ix + 14 + XS, std::round(baseline_for(ui.mono_sm, pill.y + (kListH - 16) / 2)), list_meta(m),
                Ink{c, 1.0f, th.text_lut});
      Rect hit = pill.intersect(view);
      if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, z);
    }
    draw_rich(cv, m.rich, m.lay, x + m.tx, top + m.ty, d);

    // Los botones: el primero, si pone música, en amarillo (bg-primary-container); los otros, grises.
    // Clickeado: ✓ y lo que pasó, con borde amarillo.
    for (size_t q = 0; q < m.quick.size() && q < m.actions.size(); ++q) {
      const QuickAction& qa = m.actions[q];
      const Message::QuickBox& qb = m.quick[q];
      Rect r{(int)std::round(x + qb.x), (int)std::round(top + qb.y), (int)qb.w, (int)kQuickH};
      int zone = quick_base + kQuickMax * k + (int)q;
      bool hot = hover_zone == zone, primary = q == 0 && qa.kind == QuickAction::Play;
      Color fg = qa.done || primary ? th.accent_fg : hot ? th.text : th.text2;
      cv.fill_round_rect(r, 8, primary ? th.accent_bg : th.raised);
      cv.stroke_round_rect(r, 8, qa.done || hot ? th.accent : primary ? th.accent : th.line, 1.0f,
                           qa.done || hot ? 1.0f : primary ? 0.4f : 1.0f);
      uint32_t ic = qa.done ? ICON_CHECK : qa.kind == QuickAction::Play ? ICON_PLAY
                                         : qa.kind == QuickAction::Queue ? ICON_PLAYLIST_ADD : ICON_LIBRARY;
      float ix = r.x + 1 + kQuickPadX;
      const Glyph& g = ui.icon_14.font->glyph(ic, ui.icon_14.size, 0);
      if (!g.bmp.empty())
        cv.blend_mask((int)ix + ((int)kQuickIcon - g.w) / 2, r.y + (r.h - g.h) / 2, g.bmp.data(), g.w, g.h, g.w, fg, 1.0f);
      draw_text(cv, ui.mono_sm, ix + kQuickIcon + XS, std::round(baseline_for(ui.mono_sm, r.y + (kQuickH - 16) / 2)),
                quick_label(qa), Ink{fg, 1.0f, th.text_lut});
      Rect hit = r.intersect(view);
      if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, zone);
    }

    if (m.foot_y >= 0 && m.kind == Message::User) {
      // Copiar · volver a mandar, alineados con el borde derecho del globo.
      const int acts[] = {FOOT_COPY, FOOT_RESEND};
      float fy = top + m.foot_y;
      float fx = x + width_ - 2 * kFootIcon - kFootIconGap;
      for (int a : acts) {
        int zone = act_base + FOOT_ACTIONS * k + a;
        Rect box{(int)std::round(fx), (int)std::round(fy), kFootIcon, kFootIcon};
        // La flechita de refresh es más chica que la de copiar en la misma letra: va más grande.
        const Glyph& g = ui.icon_14.font->glyph(kFootIcons[a], a == FOOT_RESEND ? 17.0f : ui.icon_14.size, 0);
        if (!g.bmp.empty())
          cv.blend_mask(box.x + (box.w - g.w + 1) / 2, box.y + (box.h - g.h + 1) / 2, g.bmp.data(), g.w, g.h, g.w,
                        hover_zone == zone ? th.text : th.text2, 1.0f);
        Rect hit = Rect{box.x - 2, box.y - 2, box.w + 4, box.h + 4}.intersect(view);
        if (hit.w > 0 && hit.h > 0) ui.add_zone(hit, zone);
        fx += kFootIcon + kFootIconGap;
      }
    } else if (m.foot_y >= 0) {
      // Copiar · editar el pedido · borrar, después "ollama · qwen3 4B · hace un instante"; abajo, alineado
      // con el modelo, "⏱ 15 s en responder  ⏲ 48 tok/s  ◎ 824 tokens". Líneas de 16, en gris (los íconos
      // se oscurecen con el mouse).
      float fy = top + m.foot_y;
      float fx = x + kIndent;  // debajo de la respuesta, a la derecha de la carita
      // Los íconos van centrados con el medio de las cifras del texto (no con la caja de la línea: así
      // quedan a la altura de lo que se lee).
      float bl = std::round(baseline_for(ui.mono_sm, fy));
      const Glyph& digit = ui.mono_sm.font->glyph('0', ui.mono_sm.size, 0);
      float mid = digit.y0 / 2.0f;  // del medio de un "0" a la línea base (negativo: arriba)
      auto icon_y = [&](float baseline, const Glyph& g) { return (int)std::round(baseline + mid - g.h / 2.0f); };
      for (int a = FOOT_COPY; a <= FOOT_DELETE; ++a) {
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
      while (stats.size() > 1 && stats_w() > width_ - kIndent) stats.pop_back();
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
