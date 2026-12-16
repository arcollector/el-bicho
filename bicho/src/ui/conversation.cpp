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
constexpr float kModesH = 16;
constexpr float kWheelStep = 48;  // píxeles por muesca de la rueda
// Medidas del mock (mockups/el_bicho_dj_cola_winamp.html).
constexpr float kAvatar = 40;                     // la carita del bicho: w-10 h-10, redonda
constexpr float kIndent = kAvatar + MD;           // las respuestas, a la derecha de la carita (gap-md)
constexpr float kBubbleMax = 512;                 // tu mensaje: max-w-lg
constexpr float kBubblePadX = 16, kBubblePadY = 10;  // px-4 py-2.5
constexpr float kBusyDots = 16, kBusyX = 28;  // el globo pasando a texto: tres puntitos de 4 (gap 2) y la ✕
constexpr float kCardPad = 12;                    // la tarjeta de los temas: p-3
constexpr float kRowPadX = 8;                     // cada tema: px-2
constexpr float kRowPitch = 26;                   // cada tema: 22 de alto (py-0.5 y el resaltado py-1) + gap 4
constexpr float kRowBox = 22;
constexpr float kRowPlay = 14 + 8;               // el ▶ de cada tema, a la derecha (más el gap)

// Separación entre un mensaje y el siguiente (sacada del mock).
float gap_between(const Message& a, const Message& b) {
  if (a.kind == Message::Bicho && b.kind == Message::Tracks) return MD;
  return XL;
}

const char* kModes[2] = {"list.replace", "list.queue"};  // claves de i18n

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

void Conversation::set_now(const std::string& file) {
  if (file == now_) return;
  now_ = file;
  // Las listas se vuelven a armar: el tema que suena va en otro color.
  for (Message& m : msgs)
    if (m.kind == Message::Tracks) m.rich.clear();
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
  TextStyle track = ui.mono_sm;
  track.line_height = kRowPitch;

  float y = 0;
  bool answer_starts = true;  // lo que viene es la primera parte de una respuesta
  for (size_t i = 0; i < msgs.size(); ++i) {
    Message& m = msgs[i];
    // Las listas se arman de nuevo con cada ancho: cada tema en un solo renglón, cortado en el medio.
    if (m.kind == Message::Tracks || m.rich.chars == 0 || m.rich.text.empty()) {
      m.rich.clear();
      switch (m.kind) {
        case Message::User:
          m.rich.append(m.src, ui.body_md, InkRole::Text);
          break;
        case Message::Bicho:
          markup_append(m.rich, m.src, bicho);
          break;
        case Message::Tracks: {
          float row_w = std::max(40.0f, body_w - 2 * (1 + kCardPad + kRowPadX) - kRowPlay);
          for (size_t k = 0; k < m.tracks.size(); ++k) {
            bool now = !now_.empty() && k < m.play.size() && m.play[k].path == now_;
            InkRole role = now ? InkRole::Accent : InkRole::Text2;
            m.rich.append(ellipsize_middle(track, m.tracks[k], row_w), track, role);
            if (k + 1 < m.tracks.size()) m.rich.append("\n", track, role);
          }
          break;
        }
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
        break;
      case Message::Tracks: {
        // Tarjeta con borde (p-3) y cada tema en un renglón de 22, separados por 4.
        float inner = 1 + kCardPad + kRowPadX;
        m.lay = layout_rich(m.rich, track, std::max(40.0f, body_w - 2 * inner));
        m.box_w = body_w;
        m.tx = kIndent + inner;
        m.ty = 1 + kCardPad - (kRowPitch - kRowBox) / 2;
        float card_h = 2 * (1 + kCardPad) + m.lay.height - (kRowPitch - kRowBox);
        m.text_h = card_h;
        m.h = card_h + MD + kModesH;
        break;
      }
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
      if (cy >= m.y + m.text_h) return {k, m.lay.chars()};  // fila de modos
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
      // La tarjeta (rounded-lg, borde) y, detrás del tema que suena, el resaltado: fondo amarillo oscuro,
      // raya amarilla a la izquierda y redondeado a la derecha.
      Rect card{(int)std::round(x + kIndent), (int)std::round(top), (int)m.box_w, (int)std::round(m.text_h)};
      cv.fill_round_rect(card, 12, th.sidebar);
      cv.stroke_round_rect(card, 12, th.line);
      int track = 0;
      bool starts = true;  // este renglón empieza un tema (el anterior terminó en salto de línea)
      // El último renglón puede ser "… y 16 más" (lo arma dj.cpp): ese no lleva ▶.
      int playable = std::min((int)m.play.size(), (int)m.tracks.size());
      if (!m.tracks.empty() && m.tracks.back().compare(0, 3, "\xE2\x80\xA6") == 0) playable = std::min(playable, (int)m.tracks.size() - 1);
      for (const RichLayout::Line& ln : m.lay.lines) {
        bool now = !now_.empty() && track < (int)m.play.size() && m.play[track].path == now_;
        if (now) {
          float ry = top + m.ty + ln.top + (ln.height - kRowBox) / 2;
          Rect row{card.x + 1 + (int)kCardPad, (int)std::round(ry), card.w - 2 * (1 + (int)kCardPad), (int)kRowBox};
          cv.fill_round_rect(row, 0, 4, 4, 0, th.accent_bg);
          cv.fill_rect(Rect{row.x, row.y, 2, row.h}, th.accent);
        }
        // El ▶: suena la lista desde ese tema.
        if (track < playable && starts) {
          float ry = top + m.ty + ln.top + (ln.height - kRowBox) / 2;
          int z = Z_TRACK_PLAY + 10000 * (int)k + track;
          bool hot = hover_zone == z;
          Rect pb{card.right() - 1 - (int)kCardPad - (int)kRowPadX - 14, (int)std::round(ry + (kRowBox - 14) / 2), 14, 14};
          const Glyph& g = ui.icon_14.font->glyph(0xE037, ui.icon_14.size, 0);  // play_arrow
          if (!g.bmp.empty())
            cv.blend_mask(pb.x + (pb.w - g.w) / 2, pb.y + (pb.h - g.h) / 2, g.bmp.data(), g.w, g.h, g.w,
                          hot || now ? th.accent : th.text2, hot || now ? 1.0f : 0.7f);
          Rect hit = Rect{pb.x - 4, (int)std::round(ry), pb.w + 8, (int)kRowBox}.intersect(view);
          if (hit.w > 0 && hit.h > 0 && k < 10000 && track < 10000) ui.add_zone(hit, z);
        }
        starts = ln.last > ln.first && m.lay.cps[ln.last - 1] == '\n';
        if (ln.last > ln.first && m.lay.cps[ln.last - 1] == '\n') ++track;
      }
    }
    draw_rich(cv, m.rich, m.lay, x + m.tx, top + m.ty, d);

    if (m.kind == Message::Tracks) {
      float my = top + m.text_h + MD;
      float bl = std::round(baseline_for(ui.mono_sm, my));
      // "reemplazar lista / encolar": dos links, como los del texto del bicho (amarillos, subrayado a media
      // opacidad; con el mouse encima, el subrayado entero).
      float lx = x + kIndent;
      for (int o = 0; o < 2; ++o) {
        std::string label = t(kModes[o]);
        int z = zone_base + 2 * k + o;
        bool hot = hover_zone == z;
        float w = text_width(ui.mono_sm, label);
        draw_text(cv, ui.mono_sm, lx, bl, label, Ink{th.accent, hot ? 0.8f : 1.0f, th.text_lut});
        cv.fill_rect(Rect{(int)std::round(lx), (int)bl + 2, (int)std::round(w), 1}, th.accent, hot ? 1.0f : 0.5f);
        ui.zones_.add(Rect{(int)std::floor(lx) - 2, (int)bl - 13, (int)std::ceil(w) + 4, 20}, z);
        lx += w;
        if (o == 0) {
          lx += MD;
          draw_text(cv, ui.mono_sm, lx, bl, "/", Ink{th.line, 1.0f, th.text_lut});
          lx += text_width(ui.mono_sm, "/") + MD;
        }
      }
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
