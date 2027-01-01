// Las tres pantallas del mock. Medidas sacadas de las clases de Tailwind de los mocks:
// ver plan.md, sección 1. Los textos y campos salen de AppData.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

#include "core/i18n.h"
#include "core/strutil.h"
#include "gui/image.h"
#include "ui/ui.h"

namespace {

// Glifos de Material Symbols (assets/gen/icons.ttf).
constexpr uint32_t ICON_ADD = 0xE145, ICON_PAUSE = 0xE034, ICON_PLAY = 0xE037, ICON_CHECK = 0xE668,
                   ICON_SKIP_NEXT = 0xE044, ICON_SKIP_PREV = 0xE045,
                   ICON_VOLUME_UP = 0xE050, ICON_VOLUME_OFF = 0xE04F,
                   ICON_REFRESH = 0xE5D5, ICON_CLOSE = 0xE5CD, ICON_EXPAND_MORE = 0xE5CF, ICON_EXPAND_LESS = 0xE5CE,
                   ICON_MORE_VERT = 0xE5D4, ICON_ARROW_FORWARD = 0xE5C8, ICON_PIN = 0xF10D, ICON_EDIT = 0xF097,
                   ICON_DELETE = 0xE92E, ICON_CHEVRON_LEFT = 0xE5CB, ICON_CHEVRON_RIGHT = 0xE5CC, ICON_MIC = 0xE31D, ICON_MORE_HORIZ = 0xE5D3,
                   ICON_LIBRARY = 0xE030, ICON_WARNING = 0xE002, ICON_TIMER = 0xE425,
                   ICON_SPEED = 0xE9E4, ICON_TOLL = 0xE8E0;

// Espaciados del mock (gutter-xs ... section).
constexpr int XS = 4, SM = 8, MD = 16, LG = 24, XL = 32, SECTION = 48;
constexpr int kMainMax = 672, kChatRow = 30;
// entre las tarjetas de la columna (lo que suena, las pestañas, escanear y ajustes): menos en una ventana baja.
constexpr int col_gap(int window_h) { return window_h < 640 ? 6 : 12; }

// `b` con esa opacidad sobre `a`, ya mezclado (las cajas translúcidas del mock).
Color over(Color a, Color b, float k) {
  auto ch = [&](int s) { return (Color)std::lround((a >> s & 0xFF) * (1 - k) + (b >> s & 0xFF) * k) << s; };
  return ch(16) | ch(8) | ch(0);
}

// Las pantallas del bicho, armadas con los widgets de gui/.
struct Painter : Gui {
  Ui& ui;
  const UiState& st;
  AppData& d;

  float modes(float x, float baseline, const std::vector<std::string>& items, int active, bool align_right,
              int group, uint32_t off = 0) {
    return Gui::modes(ui.mono_sm, x, baseline, items, active, align_right, Z_MODES + 10 * group, off);
  }

  // Campo editable en (x, top) de ancho w. Agrega su zona.
  void field(int zone, float x, float top, float w) {
    Gui::field(*d.field(zone), zone, x, top, w, st.focus == zone, st.caret_on);
  }

  // --- La columna ----------------------------------------------------------------

  // Flota a la izquierda, a 16 de los bordes. Con su aire ocupa 1/4 de la ventana (el chat, 3/4), pero nunca
  // menos de 340; solo se achica más si la ventana es angosta.
  int col_w() const {
    return std::max(std::clamp(340 - (1000 - cv.width()) * 2 / 5, 244, 340), cv.width() / 4 - MD - SM);
  }
  Rect column() const { return Rect{MD, MD, col_w(), cv.height() - 2 * MD}; }
  int main_left() const { return MD + col_w() + SM; }
  // Ventana baja (800x600 en XP): todo más apretado, para que se vean más temas.
  bool compact() const { return cv.height() < 640; }

  Color card_bg() const { return over(th.sidebar, th.raised, 0.7f); }

  // El título de lo que suena en `r`: si no entra, va pasando.
  void now_title(const Rect& r) {
    const NowView& now = d.now;
    bool idle = now.title.empty();
    const TextStyle& s = ui.body_md_bold;
    const std::string& label = idle ? t("bar.idle") : now.track.empty() ? now.title : now.track;
    float full = text_width(s, label), off = marquee_off(full, (float)r.w);
    if (off < 0) {
      text(s, (float)r.x, (float)r.y, ellipsize(s, label, (float)r.w), idle ? th.text2 : th.text);
      return;
    }
    cv.push_clip(r);
    text(s, r.x - off, (float)r.y, label, th.text);
    text(s, std::round(r.x - off + full + kMarqueeGap), (float)r.y, label, th.text);
    cv.pop_clip();
  }

  // El avance del tema: la barra lisa (4) o las barritas (h-8; menos en una ventana baja).
  int wave_h(bool small) const { return !d.wave ? 4 : small ? 20 : 32; }
  int now_card_h(bool small) const {
    return 2 * (1 + (small ? 12 : MD)) + 64 + 2 * (small ? 10 : MD) + wave_h(small) + 20 + (small ? 28 : 32);
  }

  // El avance en barritas: en amarillo lo que ya sonó. Las alturas no son las del audio (el bicho no lo lee):
  // salen del título, así cada tema tiene siempre las suyas. Ruido parejo se ve igual en todos: cada tema se arma con
  // 3 a 6 partes de largo y volumen bien distintos (parejas o subiendo / bajando). Sin nada sonando, todas bajitas.
  void wave_bar(const Rect& r, float p) {
    constexpr int kBar = 4, kGap = 2;  // todas iguales; lo que sobra del ancho, mitad a cada lado
    const int n = std::max(8, (r.w + kGap) / (kBar + kGap)), left = r.x + (r.w + kGap - n * (kBar + kGap)) / 2;
    uint32_t h = 2166136261u;
    for (unsigned char ch : d.now.title) h = (h ^ ch) * 16777619u;
    if (!h) h = 1;
    auto rnd = [&h] {  // 0..1
      h ^= h << 13, h ^= h >> 17, h ^= h << 5;
      return ((h >> 8) % 1000) / 999.0f;
    };
    for (int i = 0; i < 8; ++i) rnd();  // títulos parecidos: que se separen
    struct Part { float end, from, to; };
    std::vector<Part> parts(3 + (int)(rnd() * 3.99f));
    float sum = 0, level = rnd();
    for (Part& s : parts) {
      sum += 0.4f + 1.6f * rnd();
      s.end = sum;
      level = std::fmod(level + 0.3f + 0.4f * rnd(), 1.0f);  // lejos del de la parte anterior
      s.from = s.to = level;
      if (rnd() < 0.4f) s.from = 1 - level;  // sube o baja
    }
    const float jitter = 0.05f + 0.3f * rnd();  // temas parejos y temas nerviosos
    const int edge = r.x + (int)std::lround(r.w * p);
    for (int i = 0; i < n; ++i) {
      float t = (i + 0.5f) / n * sum, start = 0;
      size_t k = 0;
      while (k + 1 < parts.size() && t >= parts[k].end) start = parts[k++].end;
      float v = parts[k].from + (parts[k].to - parts[k].from) * (t - start) / (parts[k].end - start);
      v = std::clamp(v + jitter * (2 * rnd() - 1), 0.0f, 1.0f);
      int bh = d.now.title.empty() ? 4 : std::max(4, (int)std::lround(r.h * (0.14f + 0.86f * v)));
      Rect b{left + i * (kBar + kGap), r.y + (r.h - bh) / 2, kBar, bh};
      if (edge < b.right()) cv.fill_round_rect(b, 1, th.line);
      if (edge > b.x) {  // la que está sonando, por la mitad
        cv.push_clip(Rect{b.x, b.y, std::min(b.w, edge - b.x), b.h});
        cv.fill_round_rect(b, 1, th.accent);
        cv.pop_clip();
      }
    }
  }

  // El alto de la tarjeta de arriba de la columna (lo que suena, sola).
  int now_split() const { return now_card_h(compact()); }
  // Y el de la de abajo de todo: escanear y ajustes, uno debajo del otro (en una ventana baja, en un renglón).
  static constexpr int kNavItem = 30;
  int nav_pad() const { return compact() ? 6 : MD; }
  int nav_foot() const { return 2 * (1 + nav_pad()) + (compact() ? kNavItem : 2 * kNavItem + XS); }

  // Lo que suena (rounded-2xl p-md): la tapa, el formato, el tema y la banda; el avance; los botones y el volumen.
  // framed: con su fondo y borde; sin, va sobre la tarjeta de la columna (el fondo ya está).
  void now_card(const Rect& r, bool small, bool framed = true) {
    const NowView& now = d.now;
    bool idle = now.title.empty();
    if (framed) {
      cv.fill_round_rect(r, 16, card_bg());
      cv.stroke_round_rect(r, 16, th.line, 1.0f, 0.5f);
    }
    const int pad = 1 + (small ? 12 : MD), gap = small ? 10 : MD;
    constexpr int kCover = 64;
    int x = r.x + pad, w = r.w - 2 * pad, y = r.y + pad;

    const Image& cover = now.cover64.empty() ? ui.no_cover64 : now.cover64;
    if (!cover.empty()) cv.draw_image(cover, x, y, 12);
    Rect title{x + kCover + MD, y, w - kCover - MD, 22};
    int block = 22 + (now.format.empty() ? 0 : 16 + 2) + (now.artist.empty() ? 0 : 2 + 18);
    title.y += (kCover - block) / 2;
    if (!now.format.empty()) {
      text(ui.mono_sm, (float)title.x, (float)title.y, ellipsize(ui.mono_sm, now.format, (float)title.w), th.accent);
      title.y += 16 + 2;
    }
    now_title(title);
    bool moves = !idle && now.playing && text_width(ui.body_md_bold, now.track.empty() ? now.title : now.track) > title.w;
    ui.marquee_ = moves ? title : Rect{};
    if (!now.artist.empty())
      text(ui.body_sm, (float)title.x, title.y + 22 + 2.0f, ellipsize(ui.body_sm, now.artist, (float)title.w), th.text2);
    y += kCover + gap;

    // El avance: clic o arrastrar lo adelanta (lo que viene por la red, no).
    float p = std::clamp(now.seek >= 0 ? now.seek : now.progress, 0.0f, 1.0f);
    bool hot = now.seekable && (st.hover == Z_SEEK || now.seek >= 0);
    const int wh = wave_h(small);
    if (d.wave) {
      wave_bar(Rect{x, y, w, wh}, p);
      if (now.seekable) ui.add_zone(Rect{x, y, w, wh}, Z_SEEK);
    } else {
      cv.fill_round_rect(Rect{x, y, w, 4}, 2, th.bg);
      if (p > 0) cv.fill_round_rect(Rect{x, y, std::max(4, (int)std::round(w * p)), 4}, 2, th.accent);
      if (hot) cv.fill_ring(std::clamp(x + w * p, x + 5.0f, x + w - 5.0f), y + 2.0f, 0, 5, th.accent);
      if (now.seekable) ui.add_zone(Rect{x, y - 6, w, 16}, Z_SEEK);
    }
    const std::string& at = now.seek >= 0 ? now.seek_time : now.time;
    text(ui.mono_sm, (float)x, y + wh + 4.0f, at, th.text2);
    text(ui.mono_sm, x + w - text_width(ui.mono_sm, now.length), y + wh + 4.0f, now.length, th.text2);
    y += wh + 20 + gap;

    // Anterior, play / pausa (uno solo, como en el widget), siguiente (p-1, gap-xs).
    const int kRow = small ? 28 : 32, bw = 4 + 15 + 4;
    int primary = now.playing ? Z_PAUSE : Z_PLAY, bx = x;
    const std::pair<uint32_t, int> btns[3] = {
        {ICON_SKIP_PREV, Z_PREV}, {now.playing ? ICON_PAUSE : ICON_PLAY, primary}, {ICON_SKIP_NEXT, Z_NEXT}};
    for (const auto& b : btns) {
      Rect br{bx, y, bw, kRow};
      bool over_it = st.hover == b.second;
      icon_centered(b.first, ui.icon_15_semibold, br, b.second == primary || over_it ? th.accent : th.text2,
                    over_it && b.second == primary ? 0.8f : 1.0f);
      ui.add_zone(br, b.second);
      bx += bw + XS;
    }

    // Contra la derecha, el parlante (silenciar) y la barrita del volumen (64; menos si no entra).
    constexpr int kKnob = 6;
    bool known = now.volume >= 0;
    float op = known ? 1.0f : 0.5f;
    int sw = std::clamp(x + w - bx - SM - bw - XS - 2 * kKnob, 24, 64), sx = x + w - kKnob - sw;
    float v = known ? now.volume / 100.0f : 0;
    int ty = y + kRow / 2 - 2;
    Rect ir{sx - kKnob - XS - bw, y, bw, kRow};
    icon_centered(known && now.volume == 0 ? ICON_VOLUME_OFF : ICON_VOLUME_UP, ui.icon_15_semibold, ir,
                  st.hover == Z_VOL_ICON && known ? th.accent : th.text2, op);
    ui.add_zone(ir, Z_VOL_ICON);
    cv.fill_round_rect(Rect{sx, ty, sw, 4}, 2, th.line, op);
    if (v > 0) cv.fill_round_rect(Rect{sx, ty, std::max(4, (int)std::round(sw * v)), 4}, 2, th.accent, op);
    if (known) cv.fill_ring(sx + sw * v, y + kRow / 2.0f, 0, (float)kKnob, th.accent);
    ui.add_zone(Rect{sx - kKnob, y, sw + 2 * kKnob, kRow}, Z_VOLUME);
  }

  // El fondo de los botoncitos de la columna ("+ nuevo chat", las flechas): negro; con el mouse encima, borde amarillo.
  void black_button(const Rect& r, bool hot) {
    cv.fill_round_rect(r, 8, th.bg);
    cv.stroke_round_rect(r, 8, hot ? th.accent : th.line, 1.0f, hot ? 0.6f : 0.5f);
  }

  // La lista que armó el bicho en este chat: "5 temas · 18:24", ‹ › para las otras, los temas (clic = suena
  // desde ahí) y abajo "reemplazar lista / encolar". `a`: el lugar que hay.
  void playlist(const Rect& a) {
    constexpr int kPad = 12, kHead = 30, kModes = 16, kRow = 46, kPitch = 48;
    const Color bg = over(th.sidebar, th.raised, 0.5f);
    const ChatData* chat = st.active_chat >= 0 && st.active_chat < (int)d.chats.size() ? &d.chats[st.active_chat] : nullptr;
    int msg = chat ? chat->shown_list() : -1;
    if (msg < 0) {
      RichText rt;
      rt.append(t("list.empty"), ui.body_sm, InkRole::Text2);
      int eh = (int)std::ceil(layout_rich(rt, ui.body_sm, (float)(a.w - 2 * MD)).height) + 2 * MD;
      cv.fill_round_rect(Rect{a.x, a.y, a.w, eh}, 16, bg);
      para(t("list.empty"), ui.body_sm, InkRole::Text2, (float)(a.x + MD), (float)(a.y + MD), (float)(a.w - 2 * MD));
      return;
    }
    const Message& m = chat->convo.msgs[msg];
    // Las listas muy viejas no guardaban los archivos: solo el renglón, sin clic.
    bool plays = !m.play.empty();
    int n = (int)(plays ? m.play.size() : m.tracks.size());
    int content = std::max(0, n * kPitch - (kPitch - kRow));
    int room = a.h - kPad - kModes - (2 * kPad + kHead + SM);
    int vh = std::clamp(content, 0, std::max(0, room));
    Rect card{a.x, a.y, a.w, 2 * kPad + kHead + SM + vh};
    cv.fill_round_rect(card, 16, bg);

    int x = card.x + kPad, w = card.w - 2 * kPad, y = card.y + kPad;
    int prev = chat->other_list(msg, -1), next = chat->other_list(msg, 1);
    // La que tiene el reproductor lo dice: "en Winamp · 100 temas" (mientras suene uno de los que se le mandaron).
    const bool in_player = std::find(d.sent.begin(), d.sent.end(), d.now.file) != d.sent.end() && chat->playing_list(d.sent) == msg;
    text(ui.mono_sm, x + (float)XS, y + (kHead - 16) / 2.0f,
         ellipsize(ui.mono_sm, list_meta(m, in_player ? t("list.in_player", {{"player", d.player_name}}) : ""), w - XS - 2 * 24.0f - 2 - SM),
         m.own || in_player ? th.accent : th.text2);
    {
      // Dos botoncitos negros, como "+ nuevo chat": la flecha, amarilla si hay otra lista para ese lado.
      constexpr int kArrow = 24;
      int ay = y + (kHead - kArrow) / 2;
      auto arrow = [&](int ax, uint32_t ic, int z, bool can) {
        Rect b{ax, ay, kArrow, kArrow};
        black_button(b, can && st.hover == z);
        icon_centered(ic, ui.icon_14, b, can ? th.accent : th.text2, can ? 1.0f : 0.35f);
        if (can) ui.add_zone(b, z);
      };
      arrow(x + w - 2 * kArrow - 2, ICON_CHEVRON_LEFT, Z_LIST_PREV, prev >= 0);
      arrow(x + w - kArrow, ICON_CHEVRON_RIGHT, Z_LIST_NEXT, next >= 0);
    }
    y += kHead + SM;

    Rect view{x, y, w, vh};
    float max_scroll = (float)std::max(0, content - vh);
    if (d.list_reveal) {
      for (int i = 0; plays && i < n; ++i)
        if (!d.now.file.empty() && m.play[i].path == d.now.file) {
          float top = (float)i * kPitch;
          if (top < d.list_scroll) d.list_scroll = top;
          if (top + kRow > d.list_scroll + vh) d.list_scroll = top + kRow - vh;
          break;
        }
      d.list_reveal = false;
    }
    d.list_scroll = std::clamp(d.list_scroll, 0.0f, max_scroll);
    ui.add_zone(view, Z_LIST_VIEW);
    size_t first_zone = ui.zones_.size();
    cv.push_clip(view);
    float num_w = std::max(16.0f, text_width(ui.mono_sm, std::string(n > 99 ? 3 : 2, '0')));
    for (int i = std::max(0, (int)(d.list_scroll / kPitch)); i < n; ++i) {
      Rect row{x, (int)std::round(y + i * (float)kPitch - d.list_scroll), w, kRow};
      if (row.y >= view.bottom()) break;
      int z = Z_TRACK_PLAY + 10000 * msg + i;
      bool now = plays && !d.now.file.empty() && m.play[i].path == d.now.file, hot = plays && st.hover == z;
      if (now) {
        cv.fill_round_rect(row, 0, 8, 8, 0, th.accent_bg);
        cv.fill_rect(Rect{row.x, row.y, 2, row.h}, th.accent);
      } else if (hot) {
        cv.fill_round_rect(row, 8, th.hover);
      }
      Color c1 = now ? th.accent_fg : th.text, c2 = now ? th.accent_fg : th.text2;
      float mid = row.y + (kRow - 16) / 2.0f, right = (float)(row.right() - SM);
      std::string name = plays ? (m.play[i].name.empty() ? m.play[i].title : m.play[i].name) : m.tracks[i];
      float tx = (float)(x + SM);
      if (plays) {
        std::string num = (i < 9 ? "0" : "") + std::to_string(i + 1);
        text(ui.mono_sm, tx + (num_w - text_width(ui.mono_sm, num)) / 2, mid, num, c2);
        tx += num_w + SM;
        std::string dur = m.play[i].duration_s > 0 ? format_time(m.play[i].duration_s) : "";
        float dw = text_width(ui.mono_sm, dur);
        text(ui.mono_sm, right - dw, mid, dur, c2);
        right -= dw + SM;
      }
      const std::string artist = plays ? m.play[i].artist : "";
      float ty = artist.empty() ? row.y + (kRow - 18) / 2.0f : row.y + 6.0f;
      text(ui.body_sm_medium, tx, ty, ellipsize(ui.body_sm_medium, name, right - tx), c1);
      if (!artist.empty()) text(ui.label_md, tx, ty + 17, ellipsize(ui.label_md, artist, right - tx), c2, now ? 0.75f : 1.0f);
      if (plays && i < 10000) ui.add_zone(row, z);
    }
    cv.pop_clip();
    ui.zones_.clip(first_zone, view);
    scrollbar(Rect{card.right() - 7, view.y, 3, vh}, (float)content, (float)vh, d.list_scroll);

    if (plays)
      Gui::modes(ui.mono_sm, x - (float)XS, std::round(baseline_for(ui.mono_sm, (float)(card.bottom() + kPad))),
                 {t("list.replace"), t("list.queue")}, m.mode, false, Z_TRACK_MODES + 2 * msg);
  }

  // El widget del escritorio (mockups/widget_para_windows_el_bicho.html): una tira de 540 x 60 con la
  // rayita del tema arriba, el CD, "Artista — Tema" con el tiempo, los botones, el micrófono y el bicho.
  // Grabando: el borde amarillo, las barritas con tu voz y los segundos. Pasando a texto o contestando:
  // el bicho bailando, los tres puntitos y la ✕.
  // Un pedazo `r` del widget pintado de `c`, sin salirse de sus esquinas redondeadas (las del borde, de 16).
  void strip(const Rect& r, Color c) {
    cv.push_clip(r);
    cv.fill_round_rect(Rect{0, 0, cv.width(), cv.height()}, 16, c);
    cv.pop_clip();
  }

  void widget() {
    const int W = cv.width(), H = cv.height();
    const NowView& now = d.now;
    bool rec = d.mic == AppData::MicState::Recording;
    bool stt = d.mic == AppData::MicState::Transcribing;
    bool busy = stt || d.thinking;
    cv.clear(th.sidebar);

    // La rayita del tema (h-0.5), pegada arriba y recortada por las esquinas redondeadas.
    strip(Rect{0, 1, W, 2}, th.hover);
    if (now.progress > 0) strip(Rect{0, 1, (int)std::round(W * std::min(1.0f, now.progress)), 2}, th.accent);

    constexpr int kPad = 14, kBtn = 36, kDisc = 42;
    const float cy = 2 + (H - 2) / 2.0f;

    // Derecha: el bicho (abre la ventana grande) y el micrófono, cajas de 36 (rounded-xl).
    int r = W - kPad;
    auto box = [&](int x, int zone, bool on) {
      Rect b{x, (int)std::round(cy - kBtn / 2.0f), kBtn, kBtn};
      bool hot = st.hover == zone;
      if (on) {
        cv.fill_round_rect(b, 12, th.accent);
      } else {
        cv.fill_round_rect(b, 12, th.hover);
        cv.stroke_round_rect(b, 12, hot ? th.accent : th.line);
      }
      ui.add_zone(b, zone);
      return b;
    };
    Rect bb = box(r - kBtn, Z_WIDGET_OPEN, false);
    const Image& face = ui.avatar;
    if (!face.empty()) cv.draw_image(face, bb.x + (kBtn - face.w) / 2, bb.y + (kBtn - face.h) / 2, face.w / 2);
    r -= kBtn;
    if (d.mic_ok) {  // sin micrófono, no va
      r -= XS;
      Rect mb = box(r - kBtn, Z_MIC, rec);
      icon_centered(ICON_MIC, ui.icon_15_semibold, mb, rec ? th.on_accent : st.hover == Z_MIC ? th.accent : th.text2,
                    stt ? 0.4f : 1.0f);
      r -= kBtn;
    }

    // Anterior, play / pausa, siguiente, con una raya antes del micrófono (mx-1). Grabando, no van.
    if (!rec && !busy) {
      r -= MD;  // aire entre el micrófono, la raya y el volumen (con XS quedaba pegado)
      cv.fill_rect(Rect{r - 1, (int)std::round(cy) - 10, 1, 20}, th.line);
      r -= 1 + MD;
      constexpr int bw = 4 + 15 + 4;
      // El volumen, como en la barra: el parlante (silenciar) y la barrita con la perilla amarilla.
      {
        constexpr int kSlider = 64, kKnob = 6;
        bool known = now.volume >= 0;
        float op = known ? 1.0f : 0.5f;
        int sx = r - kKnob - kSlider;
        float p = known ? now.volume / 100.0f : 0;
        int ty = (int)std::round(cy) - 1;
        cv.fill_round_rect(Rect{sx, ty - 1, kSlider, 4}, 2, th.line, op);
        if (p > 0) cv.fill_round_rect(Rect{sx, ty - 1, std::max(4, (int)std::round(kSlider * p)), 4}, 2, th.accent, op);
        if (known) cv.fill_ring(sx + kSlider * p, cy, 0, (float)kKnob, th.accent);
        ui.add_zone(Rect{sx - kKnob, (int)std::round(cy) - 16, kSlider + 2 * kKnob, 32}, Z_VOLUME);
        Rect ir{sx - kKnob - SM - bw, (int)std::round(cy) - 16, bw, 32};
        icon_centered(known && now.volume == 0 ? ICON_VOLUME_OFF : ICON_VOLUME_UP, ui.icon_15_semibold, ir,
                      st.hover == Z_VOL_ICON && known ? th.accent : th.text2, op);
        ui.add_zone(ir, Z_VOL_ICON);
        r = ir.x - SM;
      }
      int play = now.playing ? Z_PAUSE : Z_PLAY;
      const std::pair<uint32_t, int> btns[3] = {{ICON_SKIP_NEXT, Z_NEXT},
                                                {now.playing ? ICON_PAUSE : ICON_PLAY, play},
                                                {ICON_SKIP_PREV, Z_PREV}};
      for (const auto& b : btns) {
        Rect br{r - bw, (int)std::round(cy) - 16, bw, 32};
        Color c = b.second == play || st.hover == b.second ? th.accent : th.text2;
        icon_centered(b.first, ui.icon_15_semibold, br, c, st.hover == b.second && b.second == play ? 0.8f : 1.0f);
        ui.add_zone(br, b.second);
        r -= bw + XS;
      }
    }
    int text_right = r - SM;

    // Izquierda.
    float x = kPad;
    float dcx = x + kDisc / 2.0f;
    if (rec) {
      // Las barritas suben con tu voz (cada una un poco distinta, para que se mueva).
      for (int i = 0; i < 5; ++i) {
        float wob = 0.6f + 0.4f * (float)std::sin(d.mic_rec_ms / 90.0 + i * 1.7);
        float h = 4 + 24 * std::min(1.0f, d.mic_level * 3) * wob;
        Rect bar{(int)std::round(dcx - 12 + 6 * i - 1), (int)std::round(cy - h / 2), 3, (int)std::round(h)};
        cv.fill_round_rect(bar, 1.5f, th.accent);
      }
    } else if (busy && !ui.dance.empty()) {
      const Image& f = ui.dance[(size_t)(d.think_ms * Ui::kDanceFps / 1000) % ui.dance.size()];
      cv.draw_image(f, (int)std::round(dcx - f.w / 2.0f), (int)std::round(cy - f.h / 2.0f));
    } else {
      const Image& cover = now.cover.empty() ? ui.no_cover42 : now.cover;
      cv.draw_disc(cover, dcx, cy, now.angle);
      cv.fill_ring(dcx, cy, 0, 5, th.sidebar);
      cv.fill_ring(dcx, cy, 4, 5, th.line);
    }
    x += kDisc + 10;
    float avail = text_right - x;

    if (rec) {
      // Los segundos que llevás grabando.
      int s = (int)(d.mic_rec_ms / 1000);
      std::string secs = std::to_string(s / 60) + ":" + (s % 60 < 10 ? "0" : "") + std::to_string(s % 60);
      text(ui.mono_sm, x, cy - 8, secs, th.accent);
    } else if (busy) {
      // Los tres puntitos (como en el chat) y la ✕ que corta.
      double ms = stt ? d.mic_ms : d.think_ms;
      for (int i = 0; i < 3; ++i) {
        float op = 0.75f + 0.25f * (float)std::cos((ms - 150.0 * i) / 2000.0 * 6.2831853);
        cv.fill_round_rect(Rect{(int)x + 6 * i, (int)std::round(cy) - 2, 4, 4}, 2, th.accent, op);
      }
      int zc = stt ? Z_STT_CANCEL : Z_BRAIN_CANCEL;
      // La misma ✕ que en el chat: caja de 28 redondeada, con borde.
      Rect xr{(int)x + 16 + SM, (int)std::round(cy - 14), 28, 28};
      bool hot = st.hover == zc;
      cv.fill_round_rect(xr, 8, th.bg);
      cv.stroke_round_rect(xr, 8, hot ? th.text2 : th.line);
      icon_centered(ICON_CLOSE, ui.icon_14, xr, hot ? th.text : th.text2);
      ui.add_zone(xr, zc);
    } else {
      bool idle = now.title.empty();
      const std::string& label = idle ? t("bar.idle") : now.title;
      float top = cy - (18 + 16) / 2.0f;
      float off = marquee_off(text_width(ui.body_sm_medium, label), avail);
      if (off >= 0) {
        float full = text_width(ui.body_sm_medium, label);
        cv.push_clip(Rect{(int)x, (int)top, (int)avail, 18});
        text(ui.body_sm_medium, std::round(x - off), top, label, th.text);
        text(ui.body_sm_medium, std::round(x - off + full + kMarqueeGap), top, label, th.text);
        cv.pop_clip();
      } else {
        text(ui.body_sm_medium, x, top, ellipsize(ui.body_sm_medium, label, avail), idle ? th.text2 : th.text);
      }
      if (!d.widget_note.empty()) {
        text(ui.body_sm, x, top + 18, ellipsize(ui.body_sm, d.widget_note, avail), th.text2);
      } else if (!now.time.empty()) {
        std::string tm = now.length.empty() ? now.time : now.time + " / " + now.length;
        text(ui.mono_sm, x, top + 18, tm, th.text2);
      }
    }

    // El borde (border), amarillo mientras graba.
    cv.stroke_round_rect(Rect{0, 0, W, H}, 16, rec ? th.accent : th.line);
  }

  // Texto girado para leerse de arriba hacia abajo (la parte de arriba de las letras mira a la derecha):
  // se dibuja acostado en un lienzo aparte, del color de fondo, y se copia girado 90° en el sentido del
  // reloj. `right`: el borde derecho de la columna; `top`: dónde empieza. Devuelve el largo.
  // `off` >= 0: el carrusel, corrido `off` px (el texto entero y otra copia atrás, sin "…").
  float text_down(const TextStyle& s, int line_h, int right, int top, const std::string& str, Color c, float max_len,
                  Color bg, float off = -1) {
    std::string fit = off >= 0 ? str : ellipsize(s, str, max_len);
    int len = (int)std::ceil(text_width(s, fit));
    if (len <= 0) return 0;
    int tw = off >= 0 ? 2 * len + (int)kMarqueeGap : len;
    Canvas tc;
    tc.resize(tw, line_h);
    tc.clear(bg);
    Zones none;
    Gui g{tc, th, none, 0};
    g.text(s, 0, 0, fit, c);
    if (off >= 0) g.text(s, (float)(len + (int)kMarqueeGap), 0, fit, c);
    int start = off >= 0 ? (int)off : 0, n = off >= 0 ? std::min(tw - start, (int)max_len) : len;
    const Rect& clip = cv.clip();
    for (int sy = 0; sy < line_h; ++sy)
      for (int sx = 0; sx < n; ++sx) {
        int dx = right - 1 - sy, dy = top + sx;
        if (clip.contains(dx, dy)) cv.pixels()[(size_t)dy * cv.width() + dx] = tc.pixels()[(size_t)sy * tw + start + sx];
      }
    return (float)n;
  }

  // El carrusel del título: si no entra y suena, quieto con "…" un rato y después se
  // corre hasta que la copia de atrás llega al principio. Devuelve cuánto va corrido, o -1 si está quieto.
  static constexpr float kMarqueeGap = 48;
  float marquee_off(float full, float avail) const {
    constexpr double kWaitMs = 2500, kPxPerMs = 0.025;
    if (d.now.title.empty() || !d.now.playing || full <= avail || avail <= 0) return -1;
    double t = std::fmod(d.now.marquee_ms, kWaitMs + (full + kMarqueeGap) / kPxPerMs);
    return t < kWaitMs ? -1 : (float)std::round((t - kWaitMs) * kPxPerMs);
  }

  // Un ícono girado 90° en el sentido del reloj (como el texto del widget parado), centrado en `box`.
  void icon_rot(uint32_t cp, const TextStyle& s, const Rect& box, Color c, float op = 1.0f) {
    int n = std::max(box.w, box.h);
    Canvas tc;
    tc.resize(n, n);
    tc.clear(th.sidebar);
    Zones none;
    Gui g{tc, th, none, 0};
    g.icon_centered(cp, s, Rect{0, 0, n, n}, c, op);
    int x0 = box.x + (box.w - n) / 2, y0 = box.y + (box.h - n) / 2;
    const Rect& clip = cv.clip();
    for (int sy = 0; sy < n; ++sy)
      for (int sx = 0; sx < n; ++sx) {
        int dx = x0 + n - 1 - sy, dy = y0 + sx;
        if (clip.contains(dx, dy)) cv.pixels()[(size_t)dy * cv.width() + dx] = tc.pixels()[(size_t)sy * n + sx];
      }
  }

  // El widget parado (60 x 540, para un costado de la pantalla): lo mismo que el acostado, en columna.
  // El texto va girado, de arriba hacia abajo; los íconos, derechos.
  void widget_v() {
    const int W = cv.width(), H = cv.height();
    const NowView& now = d.now;
    bool rec = d.mic == AppData::MicState::Recording;
    bool stt = d.mic == AppData::MicState::Transcribing;
    bool busy = stt || d.thinking;
    cv.clear(th.sidebar);
    const float cx = W / 2.0f + 1;  // la rayita ocupa la izquierda

    // La rayita del tema, a la izquierda, de arriba hacia abajo.
    strip(Rect{1, 0, 2, H}, th.hover);
    if (now.progress > 0) strip(Rect{1, 0, 2, (int)std::round(H * std::min(1.0f, now.progress))}, th.accent);

    constexpr int kPad = 14, kBtn = 36, kDisc = 42;
    // Abajo de todo: el bicho y el micrófono.
    int b = H - kPad;
    auto box = [&](int y, int zone, bool on) {
      Rect r{(int)std::round(cx - kBtn / 2.0f), y, kBtn, kBtn};
      bool hot = st.hover == zone;
      if (on) {
        cv.fill_round_rect(r, 12, th.accent);
      } else {
        cv.fill_round_rect(r, 12, th.hover);
        cv.stroke_round_rect(r, 12, hot ? th.accent : th.line);
      }
      ui.add_zone(r, zone);
      return r;
    };
    Rect bb = box(b - kBtn, Z_WIDGET_OPEN, false);
    const Image& face = ui.avatar;
    if (!face.empty()) cv.draw_image(face, bb.x + (kBtn - face.w) / 2, bb.y + (kBtn - face.h) / 2, face.w / 2);
    b -= kBtn;
    if (d.mic_ok) {  // sin micrófono, no va
      b -= XS;
      Rect mb = box(b - kBtn, Z_MIC, rec);
      icon_centered(ICON_MIC, ui.icon_15_semibold, mb, rec ? th.on_accent : st.hover == Z_MIC ? th.accent : th.text2,
                    stt ? 0.4f : 1.0f);
      b -= kBtn;
    }

    // Arriba del micrófono, de abajo hacia arriba: la raya, el volumen (abajo = más fuerte: es la acostada girada), el parlante
    // y siguiente / play-pausa / anterior.
    if (!rec && !busy) {
      b -= MD;  // aire entre el micrófono, la raya y el volumen (con XS quedaba pegado)
      cv.fill_rect(Rect{(int)std::round(cx) - 10, b - 1, 20, 1}, th.line);
      b -= 1 + MD;
      constexpr int bh = 4 + 15 + 4, kSlider = 64, kKnob = 6;
      bool known = now.volume >= 0;
      float op = known ? 1.0f : 0.5f;
      int sy = b - kKnob - kSlider;  // arriba de la barrita
      float p = known ? now.volume / 100.0f : 0;
      int tx = (int)std::round(cx) - 2;
      cv.fill_round_rect(Rect{tx, sy, 4, kSlider}, 2, th.line, op);
      if (p > 0) {
        int fh = std::max(4, (int)std::round(kSlider * p));
        cv.fill_round_rect(Rect{tx, sy, 4, fh}, 2, th.accent, op);
      }
      if (known) cv.fill_ring(cx, sy + kSlider * p, 0, (float)kKnob, th.accent);
      ui.add_zone(Rect{(int)std::round(cx) - 16, sy - kKnob, 32, kSlider + 2 * kKnob}, Z_VOLUME);
      Rect ir{(int)std::round(cx) - 16, sy - kKnob - SM - bh, 32, bh};
      icon_rot(known && now.volume == 0 ? ICON_VOLUME_OFF : ICON_VOLUME_UP, ui.icon_15_semibold, ir,
                    st.hover == Z_VOL_ICON && known ? th.accent : th.text2, op);
      ui.add_zone(ir, Z_VOL_ICON);
      b = ir.y - SM;
      int play = now.playing ? Z_PAUSE : Z_PLAY;
      const std::pair<uint32_t, int> btns[3] = {{ICON_SKIP_NEXT, Z_NEXT},
                                                {now.playing ? ICON_PAUSE : ICON_PLAY, play},
                                                {ICON_SKIP_PREV, Z_PREV}};
      for (const auto& bt : btns) {
        Rect br{(int)std::round(cx) - 16, b - bh, 32, bh};
        Color c = bt.second == play || st.hover == bt.second ? th.accent : th.text2;
        icon_rot(bt.first, ui.icon_15_semibold, br, c, st.hover == bt.second && bt.second == play ? 0.8f : 1.0f);
        ui.add_zone(br, bt.second);
        b -= bh + XS;
      }
    }
    int text_bottom = b - SM;

    // Arriba: el CD (o las barritas, o el bicho bailando).
    float dcy = kPad + kDisc / 2.0f;
    if (rec) {
      for (int i = 0; i < 5; ++i) {
        float wob = 0.6f + 0.4f * (float)std::sin(d.mic_rec_ms / 90.0 + i * 1.7);
        float h = 4 + 24 * std::min(1.0f, d.mic_level * 3) * wob;
        Rect bar{(int)std::round(cx - 12 + 6 * i - 1), (int)std::round(dcy - h / 2), 3, (int)std::round(h)};
        cv.fill_round_rect(bar, 1.5f, th.accent);
      }
    } else if (busy && !ui.dance.empty()) {
      const Image& f = ui.dance[(size_t)(d.think_ms * Ui::kDanceFps / 1000) % ui.dance.size()];
      cv.draw_image(f, (int)std::round(cx - f.w / 2.0f), (int)std::round(dcy - f.h / 2.0f));
    } else {
      const Image& cover = now.cover.empty() ? ui.no_cover42 : now.cover;
      cv.draw_disc(cover, cx, dcy, now.angle);
      cv.fill_ring(cx, dcy, 0, 5, th.sidebar);
      cv.fill_ring(cx, dcy, 4, 5, th.line);
    }
    int y = kPad + kDisc + 12;
    float avail = (float)(text_bottom - y);

    // Abajo del CD, girados: el título a la derecha y el tiempo a su izquierda (se leen de arriba hacia abajo).
    int col = (int)std::round(cx) + (18 + 16) / 2;  // borde derecho de las dos columnas juntas
    if (rec) {
      int s = (int)(d.mic_rec_ms / 1000);
      std::string secs = std::to_string(s / 60) + ":" + (s % 60 < 10 ? "0" : "") + std::to_string(s % 60);
      text_down(ui.mono_sm, 16, (int)std::round(cx) + 8, y, secs, th.accent, avail, th.sidebar);
    } else if (busy) {
      double ms = stt ? d.mic_ms : d.think_ms;
      for (int i = 0; i < 3; ++i) {
        float op = 0.75f + 0.25f * (float)std::cos((ms - 150.0 * i) / 2000.0 * 6.2831853);
        cv.fill_round_rect(Rect{(int)std::round(cx) - 2, y + 6 * i, 4, 4}, 2, th.accent, op);
      }
      int zc = stt ? Z_STT_CANCEL : Z_BRAIN_CANCEL;
      Rect xr{(int)std::round(cx - 14), y + 16 + SM, 28, 28};
      bool hot = st.hover == zc;
      cv.fill_round_rect(xr, 8, th.bg);
      cv.stroke_round_rect(xr, 8, hot ? th.text2 : th.line);
      icon_centered(ICON_CLOSE, ui.icon_14, xr, hot ? th.text : th.text2);
      ui.add_zone(xr, zc);
    } else {
      bool idle = now.title.empty();
      const std::string& label = idle ? t("bar.idle") : now.title;
      text_down(ui.body_sm_medium, 18, col, y, label, idle ? th.text2 : th.text, avail, th.sidebar,
                marquee_off(text_width(ui.body_sm_medium, label), avail));
      if (!d.widget_note.empty())
        text_down(ui.body_sm, 16, col - 18, y, d.widget_note, th.text2, avail, th.sidebar);
      else if (!now.time.empty())
        text_down(ui.mono_sm, 16, col - 18, y, now.length.empty() ? now.time : now.time + " / " + now.length, th.text2,
                  avail, th.sidebar);
    }

    cv.stroke_round_rect(Rect{0, 0, W, H}, 16, rec ? th.accent : th.line);
  }

  // Un chat de la columna (mockups: py-1.5, px-2.5). El activo: en amarillo, como el tema que suena, con la raya
  // a la izquierda y semibold. Fijado: alfiler amarillo antes del título. A la derecha, ⋮ abre el menú (fijar, renombrar,
  // borrar). Renombrando: el campo. Borrando: "¿borrar? sí  no".
  void chat_row(int i, int x, float y, int w) {
    constexpr int kH = kChatRow, kPadL = 10, kDots = 21;
    const ChatData& c = d.chats[i];
    int act = Z_CHAT_ACT + CHAT_ACTIONS * i;
    bool active = st.active_chat == i;  // también en escanear y ajustes: a cuál se vuelve
    bool hot = st.hover == Z_CHAT_ROW + i || (st.hover >= act && st.hover < act + CHAT_ACTIONS);
    Rect row{x, (int)y, w, kH};
    if (active) {
      cv.fill_round_rect(row, 0, 8, 8, 0, th.accent_bg);
      cv.fill_rect(Rect{x, (int)y, 2, kH}, th.accent);
    } else if (hot || d.chat_menu == i) {
      cv.fill_round_rect(row, 8, th.hover);
    }
    ui.add_zone(row, Z_CHAT_ROW + i);
    const TextStyle& s = active ? ui.body_sm_medium : ui.body_sm;
    float tx = (float)(x + kPadL), ty = y + (kH - 18) / 2.0f;
    if (d.renaming == i) {
      field(Z_FIELD_CHAT, tx, ty, (float)(w - kPadL - SM));
      return;
    }
    if (d.confirm_delete == i) {
      // "⚠ ¿borrar? no / sí", igual que al borrar los tags en escanear (CHAT_DELETE_NO y, a continuación, _YES).
      const float my = y + (kH - 16) / 2.0f;
      icon(ICON_WARNING, ui.icon_12, tx, my + 2, th.error);
      tx += 12 + XS;
      tx += text(ui.mono_sm, tx, my, t("chats.delete_ask"), th.text) + MD;
      Gui::modes(ui.mono_sm, tx, std::round(baseline_for(ui.mono_sm, my)), {t("common.no"), t("common.yes")}, -1, false, act + CHAT_DELETE_NO);
      return;
    }
    if (c.pinned) {
      icon(ICON_PIN, ui.icon_14, tx - 1, y + (kH - 14) / 2.0f, th.accent);
      tx += 13 + XS;
    }
    // ⋮ (p-1 mr-1): solo con el mouse en la fila o con el menú abierto; amarillo con el mouse encima.
    Rect dots{x + w - XS - kDots, (int)y + (kH - kDots) / 2, kDots, kDots};
    int zd = act + CHAT_MENU;
    bool dots_on = st.hover == zd || d.chat_menu == i;
    if (hot || d.chat_menu == i) icon_centered(ICON_MORE_VERT, ui.icon_14, dots, dots_on ? th.accent : th.text2);
    float tw = dots.x - SM - tx;
    text(s, tx, ty, ellipsize(s, c.title, tw), active ? th.accent_fg : hot ? th.text : th.text2);
    ui.add_zone(dots, zd);
  }

  // El menú ⋮ de un chat, debajo de su fila (o arriba, si no entra): fijar, renombrar y borrar.
  void chat_menu(int i, int row_right, float row_y, float row_h) {
    constexpr int kW = 144, kItem = 30, kPadY = 4;
    const ChatData& c = d.chats[i];
    int h = 2 * kPadY + 3 * kItem + 2;
    int top = (int)std::round(row_y + row_h + XS);
    if (top + h > cv.height() - SM) top = (int)std::round(row_y - XS - h);
    Rect box{row_right - kW, top, kW, h};
    cv.fill_round_rect(box, 16, th.sidebar);
    cv.stroke_round_rect(box, 16, th.line);
    ui.add_zone(box, Z_CHAT_MENU);
    struct Item { uint32_t icon; std::string label; int action; };
    const Item items[3] = {{ICON_PIN, t(c.pinned ? "chats.unpin" : "chats.pin"), CHAT_PIN},
                           {ICON_EDIT, t("chats.rename"), CHAT_RENAME},
                           {ICON_DELETE, t("chats.delete"), CHAT_DELETE}};
    int act = Z_CHAT_ACT + CHAT_ACTIONS * i;
    float y = (float)(box.y + 1 + kPadY);
    for (const Item& it : items) {
      int z = act + it.action;
      bool hot = st.hover == z;
      Rect r{box.x + 1, (int)y, box.w - 2, kItem};
      if (hot) cv.fill_rect(r, th.hover);
      Color ic = it.action == CHAT_PIN && c.pinned ? th.accent : th.text2;
      icon(it.icon, ui.icon_14, (float)(r.x + 12), y + (kItem - 14) / 2.0f, ic);
      text(ui.body_sm, (float)(r.x + 12 + 13 + SM), y + (kItem - 18) / 2.0f, it.label, th.text);
      ui.add_zone(r, z);
      y += kItem;
    }
  }

  // Un párrafo que se parte en renglones de ancho `w`. Devuelve su alto.
  float para(std::string_view s, const TextStyle& st, InkRole role, float x, float y, float w) {
    RichText t;
    t.append(s, st, role);
    RichLayout lay = layout_rich(t, st, w);
    RichDraw rd;
    rd.theme = &th;
    draw_rich(cv, t, lay, x, y, rd);
    return lay.height;
  }

  // El panel de una banda, encima de la pantalla, contra el borde derecho.
  void band_panel() {
    BandPanel& b = d.band;
    b.scroll = std::clamp(b.scroll, 0.0f, std::max(0.0f, b.content_h - b.view_h));  // con el alto del cuadro anterior
    int W = cv.width(), H = cv.height();
    int pw = std::min(420, W - main_left());  // con la ventana angosta tapa el chat
    if (pw < 200) return;
    Rect box{W - pw, d.title_h, pw, H - d.title_h};  // debajo de los botones de la ventana
    cv.fill_rect(box, th.bg);
    vline(box.x, box.y, box.h, th.line);
    ui.add_zone(box, Z_BAND_PANEL);
    Rect inner{box.x + 1, box.y, box.w - 1, box.h};
    cv.push_clip(inner);
    float x = inner.x + LG, w = inner.w - 2 * LG;
    float top = inner.y + LG;
    float y = top - b.scroll;
    auto zone = [&](const Rect& r, int id) {  // solo lo que se ve
      int t = std::max(r.y, inner.y), bt = std::min(r.bottom(), inner.bottom());
      if (bt > t) ui.add_zone(Rect{r.x, t, r.w, bt - t}, id);
    };
    auto section = [&](const std::string& title) {
      y += LG;
      tracked(ui.mono_sm, x, y, title, 0.05f * 11, th.text2);
      y += 16 + XS;
      hline((int)x, (int)y, (int)w, th.line);
      y += 1 + SM;
    };

    // Nombre (deja lugar para la × de arriba a la derecha).
    y += para(b.name, ui.title_lg, InkRole::Text, x, y, w - 24);
    y += XS;
    // La foto de Wikipedia, debajo del nombre: entera (como "contain"), achicada hasta que entre en el
    // ancho del panel y 240 de alto, y centrada.
    if (!b.photo_src.empty()) {
      y += XS;
      float k = std::min(w / b.photo_src.w, 240.0f / b.photo_src.h);
      int pw2 = std::max(1, (int)std::round(b.photo_src.w * k)), ph = std::max(1, (int)std::round(b.photo_src.h * k));
      if (b.photo.w != pw2 || b.photo.h != ph) b.photo = image_scale(b.photo_src, pw2, ph);
      cv.draw_image(b.photo, (int)std::round(x + (w - pw2) / 2), (int)y, 4);
      y += b.photo.h + SM;
    }

    std::string facts;
    for (const std::string& g : split(b.genres, ';'))
      if (!trim(g).empty()) facts += (facts.empty() ? "" : " \xC2\xB7 ") + trim(g);
    if (!b.country.empty()) facts += (facts.empty() ? "" : " \xC2\xB7 ") + b.country;
    if (facts.empty()) facts = t("band.untagged");
    y += para(facts, ui.mono_sm, InkRole::Text2, x, y, w);
    if (b.locked) {
      y += XS;
      y += para(t("band.corrected"), ui.mono_sm, InkRole::Accent, x, y, w);
    }
    if (!b.notes.empty()) {
      y += SM;
      y += para(b.notes, ui.body_sm, InkRole::Text2, x, y, w);
    }

    // "▶ poner todo"
    y += MD;
    {
      bool hot = st.hover == Z_BAND_PLAY;
      icon(ICON_PLAY, ui.icon_14, x, y + 2, th.accent);
      float tw = text(ui.body_sm_bold, x + 14 + XS, y, t("band.play_all"), hot ? th.text : th.accent);
      zone(Rect{(int)x - 2, (int)y - 2, (int)(14 + XS + tw) + 4, 22}, Z_BAND_PLAY);
      y += 18;
    }

    section("WIKIPEDIA");
    switch (b.wiki) {
      case BandPanel::WikiNone:
      case BandPanel::WikiLoading:
        y += para(t("wiki.searching"), ui.body_sm, InkRole::Text2, x, y, w);
        break;
      case BandPanel::WikiMissing:
        y += para(t("wiki.missing"), ui.body_sm, InkRole::Text2, x, y, w);
        break;
      case BandPanel::WikiError:
        y += para(t("wiki.error", {{"error", b.wiki_error}}), ui.body_sm, InkRole::Error, x, y, w);
        break;
      case BandPanel::WikiOk: {
        y += para(b.wiki_title, ui.body_sm_bold, InkRole::Text, x, y, w);
        y += XS;
        y += para(b.wiki_text, ui.body_sm, InkRole::Text, x, y, w);
        y += XS;
        bool hot = st.hover == Z_BAND_WIKI;
        float tw = text(ui.body_sm, x, y, t("wiki.read"), hot ? th.text : th.accent);
        zone(Rect{(int)x - 2, (int)y - 2, (int)tw + 4, 22}, Z_BAND_WIKI);
        y += 18;
        break;
      }
    }

    // Sus discos: año, título y cuántos temas. Clic = suena.
    section(t("band.your_albums", {{"n", num((int64_t)b.albums.size())}}));
    constexpr int kRow = 26;
    float year_w = text_width(ui.mono_sm, "0000") + SM;
    for (size_t i = 0; i < b.albums.size(); ++i) {
      const BandPanel::Album& a = b.albums[i];
      int z = Z_BAND_ALBUM + (int)i, zp = Z_BAND_ALBUM_PLAY + (int)i;
      bool hot = st.hover == z || st.hover == zp;
      Rect row{(int)x - SM, (int)y, (int)w + 2 * SM, kRow};
      if (hot) cv.fill_rect(row, th.sidebar);
      float ty = y + (kRow - 18) / 2.0f;
      text(ui.mono_sm, x, ty + 1, a.year ? std::to_string(a.year) : "", th.text2);
      // A la derecha: cuántos temas; con el mouse encima, un ▶ que lo pone a sonar.
      std::string n = t("common.tracks", (int64_t)a.tracks);
      float nw = text_width(ui.mono_sm, n);
      text(ui.mono_sm, x + w - nw - (hot ? 14 + SM : 0), ty + 1, n, th.text2);
      text(ui.body_sm, x + year_w, ty, ellipsize(ui.body_sm, a.title, w - year_w - nw - SM - (hot ? 14 + SM : 0)),
           hot ? th.accent : th.text);
      zone(row, z);
      if (hot) {
        Rect pb{(int)(x + w - 14 - 2), (int)y, 14 + 4 + SM, kRow};
        icon(ICON_PLAY, ui.icon_14, x + w - 14, y + (kRow - 14) / 2.0f, st.hover == zp ? th.text : th.accent);
        zone(pb, zp);
      }
      y += kRow;
    }
    if (b.loose_tracks > 0) {
      y += XS;
      std::string s = t("band.loose", (int64_t)b.loose_tracks);
      y += para(s, ui.body_sm, InkRole::Text2, x, y, w);
    }
    if (b.albums.empty() && b.loose_tracks == 0) y += para(t("band.none"), ui.body_sm, InkRole::Text2, x, y, w);

    // Los de Discogs que no están en la colección.
    if (!b.missing.empty()) {
      section(t("band.missing", {{"n", num((int64_t)b.missing.size())}}));
      for (const auto& m : b.missing) {
        float ty = y + (kRow - 18) / 2.0f;
        text(ui.mono_sm, x, ty + 1, m.first ? std::to_string(m.first) : "", th.text2);
        text(ui.body_sm, x + year_w, ty, ellipsize(ui.body_sm, m.second, w - year_w), th.text2);
        y += kRow;
      }
    }
    y += LG;
    b.content_h = y + b.scroll - top + LG;
    b.view_h = (float)inner.h;
    cv.pop_clip();

    // La × arriba a la derecha, fija.
    Rect cb{inner.right() - LG - 20 + 4, inner.y + LG - 2, 20, 20};
    bool hot = st.hover == Z_BAND_CLOSE;
    icon(ICON_CLOSE, ui.icon_14, cb.x + 3, cb.y + 3, hot ? th.text : th.text2);
    ui.add_zone(cb, Z_BAND_CLOSE);
  }

  // El panel de un disco: tapa y datos, acciones, Wikipedia, los temas y lo de Discogs.
  void album_panel() {
    AlbumPanel& a = d.album;
    a.scroll = std::clamp(a.scroll, 0.0f, std::max(0.0f, a.content_h - a.view_h));
    int W = cv.width(), H = cv.height();
    int pw = std::min(420, W - main_left());
    if (pw < 200) return;
    Rect box{W - pw, d.title_h, pw, H - d.title_h};
    cv.fill_rect(box, th.bg);
    vline(box.x, box.y, box.h, th.line);
    ui.add_zone(box, Z_ALBUM_PANEL);
    Rect inner{box.x + 1, box.y, box.w - 1, box.h};
    cv.push_clip(inner);
    float x = inner.x + LG, w = inner.w - 2 * LG;
    float top = inner.y + LG;
    float y = top - a.scroll;
    auto zone = [&](const Rect& r, int id) {
      int t = std::max(r.y, inner.y), bt = std::min(r.bottom(), inner.bottom());
      if (bt > t) ui.add_zone(Rect{r.x, t, r.w, bt - t}, id);
    };
    auto section = [&](const std::string& title) {
      y += LG;
      tracked(ui.mono_sm, x, y, title, 0.05f * 11, th.text2);
      y += 16 + XS;
      hline((int)x, (int)y, (int)w, th.line);
      y += 1 + SM;
    };
    auto link = [&](float lx, float ly, const std::string& t, int z, bool bold) {
      bool hot = st.hover == z;
      float tw = text(bold ? ui.body_sm_bold : ui.body_sm, lx, ly, t, hot ? th.text : th.accent);
      zone(Rect{(int)lx - 2, (int)ly - 2, (int)tw + 4, 22}, z);
      return tw;
    };

    // Tapa a la izquierda (sin tapa, la de "no hay tapa") y, al lado, título, artista y datos.
    constexpr int kCover = 96;
    float tx = x, tw = w - 24;  // lugar para la ×
    float head_top = y;
    const Image& cover = !a.cover.empty() ? a.cover : ui.no_cover96;
    if (!cover.empty()) {
      cv.draw_image(cover, (int)x, (int)y, 4);
      tx = x + kCover + MD;
      tw = w - kCover - MD - 24;
    }
    y += para(a.title, ui.title_lg, InkRole::Text, tx, y, tw);
    y += XS;
    if (!a.artist.empty()) {
      link(tx, y, ellipsize(ui.body_sm, a.artist, tw), Z_ALBUM_BAND, false);
      y += 18 + XS;
    }
    y += para(a.facts, ui.mono_sm, InkRole::Text2, tx, y, cover.empty() ? w : w - kCover - MD);
    if (!cover.empty()) y = std::max(y, head_top + kCover);

    // "▶ poner disco   encolar   abrir carpeta"
    y += MD;
    {
      float ax = x;
      bool hot = st.hover == Z_ALBUM_PLAY;
      icon(ICON_PLAY, ui.icon_14, ax, y + 2, th.accent);
      float bw = text(ui.body_sm_bold, ax + 14 + XS, y, t("album.play"), hot ? th.text : th.accent);
      zone(Rect{(int)ax - 2, (int)y - 2, (int)(14 + XS + bw) + 4, 22}, Z_ALBUM_PLAY);
      ax += 14 + XS + bw + LG;
      for (int k = 0; k < (a.remote ? 1 : 2); ++k) {
        int z = k ? Z_ALBUM_FOLDER : Z_ALBUM_QUEUE;
        hot = st.hover == z;
        bw = text(ui.body_sm, ax, y, t(k ? "album.open_folder" : "album.queue"), hot ? th.text : th.text2);
        zone(Rect{(int)ax - 2, (int)y - 2, (int)bw + 4, 22}, z);
        ax += bw + LG;
      }
      y += 18;
    }

    section("WIKIPEDIA");
    switch (a.wiki) {
      case BandPanel::WikiNone:
      case BandPanel::WikiLoading:
        y += para(t("wiki.searching"), ui.body_sm, InkRole::Text2, x, y, w);
        break;
      case BandPanel::WikiMissing:
        y += para(t("wiki.missing"), ui.body_sm, InkRole::Text2, x, y, w);
        break;
      case BandPanel::WikiError:
        y += para(t("wiki.error", {{"error", a.wiki_error}}), ui.body_sm, InkRole::Error, x, y, w);
        break;
      case BandPanel::WikiOk:
        y += para(a.wiki_title, ui.body_sm_bold, InkRole::Text, x, y, w);
        y += XS;
        y += para(a.wiki_text, ui.body_sm, InkRole::Text, x, y, w);
        y += XS;
        link(x, y, t("wiki.read"), Z_ALBUM_WIKI, false);
        y += 18;
        break;
    }

    // Los temas: número, título (y el artista si es otro) y duración. Clic = suena desde ahí.
    section(t("album.tracks", {{"n", num((int64_t)a.tracks.size())}}));
    constexpr int kRow = 26;
    float num_w = text_width(ui.mono_sm, "00");
    for (const AlbumPanel::Track& t : a.tracks) num_w = std::max(num_w, text_width(ui.mono_sm, t.num));
    num_w += SM;
    for (size_t i = 0; i < a.tracks.size(); ++i) {
      const AlbumPanel::Track& t = a.tracks[i];
      int z = Z_ALBUM_TRACK + (int)i;
      bool hot = st.hover == z;
      Rect row{(int)x - SM, (int)y, (int)w + 2 * SM, kRow};
      if (hot) cv.fill_rect(row, th.sidebar);
      float ty = y + (kRow - 18) / 2.0f;
      text(ui.mono_sm, x, ty + 1, t.num, th.text2);
      float dw = text_width(ui.mono_sm, t.time);
      text(ui.mono_sm, x + w - dw, ty + 1, t.time, th.text2);
      float room = w - num_w - dw - SM;
      float used = text(ui.body_sm, x + num_w, ty, ellipsize(ui.body_sm, t.title, room), hot ? th.accent : th.text);
      if (!t.artist.empty() && room - used > 40)
        text(ui.body_sm, x + num_w + used, ty, ellipsize(ui.body_sm, " \xE2\x80\x94 " + t.artist, room - used), th.text2);
      zone(row, z);
      y += kRow;
    }
    if (!a.discogs.empty()) {
      section("DISCOGS");
      y += para(a.discogs, ui.body_sm, InkRole::Text2, x, y, w);
    }
    y += LG;
    a.content_h = y + a.scroll - top + LG;
    a.view_h = (float)inner.h;
    cv.pop_clip();

    Rect cb{inner.right() - LG - 20 + 4, inner.y + LG - 2, 20, 20};
    bool hot = st.hover == Z_ALBUM_CLOSE;
    icon(ICON_CLOSE, ui.icon_14, cb.x + 3, cb.y + 3, hot ? th.text : th.text2);
    ui.add_zone(cb, Z_ALBUM_CLOSE);
  }

  // Barra de scroll fina (como la de la conversación), solo si no entra todo. `track`: dónde va (x y ancho
  // de la barra, y el alto que recorre); content / view / scroll en píxeles.
  void scrollbar(Rect track, float content, float view, float scroll) {
    if (content <= view + 0.5f || view <= 0 || track.h <= 0) return;
    int bh = std::max(24, (int)std::round(track.h * (view / content)));
    int by = track.y + (int)std::round((track.h - bh) * (scroll / (content - view)));
    cv.fill_rect(Rect{track.x, by, track.w, bh}, th.line);
  }

  // La columna, en tres tarjetas: arriba lo que suena (siempre a la vista), en el medio dos pestañas ("chats" y
  // las listas del chat) y, abajo de todo, escanear y ajustes.
  void sidebar() {
    const Rect col = column();
    const bool small = compact();
    const int split = now_split();
    now_card(Rect{col.x, col.y, col.w, split}, small, false);
    const int foot = nav_foot();
    const Rect c{col.x, col.y + split + col_gap(cv.height()), col.w, col.h - split - foot - 2 * col_gap(cv.height())};
    const int pad = small ? 10 : MD, x = c.x + 1 + MD, w = c.w - 2 * (1 + MD);
    int y = c.y + 1 + pad;

    // Las pestañas, sobre negro: la elegida, en amarillo lleno.
    Rect tabs{x, y, w, 38};
    cv.fill_round_rect(tabs, 12, th.bg);
    cv.stroke_round_rect(tabs, 12, th.line, 1.0f, 0.5f);
    int tw = (w - 2 * 5 - XS) / 2;
    for (int i = 0; i < 2; ++i) {
      // A la izquierda "chats" (side_tab 1), a la derecha las listas del chat (side_tab 0).
      Rect b{i ? tabs.right() - 5 - tw : tabs.x + 5, tabs.y + 5, tw, 28};
      int z = i ? Z_TAB_NOW : Z_TAB_CHATS;
      bool on = d.side_tab == (i ? 0 : 1);
      if (on) cv.fill_round_rect(b, 8, th.accent);
      std::string label = t(i ? "side.now" : "side.chats");
      const TextStyle& s = on ? ui.mono_sm_bold : ui.mono_sm;
      label = ellipsize(s, label, b.w - 2.0f * SM);  // en una columna angosta no entra entera
      text(s, std::round(b.x + (b.w - text_width(s, label)) / 2), b.y + 6.0f, label, on ? th.on_accent : st.hover == z ? th.text : th.text2);
      ui.add_zone(b, z);
    }
    y += tabs.h + pad;
    cv.fill_rect(Rect{c.x + 1, y, c.w - 2, 1}, th.line, 0.5f);
    y += 1 + pad;

    // En su tarjeta: "escanear" (mientras trabaja, "escaneando… 54%") y "ajustes". En una ventana baja, en un renglón.
    constexpr int kItem = kNavItem;
    const int by = col.bottom() - foot + 1 + nav_pad(), bottom = c.bottom() - 1;
    bool working = !d.scan.bar.empty();
    struct Item { std::string label; int id; Screen screen; };
    Item items[2] = {{working ? d.scan.bar : t("nav.scan"), Z_SCAN, Screen::Scan}, {t("nav.settings"), Z_SETTINGS, Screen::Settings}};
    for (int i = 0; i < 2; ++i) {
      const Item& it = items[i];
      bool active = st.screen == it.screen, h = st.hover == it.id;
      // En un renglón, "escanear" se queda con lo que sobra (su texto es el largo).
      int sw = small ? (int)std::ceil(text_width(ui.body_sm_medium, items[1].label)) + 20 : 0;
      Rect r = small ? (i ? Rect{x + w - sw, by, sw, kItem} : Rect{x, by, w - sw - SM, kItem}) : Rect{x, by + i * (kItem + XS), w, kItem};
      if (active) {
        cv.fill_round_rect(r, 0, 8, 8, 0, th.hover);
        cv.fill_rect(Rect{r.x, r.y, 2, kItem}, th.accent);
      }
      const TextStyle& s = active ? ui.body_sm_medium : ui.body_sm;
      text(s, r.x + 10.0f, r.y + (kItem - 18) / 2.0f, ellipsize(s, it.label, r.w - 12.0f),
           active || h ? th.text : i == 0 && working ? th.accent : th.text2);
      ui.add_zone(r, it.id);
    }

    if (d.side_tab == 0) {
      playlist(Rect{x, y, w, bottom - pad - y});
    } else {
      chats_tab(x, y, w, bottom - pad);
    }
  }

  // La pestaña de los chats (mock sidebar_pesta_a_chats.html): una tarjeta como la de la lista, con "todos tus
  // chats" y "+ nuevo chat" en un renglón, y los chats (con la rueda, los que no entran).
  void chats_tab(int cx, int top, int cw, int bottom) {
    constexpr int kPad = 12, kHead = 26, kRow = kChatRow + 2;
    int content = d.chats.empty() ? 0 : (int)d.chats.size() * kRow - 2;
    int vh = std::clamp(content, 0, std::max(0, bottom - top - 2 * kPad - kHead - SM));
    cv.fill_round_rect(Rect{cx, top, cw, 2 * kPad + kHead + (vh > 0 ? SM + vh : 0)}, 16, over(th.sidebar, th.raised, 0.5f));
    int x = cx + kPad, w = cw - 2 * kPad, y = top + kPad;

    const std::string head = t("chats.header"), add = t("chats.new");
    int bw = 1 + 10 + 14 + XS + (int)std::ceil(text_width(ui.mono_sm, add)) + 10 + 1;
    Rect nb{x + w - bw, y, bw, kHead};
    black_button(nb, st.hover == Z_NEW_CHAT);
    icon(ICON_ADD, ui.icon_14, nb.x + 11.0f, y + (kHead - 14) / 2.0f, th.accent);
    text(ui.mono_sm, nb.x + 11.0f + 14 + XS, y + (kHead - 16) / 2.0f, add, th.accent);
    ui.add_zone(nb, Z_NEW_CHAT);
    // Con la columna angosta no entran los dos: queda el botón.
    if (XS + text_width(ui.mono_sm, head) + SM <= w - bw) text(ui.mono_sm, x + (float)XS, y + (kHead - 16) / 2.0f, head, th.text2);
    y += kHead + SM;

    Rect lr{x, y, w, vh};
    if (d.chats_reveal >= 0) {  // un chat nuevo: que quede a la vista
      float rt = (float)d.chats_reveal * kRow;
      if (rt < d.chats_scroll) d.chats_scroll = rt;
      if (rt + kChatRow > d.chats_scroll + lr.h) d.chats_scroll = rt + kChatRow - lr.h;
      d.chats_reveal = -1;
    }
    d.chats_scroll = std::clamp(d.chats_scroll, 0.0f, (float)std::max(0, content - lr.h));
    ui.add_zone(lr, Z_CHAT_LIST);
    size_t first_zone = ui.zones_.size();
    cv.push_clip(lr);
    float menu_y = -1;
    for (int i = 0; i < (int)d.chats.size(); ++i) {
      float ry = lr.y + i * (float)kRow - d.chats_scroll;
      if (ry + kChatRow <= lr.y) continue;
      if (ry >= lr.y + lr.h) break;
      chat_row(i, x, std::round(ry), w);
      if (i == d.chat_menu) menu_y = std::round(ry);
    }
    cv.pop_clip();
    ui.zones_.clip(first_zone, lr);
    scrollbar(Rect{x + w + 5, lr.y, 3, lr.h}, (float)content, (float)lr.h, d.chats_scroll);

    // El menú ⋮ abierto, encima de todo lo de la columna.
    if (d.chat_menu >= 0 && d.chat_menu < (int)d.chats.size() && menu_y >= 0) chat_menu(d.chat_menu, x + w, menu_y, kChatRow);
  }

  // Los botones de la ventana (mock del 2026-12-17): minimizar, maximizar / restaurar y cerrar, con líneas de
  // 1 px, arriba a la derecha. El resto de la franja la arrastra (App::on_hit).
  void window_buttons() {
    if (!d.title_h) return;
    constexpr int kW = 42;
    const int h = d.title_h;
    for (int i = 0; i < 3; ++i) {
      Rect b{cv.width() - (3 - i) * kW, 0, kW, h};
      int z = Z_WIN_MIN + i;
      bool hot = st.hover == z;
      if (hot) cv.fill_rect(b, i == 2 ? Color(0xC42B1C) : th.hover);  // el rojo de cerrar de Windows
      Color c = hot ? th.text : th.text2;
      int x = b.x + (kW - 10) / 2, y = (h - 10) / 2;
      auto frame = [&](int fx, int fy, int s) {
        cv.fill_rect(Rect{fx, fy, s, 1}, c);
        cv.fill_rect(Rect{fx, fy + s - 1, s, 1}, c);
        cv.fill_rect(Rect{fx, fy + 1, 1, s - 2}, c);
        cv.fill_rect(Rect{fx + s - 1, fy + 1, 1, s - 2}, c);
      };
      if (i == 0) {
        cv.fill_rect(Rect{x, h / 2, 10, 1}, c);
      } else if (i == 1 && d.maximized) {  // restaurar: dos ventanas, la de atrás asoma arriba a la derecha
        frame(x, y + 2, 8);
        cv.fill_rect(Rect{x + 2, y, 8, 1}, c);
        cv.fill_rect(Rect{x + 9, y + 1, 1, 7}, c);
      } else if (i == 1) {
        frame(x, y, 10);
      } else {
        icon_centered(ICON_CLOSE, ui.icon_14, b, c);
      }
      ui.add_zone(b, z);
    }
  }

  // Caja del contenido principal: max-w-2xl centrada, px-8 py-8.
  Rect main_box() {
    int W = cv.width(), H = cv.height();
    int left = main_left(), avail = W - left;
    int mw = std::min(kMainMax, avail);
    int mx = left + (avail - mw) / 2;
    int px = W < 900 ? MD : XL, py = compact() ? MD : XL;
    return Rect{mx + px, d.title_h + py, mw - 2 * px, H - d.title_h - 2 * py};
  }

  // --- Pantallas ---------------------------------------------------------------

  // "serial: [campo] [activar]" en un renglón de 16 (ajustes y la pantalla del serial).
  void serial_row(float x, float y, float w) {
    const std::string go = t("serial.activate");
    float gw = 1 + 10 + text_width(ui.mono_sm, go) + 10 + 1;
    float lw = text(ui.mono_sm, x, y, t("settings.serial_label"), th.text2);
    field(Z_FIELD_SERIAL, x + lw + SM, y, w - lw - SM - (d.serial_ok ? 0 : gw + SM));
    if (d.serial_ok) return;
    Rect b{(int)(x + w - gw), (int)y - 6, (int)gw, 28};
    black_button(b, st.hover == Z_SERIAL_GO);
    text(ui.mono_sm, b.x + 11.0f, y, go, th.accent);
    button_zone(b, Z_SERIAL_GO);
  }

  // Friends & family: la marca de agua, apenas visible y por detrás de todo, en renglones corridos.
  void watermark(int left) {
    if (d.ff_until.empty()) return;
    const std::string s = t("ff.watermark", {{"date", d.ff_until}});
    const Color c = over(th.bg, th.text, 0.07f);
    float tw = text_width(ui.title_lg, s) + 2 * XL;
    int row = 0;
    for (int y = d.title_h + XL; y < cv.height(); y += 110, ++row)
      for (float x = left - (row % 2 ? tw / 2 : 0); x < cv.width(); x += tw) text(ui.title_lg, x, (float)y, s, c);
  }

  // La prueba terminó: el bicho no hace nada más hasta que se ponga un serial (y dónde comprarlo).
  void license() {
    int W = cv.width(), H = cv.height() - d.title_h;
    float w = std::min(560.0f, W - 2.0f * XL);
    float x = (W - w) / 2;
    // Friends & family vencida: el aviso y dónde comprarlo, sin campo para el serial (es otra versión).
    const bool ff = !d.ff_until.empty();
    const std::string body_s = ff ? t("ff.expired_body", {{"date", d.ff_until}}) : t("serial.body");
    RichText body;
    body.append(body_s, ui.body_md, InkRole::Text2);
    float bh = layout_rich(body, ui.body_md, w).height;
    float total = 32 + MD + bh + (ff ? 0 : XL + 16) + (d.settings_err[SS_SERIAL].empty() ? 0 : SM + 16) + (d.buy ? XL + 28 : 0);
    float y = d.title_h + std::max((float)MD, (H - total) / 2);
    cv.draw_image(ui.avatar, (int)x, (int)y);
    text(ui.title_lg, x + 32 + SM, y + 2, ff ? t("ff.expired_title") : t("serial.title"), th.text);
    y += 32 + MD;
    y += para(body_s, ui.body_md, InkRole::Text2, x, y, w);
    if (!ff) {
      y += XL;
      serial_row(x, y, w);
      y += 16;
    }
    if (!d.settings_err[SS_SERIAL].empty()) {
      y += SM;
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, d.settings_err[SS_SERIAL], w), th.error);
      y += 16;
    }
    if (d.buy) {
      y += XL;
      const std::string buy = t("serial.buy");
      Rect b{(int)x, (int)y, (int)(text_width(ui.body_md_bold, buy) + 2 * MD), 28};
      bool hot = st.hover == Z_BUY;
      cv.fill_round_rect(b, 8, hot ? over(th.accent, th.text, 0.15f) : th.accent);
      text(ui.body_md_bold, b.x + (float)MD, b.y + 4.0f, buy, th.bg);
      ui.add_zone(b, Z_BUY);
    }
  }

  // Al abrir, con bicho.db o bicho.ini roto: tapa todo y pregunta si se restaura el backup. No se sigue sin
  // contestar (la X cierra el bicho).
  void restore() {
    int W = cv.width(), H = cv.height() - d.title_h;
    float w = std::min(560.0f, W - 2.0f * XL);
    float x = (W - w) / 2;
    const std::string body_s = t("restore.body", {{"files", d.restore_files}, {"date", d.restore_date}});
    RichText body;
    body.append(body_s, ui.body_md, InkRole::Text2);
    float bh = layout_rich(body, ui.body_md, w).height;
    float total = 32 + MD + bh + XL + 28;
    float y = d.title_h + std::max((float)MD, (H - total) / 2);
    cv.draw_image(ui.avatar, (int)x, (int)y);
    text(ui.title_lg, x + 32 + SM, y + 2, t("restore.title"), th.text);
    y += 32 + MD;
    y += para(body_s, ui.body_md, InkRole::Text2, x, y, w);
    y += XL;
    // "restaurar" amarillo (como "comprar") y al lado "no, seguir así" negro.
    const std::string yes = t("restore.yes"), no = t("restore.no");
    Rect b{(int)x, (int)y, (int)(text_width(ui.body_md_bold, yes) + 2 * MD), 28};
    bool hot = st.hover == Z_RESTORE_YES;
    cv.fill_round_rect(b, 8, hot ? over(th.accent, th.text, 0.15f) : th.accent);
    text(ui.body_md_bold, b.x + (float)MD, b.y + 4.0f, yes, th.bg);
    ui.add_zone(b, Z_RESTORE_YES);
    Rect n{b.right() + SM, (int)y, (int)(text_width(ui.body_md_bold, no) + 2 * MD), 28};
    black_button(n, st.hover == Z_RESTORE_NO);
    text(ui.body_md_bold, n.x + (float)MD, n.y + 4.0f, no, th.text);
    ui.add_zone(n, Z_RESTORE_NO);
  }

  // "en tu colección: ▣ Slayer (7 discos) · ▣ Sepultura (6 discos)": las bandas que empiezan con la
  // última palabra del campo (clic: su panel). Si no hay ninguna, nada.
  void hint_row(float x, float y, float w) {
    if (!d.hint_on || d.hint_bands.empty()) return;
    const float right = x + w;
    float bl = std::round(baseline_for(ui.mono_sm, y));
    Ink dim{th.text2, 1.0f, th.text_lut};
    x += draw_text(cv, ui.mono_sm, x, bl, t("prompt.hint_in_collection"), dim) + SM;
    for (size_t i = 0; i < d.hint_bands.size(); ++i) {
      const AppData::HintBand& b = d.hint_bands[i];
      std::string count = " " + t("prompt.hint_albums", (int64_t)b.albums);
      float need = 12 + XS + text_width(ui.mono_sm, b.name) + text_width(ui.mono_sm, count);
      if (i > 0) {
        if (x + SM + text_width(ui.mono_sm, "\xC2\xB7") + SM + need > right) break;  // lo que no entra, no va
        x += SM;
        x += draw_text(cv, ui.mono_sm, x, bl, "\xC2\xB7", Ink{th.line, 1.0f, th.text_lut}) + SM;
      }
      int z = Z_HINT_BAND + (int)i;
      bool hot = st.hover == z;
      float x0 = x;
      Color c = hot ? th.accent : th.text;
      icon(ICON_LIBRARY, ui.icon_12, x, y + 2, c, hot ? 1.0f : 0.8f);
      x += 12 + XS;
      x += draw_text(cv, ui.mono_sm, x, bl, ellipsize(ui.mono_sm, b.name, std::max(0.0f, right - x)), Ink{c, hot ? 1.0f : 0.8f, th.text_lut});
      x += draw_text(cv, ui.mono_sm, x, bl, count, dim);
      ui.add_zone(Rect{(int)x0 - 2, (int)y - 2, (int)(x - x0) + 4, 20}, z);
    }
  }

  void chat() {
    Rect m = main_box();
    float x = m.x, w = m.w;

    // Abajo de todo, la caja del pedido (rounded-2xl, borde, py-2 pr-2 pl-4): el campo (crece hacia
    // arriba hasta 6 líneas), el modelo en una pastilla ("qwen3 4B ⌄") y el botón amarillo de mandar.
    ModelPicker& mp = d.models;
    std::string label = mp.label.empty() ? t("prompt.no_llm") : mp.label;
    float label_w = text_width(ui.mono_sm, label);
    constexpr float kSend = 36, kPillH = 28;
    float pill_w = std::ceil(10 + label_w + 6 + 13 + 10);  // px-2.5, gap-1.5, ícono body-sm
    // El micrófono va a la izquierda de todo; el campo, entre él y la pastilla del modelo (sin micrófono,
    // el campo empieza en la punta, con pl-4).
    float fx = d.mic_ok ? x + 1 + SM + kSend + SM : x + 1 + MD;
    float fw = x + w - SM - kSend - SM - pill_w - SM - fx;
    // Pasando a texto: el campo queda bloqueado, con "transcribiendo…" (lo escrito vuelve al terminar),
    // el modelo apagado y la ✕ en lugar de mandar.
    bool busy = d.mic == AppData::MicState::Transcribing;
    TextEdit locked;
    locked.style = d.prompt.style;
    TextEdit& shown = busy ? locked : d.prompt;
    d.prompt.set_width(fw);
    locked.set_width(fw);
    float ph = shown.height();
    float box_h = std::max(kSend, ph) + 2 * SM + 2;
    Rect box{(int)x, (int)std::round(m.bottom() - box_h), (int)w, (int)std::round(box_h)};
    cv.fill_round_rect(box, 16, th.raised);
    cv.stroke_round_rect(box, 16, th.line);
    // Editando un pedido: el aviso va sobre la caja, a la derecha.
    // Si no, con un modelo chico, el aviso de que puede contestar cualquier cosa.
    const std::string& note = !d.prompt_note.empty() ? d.prompt_note : mp.warn;
    if (!note.empty()) {
      float nw = text_width(ui.mono_sm, note);
      text(ui.mono_sm, x + w - nw, box.y - XS - 16, note, th.accent);
    }
    // Sobre la caja, a la izquierda, "en tu colección:" con la banda (en lo que deja el aviso).
    hint_row(x + 12, box.y - XS - 16, w - 24 - (note.empty() ? 0 : text_width(ui.mono_sm, note) + MD));
    float cy = box.y + box.h / 2.0f;
    if (busy) locked.draw(cv, fx, std::round(cy - ph / 2), th, false, false);
    else field(Z_PROMPT, fx, std::round(cy - ph / 2), fw);

    // El botón de mandar (w-9 h-9 rounded-xl, la flecha en on-primary).
    Rect send{box.right() - 1 - SM - (int)kSend, (int)std::round(cy - kSend / 2), (int)kSend, (int)kSend};
    bool send_hot = st.hover == Z_SEND;
    if (busy && d.stt_bubble) {  // la ✕ está en el globo: mandar, apagado
      cv.fill_round_rect(send, 12, th.accent, 0.3f);
      icon_centered(ICON_ARROW_FORWARD, ui.icon_15_semibold, send, th.on_accent, 0.6f);
    } else if (busy) {  // cancelar (Esc): el recuadro gris, sin amarillo
      cv.fill_round_rect(send, 12, th.bg);
      cv.stroke_round_rect(send, 12, send_hot ? th.text2 : th.line);
      icon_centered(ICON_CLOSE, ui.icon_14, send, send_hot ? th.text : th.text2);
    } else {
      cv.fill_round_rect(send, 12, th.accent, send_hot ? 0.9f : 1.0f);
      icon_centered(ICON_ARROW_FORWARD, ui.icon_15_semibold, send, th.on_accent);
    }
    if (!(busy && d.stt_bubble)) ui.add_zone(send, Z_SEND);

    // El micrófono, en la punta izquierda (mismo tamaño que mandar, con borde): grabando, amarillo y con un fondo que late con la voz;
    // pasando a texto, tres puntitos amarillos que titilan uno detrás del otro.
    Rect micr{box.x + 1 + SM, send.y, (int)kSend, (int)kSend};
    bool mic_hot = st.hover == Z_MIC;
    if (!d.mic_ok) {
      // Sin micrófono: no hay botón.
    } else if (d.mic == AppData::MicState::Recording) {
      ui.add_anim(micr);
      cv.fill_round_rect(micr, 12, th.accent_bg);
      cv.fill_round_rect(micr, 12, th.accent, 0.15f + 0.6f * std::min(1.0f, d.mic_level * 3));
      cv.stroke_round_rect(micr, 12, th.accent);
      icon_centered(ICON_MIC, ui.icon_15_semibold, micr, th.text);
    } else if (busy && d.stt_bubble) {
      cv.stroke_round_rect(micr, 12, th.line, 1.0f, 0.6f);
      icon_centered(ICON_MIC, ui.icon_15_semibold, micr, th.text2, 0.5f);
    } else if (busy) {
      ui.add_anim(micr);
      cv.fill_round_rect(micr, 12, th.bg);
      cv.stroke_round_rect(micr, 12, th.line);
      // animate-pulse (opacidad 1 → 0,5 → 1 en 2 s), corridos 150 ms; de 4 px, separados 4.
      for (int i = 0; i < 3; ++i) {
        double ph_ms = d.mic_ms - 150.0 * i;
        float op = 0.75f + 0.25f * (float)std::cos(ph_ms / 2000.0 * 6.2831853);
        Rect dot{micr.x + micr.w / 2 - 8 + 6 * i, micr.y + micr.h / 2 - 2, 4, 4};
        cv.fill_round_rect(dot, 2, th.accent, op);
      }
    } else {
      cv.stroke_round_rect(micr, 12, mic_hot ? th.text2 : th.line);
      icon_centered(ICON_MIC, ui.icon_15_semibold, micr, mic_hot ? th.text : th.text2);
    }
    if (!busy && d.mic_ok) ui.add_zone(micr, Z_MIC);

    // La pastilla del modelo (borde, rounded-lg, px-2.5 py-1.5).
    Rect pill{send.x - SM - (int)pill_w, (int)std::round(cy - kPillH / 2), (int)pill_w, (int)kPillH};
    bool hot = st.hover == Z_MODEL_PICK && !busy;
    Color lc = mp.open || hot ? th.text : th.text2;
    float pop = busy ? 0.5f : 1.0f;  // bloqueado: a media luz
    cv.stroke_round_rect(pill, 8, mp.open ? th.accent : th.line, 1.0f, busy ? 0.6f : 1.0f);
    float ly = pill.y + (kPillH - 16) / 2.0f;
    text(ui.mono_sm, pill.x + 10.0f, ly, label, mp.open ? th.accent : lc, pop);
    icon(mp.open ? ICON_EXPAND_LESS : ICON_EXPAND_MORE, ui.icon_12, pill.x + 10 + label_w + 6, ly + 2,
         mp.open ? th.accent : lc, pop);
    if (!busy) ui.add_zone(pill, Z_MODEL_PICK);

    if (st.active_chat >= 0 && st.active_chat < (int)d.chats.size()) {
      Conversation& c = d.chats[st.active_chat].convo;
      // Arriba, el chat abierto: el alfiler si está fijado y el nombre (Nunito 600, 15), con una raya abajo.
      const ChatData& open = d.chats[st.active_chat];
      // Pegado arriba (no con el aire de main_box): justo abajo de la franja de los botones de la ventana.
      const int top = d.title_h + (d.title_h ? XS : MD);
      float hx = x;
      if (open.pinned) {
        icon(ICON_PIN, ui.icon_14, hx, top + 4.0f, th.accent);
        hx += 14 + SM;
      }
      text(ui.body_md_medium, hx, (float)top, ellipsize(ui.body_md_medium, open.title, x + w - hx), th.text);
      int head = 22 + 12;
      hline((int)x, top + head, (int)w, th.line);
      head += 1 + MD;
      Rect view{(int)x, top + head, (int)w, std::max(0, box.y - (compact() ? LG : SECTION) - top - head)};
      c.shown_list = d.chats[st.active_chat].shown_list();
      c.layout(ui, w);
      c.set_view_height((float)view.h);
      // La zona de la conversación va abajo de las que dibuja.
      ui.add_zone(view, Z_CONVO);
      c.draw(cv, ui, th, view, st.hover, Z_LIST_SHOW, Z_MSG_ACT);
      // Chat vacío con bandas sin etiquetar: el aviso de que etiquetadas contesta mejor, con el link a escanear.
      if (c.msgs.empty() && d.untagged_bands > 0) {
        float ty = (float)view.y + MD;
        ty += para(t("chats.untagged", (int64_t)d.untagged_bands), ui.body_sm, InkRole::Text2, x, ty, w);
        ty += XS;
        std::string go = t("chats.untagged_go");
        float gw = text_width(ui.body_sm, go);
        text(ui.body_sm, x, ty, go, st.hover == Z_SCAN_STATUS ? th.text : th.accent);
        ui.add_zone(Rect{(int)x - 2, (int)ty - 2, (int)gw + 4, 22}, Z_SCAN_STATUS);
      }
    }
    if (mp.open && !mp.for_tag) model_menu(x + w, (float)box.y, (float)(d.title_h + MD));
  }

  // El menú del selector, desplegado hacia arriba de la caja (w-72, rounded-xl, py-2): los grupos con
  // "local" o "api" a la derecha, y la opción elegida resaltada en amarillo con su tilde.
  void model_menu(float right, float trigger_top, float top_limit) {
    ModelPicker& mp = d.models;
    constexpr int kW = 288, kHead = 24, kOpt = 32, kPadY = 8, kSep = 17, kPadX = 14;
    bool empty = mp.count() == 0;
    float ch = 2 * kPadY;
    for (size_t g = 0; g < mp.groups.size(); ++g) ch += (g ? kSep : 0) + kHead + kOpt * (float)mp.groups[g].items.size();
    if (empty) ch += kOpt;
    float bottom = trigger_top - 12;  // mb-3
    float hgt = std::min(ch + 2, bottom - top_limit);
    if (hgt < kOpt) return;
    Rect box{(int)(right - kW), (int)std::round(bottom - hgt), kW, (int)std::round(hgt)};
    if (mp.follow && mp.hot >= 0) {
      // Dónde cae la opción resaltada dentro del contenido del menú.
      float oy = kPadY;
      int flat = 0;
      for (size_t g = 0; g < mp.groups.size(); ++g) {
        oy += (g ? kSep : 0) + kHead;
        for (size_t k = 0; k < mp.groups[g].items.size(); ++k, ++flat) {
          if (flat == mp.hot) {
            float view_h = hgt - 2;
            if (oy < mp.scroll) mp.scroll = oy - (k == 0 ? kHead : 0);
            else if (oy + kOpt > mp.scroll + view_h) mp.scroll = oy + kOpt + kPadY - view_h;
          }
          oy += kOpt;
        }
      }
      mp.follow = false;
    }
    mp.scroll = std::clamp(mp.scroll, 0.0f, std::max(0.0f, ch + 2 - hgt));
    cv.fill_round_rect(box, 16, th.sidebar);
    cv.stroke_round_rect(box, 16, th.line);
    ui.add_zone(box, Z_MODEL_MENU);
    Rect inner{box.x + 1, box.y + 1, box.w - 2, box.h - 2};
    cv.push_clip(Rect{inner.x, inner.y + 6, inner.w, inner.h - 12});  // que no se salga por las esquinas
    float y = inner.y + kPadY - mp.scroll;
    float lx = inner.x + kPadX, rx = inner.right() - kPadX;
    auto zone = [&](const Rect& r, int id) {  // solo la parte visible del renglón
      int top = std::max(r.y, inner.y), bot = std::min(r.bottom(), inner.bottom());
      if (bot > top) ui.add_zone(Rect{r.x, top, r.w, bot - top}, id);
    };
    if (empty) {
      text(ui.mono_sm, lx, y + 8, t("models.none"), th.text2);
      zone(Rect{inner.x, (int)y, inner.w, kOpt}, Z_SETTINGS);
    }
    int flat = 0;
    for (size_t g = 0; g < mp.groups.size(); ++g) {
      const ModelGroup& gr = mp.groups[g];
      if (g) {
        cv.fill_rect(Rect{inner.x, (int)std::round(y + 8), inner.w, 1}, th.line);  // my-2
        y += kSep;
      }
      // Título del grupo: mayúsculas con tracking-wider; a la derecha, "local" o "api".
      tracked(ui.mono_sm, lx, y + 4, gr.title, 0.05f * 12, th.text2);
      bool local = lower_ascii(gr.title) == "ollama" || (!gr.items.empty() && gr.items[0].choice == "none");
      std::string where = t(local ? "models.local" : "models.api");
      text(ui.mono_sm, rx - text_width(ui.mono_sm, where), y + 4, where, th.text2, 0.75f);
      y += kHead;
      for (const ModelItem& it : gr.items) {
        Rect row{inner.x, (int)std::round(y), inner.w, kOpt};
        bool sel = !it.choice.empty() && it.choice == (mp.for_tag ? mp.tag_choice : mp.choice);
        bool hl = !it.choice.empty() && (st.hover == Z_MODEL_OPT + flat || mp.hot == flat);
        if (sel) {
          cv.fill_rect(row, th.accent_bg);
          cv.fill_rect(Rect{row.x, row.y, 2, row.h}, th.accent);
        } else if (hl) {
          cv.fill_rect(row, th.hover);
        }
        float ty = y + (kOpt - 16) / 2.0f;
        if (sel) icon(ICON_CHECK, ui.icon_14, lx, ty + 1, th.accent);
        float nx = lx + 13 + SM;
        Color c = it.choice.empty() ? th.text2 : sel ? th.accent_fg : th.text;
        float sw = it.size.empty() ? 0 : text_width(ui.mono_sm, it.size);
        const TextStyle& ns = sel ? ui.mono_sm_bold : ui.mono_sm;
        text(ns, nx, ty, ellipsize(ns, it.name, rx - nx - sw - SM - (sel ? 12 : 0)), c);
        if (sw > 0) {
          if (sel) {
            // El tamaño elegido, en una pastillita (px-1.5 py-0.5 rounded).
            Rect tag{(int)std::round(rx - sw - 6), (int)std::round(ty - 2), (int)std::ceil(sw) + 12, 20};
            tag.x -= 6;
            cv.fill_round_rect(tag, 4, th.hover);
            text(ui.mono_sm, tag.x + 6.0f, ty, it.size, th.accent);
          } else {
            text(ui.mono_sm, rx - sw, ty, it.size, th.text2);
          }
        }
        if (!it.choice.empty()) zone(row, Z_MODEL_OPT + flat);
        y += kOpt;
        ++flat;
      }
    }
    cv.pop_clip();
  }

  void scan() {
    Rect m = main_box();
    float x = m.x, w = m.w;
    const ScanView& sv = d.scan;
    bool bands = !sv.band_title.empty();
    // Alturas: título, folder y navidrome. Archivos: título, barra, contadores y el registro (gap-md,
    // pt-xs). Bandas, si hay: raya, pt-md, título, barra, contadores con el modelo y el botón, y la que se busca.
    constexpr float kRow = 27, kBtnH = 30;
    bool nd = !sv.nd_url.empty();  // navidrome solo si está configurado en ajustes
    float h1 = 24 + LG + kRow + (nd ? MD + kRow : 0);
    float h2_fixed = 16 + MD + 4 + MD + 16 + MD + XS;
    // Bandas: raya, título, barra, contadores, el modelo y "etiquetar", la que se mira, lo que gastó la
    // última pasada (si hubo) y "re-etiquetar todo" (si hay algo etiquetado).
    float h3 = bands ? SECTION + 1 + MD + 16 + MD + 4 + MD + 16 + MD + kBtnH + SM + 16 + SM +
                           (!sv.tag_model.empty() ? 16 + XS + 16 + SM : 0) +
                           (sv.retag_tags > 0 ? 1 + SM + 16 : 0)
                     : 0;
    // El registro muestra lo que entra (hasta 8); el bloque no salta mientras se llena.
    int fit = (int)std::floor((m.h - h1 - SECTION - h2_fixed - h3 + XS) / (16 + XS));
    int rows = std::clamp(fit, 1, 8);
    int n = std::min((int)sv.log.size(), rows);
    int space = std::max(std::min(4, rows), n);
    float h2 = h2_fixed + space * 16 + (space - 1) * XS;
    float y = m.y + std::max(0.0f, (m.h - (h1 + SECTION + h2 + h3)) / 2);

    float bl = std::round(baseline_for(ui.title_lg, y));
    draw_text(cv, ui.title_lg, x, bl, t("scan.title"), ink(th.text));
    y += 24 + LG;

    // folder: la carpeta de ajustes, apagada (se elige allá), y "✓ escaneado ⟳" (o "escaneando…"). La
    // primera vez, "elegí la carpeta en ajustes", que lleva a ajustes.
    float go_w = scan_go(x + w, y + 1);
    float lw = text(ui.mono_sm, x, y + 1, t("scan.folder"), th.text2);
    float room = w - lw - SM - (go_w > 0 ? go_w + MD : 0);
    if (sv.folder_path.empty()) {
      std::string pick = ellipsize(ui.mono_sm, t("scan.pick_in_settings"), room);
      bool hot = st.hover == Z_SETTINGS;
      float pw = text(ui.mono_sm, x + lw + SM, y + 1, pick, hot ? th.text : th.accent);
      hline((int)(x + lw + SM), (int)y + 18, (int)pw, hot ? th.text : th.accent);
      ui.add_zone(Rect{(int)(x + lw + SM), (int)y - 2, (int)std::ceil(pw), 22}, Z_SETTINGS);
    } else {
      text(ui.mono_md, x + lw + SM, y, ellipsize(ui.mono_md, sv.folder_path, room), th.text2, 0.6f);
    }
    hline((int)x, (int)y + 18 + SM, (int)w, th.line);
    y += kRow;

    // navidrome (si está configurado en ajustes): su URL, apagada (no se edita acá), y su "✓ escaneado ⟳".
    if (nd) {
      y += MD;
      go_w = nd_go(x + w, y + 1);
      lw = text(ui.mono_sm, x, y + 1, t("scan.navidrome"), th.text2);
      room = w - lw - SM - (go_w > 0 ? go_w + MD : 0);
      text(ui.mono_md, x + lw + SM, y, ellipsize(ui.mono_md, sv.nd_url, room), th.text2, 0.6f);
      hline((int)x, (int)y + 18 + SM, (int)w, th.line);
      y += kRow;
    }
    y += SECTION;

    // Título de sección con el porcentaje a la derecha, y la barra de 4.
    auto header = [&](const std::string& t, const std::string& pct) {
      float pw = pct.empty() ? 0 : text_width(ui.mono_sm, pct);
      text(ui.mono_sm_bold, x, y, ellipsize(ui.mono_sm_bold, t, w - pw - (pw > 0 ? MD : 0)), th.text);
      if (pw > 0) text(ui.mono_sm, x + w - pw, y, pct, th.accent);
      y += 16;
    };
    auto bar = [&](float p) {
      progress(x, y, w, 4, p);
      y += 4;
    };

    // 1. Los archivos (las carpetas y navidrome).
    header(sv.title.empty() ? t("scan.files") : sv.title, sv.percent);
    y += MD;
    bar(sv.progress);
    y += MD;
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.counters, w), sv.counters_error ? th.error : th.text2);
    y += 16 + MD + XS;
    float log_top = y;
    for (int i = (int)sv.log.size() - n; i < (int)sv.log.size(); ++i) {
      const ScanLine& l = sv.log[i];
      if (l.kind == ScanLine::Busy) {
        // Lo que está leyendo ahora: resaltado en amarillo (px-2 py-0.5, raya a la izquierda).
        Rect r{(int)x, (int)y - 2, (int)w, 20};
        cv.fill_round_rect(r, 0, 4, 4, 0, th.accent_bg);
        cv.fill_rect(Rect{r.x, r.y, 2, r.h}, th.accent);
        text(ui.mono_sm, x + SM, y, ellipsize(ui.mono_sm, l.text, w - 2 * SM), th.accent_fg);
      } else {
        text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, l.text, w), l.kind == ScanLine::Err ? th.error : th.text2);
      }
      y += 16 + XS;
    }
    if (!bands) return;

    // 2. La info de las bandas: "✓ etiquetado" (o el porcentaje), la barra, y abajo el modelo y "etiquetar".
    y = log_top + space * 16 + (space - 1) * XS + SECTION;
    hline((int)x, (int)y, (int)w, th.line);
    y += 1 + MD;
    if (sv.band_busy || sv.band_pending) {
      header(sv.band_title, sv.band_percent);
    } else {
      float done_w = action(ui.mono_sm, ui.icon_12, x + w, y, t("scan.tagged"), ICON_CHECK, 0, 0);
      text(ui.mono_sm_bold, x, y, ellipsize(ui.mono_sm_bold, sv.band_title, w - done_w - MD), th.text);
      y += 16;
    }
    y += MD;
    bar(sv.band_progress);
    y += MD;
    // Como en el mock: los contadores; abajo, a la izquierda, la pastilla del modelo (como la del chat) y el
    // botón amarillo (rounded-lg, px-3.5 py-1.5); y abajo, lo que gastó la última pasada con el LLM.
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.band_counters, w), sv.band_error ? th.error : th.text2);
    y += 16 + MD;
    bool busy = sv.band_busy || sv.scanning || sv.nd_scanning;
    const ModelPicker& mp = d.models;
    bool open = mp.open && mp.for_tag;
    std::string label = sv.tag_label.empty() ? "?" : sv.tag_label;
    float label_w = text_width(ui.mono_sm, label);
    float pill_w = std::ceil(10 + label_w + 6 + 13 + 10);
    Rect pill{(int)x, (int)y + 1, (int)pill_w, 28};
    bool hot = st.hover == Z_TAG_MODEL;
    Color lc = open || hot ? th.text : th.text2;
    cv.stroke_round_rect(pill, 8, open ? th.accent : th.line);
    float ly = pill.y + (28 - 16) / 2.0f;
    // Etiquetando (o escaneando): apagada como el botón, y no se toca.
    float po = busy ? 0.4f : 1.0f;
    text(ui.mono_sm, pill.x + 10.0f, ly, label, open ? th.accent : lc, po);
    icon(open ? ICON_EXPAND_LESS : ICON_EXPAND_MORE, ui.icon_12, pill.x + 10 + label_w + 6, ly + 2, open ? th.accent : lc, po);
    if (!busy) ui.add_zone(pill, Z_TAG_MODEL);
    std::string go = t("scan.tag");
    float bw = std::ceil(text_width(ui.body_sm_bold, go)) + 28;
    Rect btn{pill.right() + SM, (int)y, (int)bw, (int)kBtnH};
    cv.fill_round_rect(btn, 8, th.accent, busy ? 0.4f : st.hover == Z_TAG_GO ? 0.9f : 1.0f);
    text(ui.body_sm_bold, btn.x + 14.0f, y + (kBtnH - 18) / 2.0f, go, th.on_accent);
    if (!busy) ui.add_zone(btn, Z_TAG_GO);
    y += kBtnH + SM;
    // La banda que se está mirando, o por qué falló.
    if (!sv.band_current.empty()) {
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.band_current, w), sv.band_error ? th.error : th.text);
      y += 16 + SM;
    }
    // "nvidia · deepseek-flash · hace 5 minutos" y "⏱ 38 s en responder  ⚡ 94 tok/s  ◎ 142.810 → 18.450 tokens".
    if (!sv.tag_model.empty()) {  // etiquetando, en vivo
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.tag_model + " \xC2\xB7 " + time_ago(sv.tag_time, (int64_t)std::time(nullptr)), w),
           th.text2);
      y += 16 + XS;
      std::vector<std::pair<uint32_t, std::string>> stats;
      std::string took = answer_time(sv.tag_ms), rate = tok_rate(sv.tag_out, sv.tag_gen_ms);
      if (!took.empty()) stats.push_back({ICON_TIMER, took});
      if (!rate.empty()) stats.push_back({ICON_SPEED, rate});
      if (sv.tag_in || sv.tag_out) stats.push_back({ICON_TOLL, tok_count(sv.tag_in, sv.tag_out)});
      float sx = x;
      for (size_t s = 0; s < stats.size(); ++s) {
        icon(stats[s].first, ui.icon_12, sx, y + 2, th.text2);
        sx += 12 + XS;
        sx += text(ui.mono_sm, sx, y, stats[s].second, th.text2) + MD;
      }
      y += 16 + SM;
    }
    // Aparte, abajo de una raya: "⚠ re-etiquetar todo". El clic pregunta, como al borrar un chat,
    // "⚠ ¿borrar los 1.949 tags y empezar de cero? sí no"; sí borra lo que decidió el LLM y queda
    // esperando "etiquetar".
    if (!sv.band_busy && !busy && sv.retag_tags > 0) {
      hline((int)x, (int)y, (int)w, th.line);
      y += 1 + SM;
      icon(ICON_WARNING, ui.icon_12, x, y + 2, th.error);  // como el ícono de "en tu colección:"
      float tx = x + 12 + XS;
      if (!sv.retag_confirm) {
        bool hot_r = st.hover == Z_TAG_AGAIN;
        float lw = text(ui.mono_sm, tx, y, t("scan.retag_all"), hot_r ? th.text : th.text2);
        ui.add_zone(Rect{(int)x - 2, (int)y - 2, (int)(tx + lw - x) + 4, 20}, Z_TAG_AGAIN);
      } else {
        std::string q = t("scan.retag_question", {{"count", num((int64_t)sv.retag_tags)}});
        tx += text(ui.mono_sm, tx, y, q, th.text) + MD;
        // "no / sí", igual que en ajustes (Z_TAG_AGAIN_NO y, a continuación, Z_TAG_AGAIN_YES).
        Gui::modes(ui.mono_sm, tx, std::round(baseline_for(ui.mono_sm, y)), {t("common.no"), t("common.yes")}, -1, false, Z_TAG_AGAIN_NO);
      }
    }
    // El menú abre hacia la izquierda de su borde derecho: con la pastilla a la izquierda, que empiece en x.
    if (open) model_menu(std::max((float)pill.right(), x + 288), (float)pill.y, (float)(d.title_h + MD));
  }

  // "✓ escaneado ⟳" alineado a la derecha en (right, top). Devuelve el ancho (0 si no hay nada).
  float scan_go(float right, float top) {
    const ScanView& sv = d.scan;
    if (sv.folder_path.empty()) return 0;
    if (sv.scanning) return action(ui.mono_sm, ui.icon_12, right, top, t("scan.scanning"), 0, 0, 0, &th.text2);
    if (sv.nd_scanning) return action(ui.mono_sm, ui.icon_12, right, top, t(sv.indexed ? "scan.scanned" : "scan.scan"),
                                      sv.indexed ? ICON_CHECK : 0, 0, 0, &th.text2);
    return action(ui.mono_sm, ui.icon_12, right, top, t(sv.indexed ? "scan.scanned" : "scan.scan"), sv.indexed ? ICON_CHECK : 0,
                  ICON_REFRESH, Z_SCAN_GO);
  }

  // Lo mismo para navidrome (nada si no está configurado).
  float nd_go(float right, float top) {
    const ScanView& sv = d.scan;
    if (sv.nd_url.empty()) return 0;
    if (sv.nd_scanning) return action(ui.mono_sm, ui.icon_12, right, top, t("scan.scanning"), 0, 0, 0, &th.text2);
    if (sv.scanning) return action(ui.mono_sm, ui.icon_12, right, top, t(sv.nd_indexed ? "scan.scanned" : "scan.scan"),
                                   sv.nd_indexed ? ICON_CHECK : 0, 0, 0, &th.text2);
    return action(ui.mono_sm, ui.icon_12, right, top, t(sv.nd_indexed ? "scan.scanned" : "scan.scan"),
                  sv.nd_indexed ? ICON_CHECK : 0, ICON_REFRESH, Z_ND_SCAN);
  }

  void settings() {
    Rect m = main_box();
    float x = m.x, w = m.w;
    // Bloque de un proveedor de internet: título, key, (XS + pt-1) lista (XS + pt-1) y "+":
    // 16+4+16 + 8 + lista + 8 + 16.
    auto prov_h = [](size_t models) {
      int n = (int)models;
      return 16 + XS + 16 + 2 * XS + (n ? n * 16.0f + (n - 1) * XS : 0) + 2 * XS + 16;
    };
    float llm_h = 16 + MD + (16 + XS + 16) + MD + prov_h(d.nvidia_models.size()) + MD + prov_h(d.deepseek_models.size()) +
                  MD + prov_h(d.google_models.size()) + MD + prov_h(d.openai_models.size()) + MD +
                  prov_h(d.openrouter_models.size()) + MD + 16;  // + "reusar conexión TLS"
    float total = 24 + SECTION + (16 + MD + 16 + LG) + 1 + LG + llm_h + LG + 1 + LG + (16 + MD + 16 + MD + 16) + LG + 1 +
                  LG + 16 + LG + 1 + LG + 16;
    total += MD + 16;                     // el avance del tema, abajo de la ruta del reproductor
    total += MD + 16;                     // "arrancar minimizado", abajo de "arrancar al prender la compu"
    total += LG + 1 + LG + 16 + MD + 16;  // el widget: no / al fondo / arriba de todo, y horizontal / vertical
    total += LG + 1 + LG + 16 + MD + (16 + SM + 16 + SM + 16 + MD) + (d.voice.empty() ? 0 : d.voice.size() * (16.0f + XS) - XS);
    // En 800x600 no entra: se mueve con la rueda (la zona de la vista va primero, abajo de todo).
    Rect view{main_left(), d.title_h, cv.width() - main_left(), cv.height() - d.title_h};
    // Lo que midió el cuadro anterior manda: la cuenta de arriba se queda corta si se agrega algo y no se suma.
    if (d.settings_h > 0) total = d.settings_h;
    float max_scroll = std::max(0.0f, total - m.h);
    d.settings_scroll = std::clamp(d.settings_scroll, 0.0f, max_scroll);
    float y = m.y + std::max(0.0f, (m.h - total) / 2) - d.settings_scroll;
    const float y_top = y + d.settings_scroll;
    ui.add_zone(view, Z_SETTINGS_VIEW);
    size_t first_zone = ui.zones_.size();
    d.settings_stops[0] = ui.zones_.stop_count();
    cv.push_clip(view);

    text(ui.title_lg, x, y, t("settings.title"), th.text);
    if (!d.version.empty()) {
      float vw = text_width(ui.mono_sm, d.version);
      text(ui.mono_sm, x + w - vw, y + 6, d.version, th.text2);
    }
    y += 24 + SECTION;

    // Título de sección a la izquierda, modos a la derecha y, en el medio, el aviso en color Error.
    auto header = [&](const std::string& label, std::vector<std::string> opts, int active, int group, int sect) {
      float bl = std::round(baseline_for(ui.mono_sm, y));
      float label_w = draw_text(cv, ui.mono_sm, x, bl, label, ink(th.text2));
      // Sin grupo: un texto fijo a la derecha (el reproductor del sistema), no un modo para elegir.
      float modes_w = 0;
      if (!opts.empty() && group < 0) {
        modes_w = text_width(ui.mono_sm, opts[0]);
        draw_text(cv, ui.mono_sm, x + w - modes_w, bl, opts[0], ink(th.text));
      } else if (!opts.empty()) {
        modes_w = modes(x + w, bl, opts, active, true, group);
      }
      // In order: the roots question, the section's error, "saved".
      std::string msg;
      Color col = th.error;
      if (sect < 0) {
      } else if (sect == SS_ROOTS && !d.roots_confirm.empty()) {
        msg = d.roots_confirm;
      } else if (!d.settings_err[sect].empty()) {
        msg = d.settings_err[sect];
      } else if (sect == d.settings_saved) {
        msg = t("settings.saved");
        col = th.accent;
      }
      if (!msg.empty()) {
        float mx = x + label_w + MD, mw = x + w - modes_w - (modes_w > 0 ? MD : 0) - mx;
        if (mw > 0) draw_text(cv, ui.mono_sm, mx, bl, ellipsize(ui.mono_sm, msg, mw), ink(col));
      }
      y += 16;
    };
    // "etiqueta: campo" en una línea.
    auto row = [&](float rx, const std::string& label, int zone) {
      float lw = text(ui.mono_sm, rx, y, label, th.text2);
      field(zone, rx + lw + SM, y, x + w - (rx + lw + SM));
      y += 16;
    };
    auto divider = [&] {
      y += LG;
      hline((int)x, (int)y, (int)w, th.line);
      y += 1 + LG;
    };

    // 0. El serial: en qué anda la prueba (o el número, si ya compró) y el campo para pegarlo.
    header(t("settings.serial"), {d.serial_status}, 0, -1, SS_SERIAL);
    if (d.ff_until.empty()) {  // friends & family: sin serial, solo la fecha en que vence
      y += MD;
      serial_row(x, y, w);
      y += 16;
    }
    divider();

    // 1. Reproductor.
    // El del sistema: winamp en Windows, audacious en Linux (no se elige).
    header(t("settings.player"), {d.player == 1 ? "audacious" : "winamp"}, 0, -1, SS_PLAYER);
    y += MD;
    row(x, t("settings.path"), Z_FIELD_PLAYER);
    y += MD;
    // El avance del tema que suena, en la columna.
    header(t("settings.wave"), {t("settings.wave_off"), t("settings.wave_on")}, d.wave, MG_WAVE, -1);
    divider();

    // 2. Cerebro: Ollama y los de internet (NVIDIA, DeepSeek, Google, OpenAI, OpenRouter), cada uno con una raya a la izquierda (border-l + pl-gutter-md).
    header(t("settings.llm"), {}, 0, -1, SS_LLM);
    y += MD;
    float bx = x + 1 + MD;
    float top = y;
    text(ui.mono_sm, bx, y, "ollama", th.text);
    ollama_status(x + w, y);
    y += 16 + XS;
    row(bx, t("settings.url"), Z_FIELD_OLLAMA);
    vline((int)x, (int)top, (int)(y - top), th.line);
    y += MD;

    // Un proveedor de internet: su clave y la lista de modelos (cada uno con su ×), y "+" para agregar.
    auto provider = [&](const char* name, int key_zone, const std::vector<std::string>& models, int del_zone,
                        int add_zone) {
      int n = (int)models.size();
      float ptop = y;
      text(ui.mono_sm, bx, y, name, th.text);
      y += 16 + XS;
      row(bx, t("settings.key"), key_zone);
      y += 2 * XS;
      for (int i = 0; i < n; ++i) {
        text(ui.mono_sm, bx, y, ellipsize(ui.mono_sm, models[i], x + w - bx - 12 - MD), th.text);
        bool hot = st.hover == del_zone + i;
        icon(ICON_CLOSE, ui.icon_12, x + w - 12, y + 2, hot ? th.text : th.text2);
        button_zone(Rect{(int)(x + w) - 16, (int)y - 2, 20, 20}, del_zone + i);
        y += 16 + (i + 1 < n ? XS : 0);
      }
      y += 2 * XS;
      row(bx, "+", add_zone);
      vline((int)x, (int)ptop, (int)(y - ptop), th.line);
    };
    provider("nvidia", Z_FIELD_NVKEY, d.nvidia_models, Z_NV_DEL, Z_FIELD_NVADD);
    y += MD;
    provider("deepseek", Z_FIELD_DSKEY, d.deepseek_models, Z_DS_DEL, Z_FIELD_DSADD);
    y += MD;
    provider("google", Z_FIELD_GOKEY, d.google_models, Z_GO_DEL, Z_FIELD_GOADD);
    y += MD;
    provider("openai", Z_FIELD_OAKEY, d.openai_models, Z_OA_DEL, Z_FIELD_OAADD);
    y += MD;
    provider("openrouter", Z_FIELD_ORKEY, d.openrouter_models, Z_OR_DEL, Z_FIELD_ORADD);
    y += MD;
    // Reusar la conexión TLS al LLM entre pedidos (más rápido; se puede apagar si da problemas).
    header(t("settings.keep_alive"), {t("settings.mic_send_no"), t("settings.mic_send_yes")}, d.keep_alive, MG_KEEP_ALIVE, -1);
    divider();

    // 3. Música: la carpeta local y, además, un servidor Navidrome (sus discos entran al mismo índice),
    // cada uno con su raya a la izquierda, como los proveedores.
    header(t("settings.music"), {}, 0, -1, SS_ROOTS);
    y += MD;
    {
      float ltop = y;
      text(ui.mono_sm, bx, y, t("settings.local"), th.text);
      y += 16 + XS;
      row(bx, t("settings.path"), Z_FIELD_ROOTS);
      vline((int)x, (int)ltop, (int)(y - ltop), th.line);
    }
    y += MD;
    {
      float ntop = y;
      text(ui.mono_sm, bx, y, "navidrome", th.text);
      // Configurado: la × a la derecha, como la de un modelo (desconecta: pregunta antes, arriba).
      float right = x + w;
      if (!d.navidrome_status.empty() || !d.navidrome_url.text().empty()) {
        bool hot = st.hover == Z_ND_OFF;
        icon(ICON_CLOSE, ui.icon_12, x + w - 12, y + 2, hot ? th.text : th.text2);
        button_zone(Rect{(int)(x + w) - 16, (int)y - 2, 20, 20}, Z_ND_OFF);
        right -= 12 + MD;
      }
      // "✓ conectado ⟳" como el de ollama; clic = volver a probar.
      if (!d.navidrome_status.empty()) {
        float room = right - bx - text_width(ui.mono_sm, "navidrome") - MD - 2 * (12 + XS);
        std::string s = ellipsize(ui.mono_sm, d.navidrome_status, room);
        if (d.navidrome == Probe::Checking)
          action(ui.mono_sm, ui.icon_12, right, y, s, 0, 0, 0, &th.text2);
        else if (d.navidrome == Probe::Error)
          action(ui.mono_sm, ui.icon_12, right, y, s, 0, ICON_REFRESH, Z_ND_CHECK, &th.error);
        else
          action(ui.mono_sm, ui.icon_12, right, y, s, d.navidrome == Probe::Ok ? ICON_CHECK : 0, ICON_REFRESH, Z_ND_CHECK);
      }
      y += 16 + XS;
      row(bx, t("settings.url"), Z_FIELD_NDURL);
      y += 2 * XS;
      row(bx, t("settings.key"), Z_FIELD_NDKEY);
      vline((int)x, (int)ntop, (int)(y - ntop), th.line);
    }
    divider();

    // 4. Arrancar con el sistema (registro de Windows / autostart de Linux).
    header(t("settings.autostart"), {t("settings.mic_send_no"), t("settings.mic_send_yes")}, d.autostart, MG_AUTOSTART, SS_AUTOSTART);
    y += MD;
    // Abrir la ventana minimizada (en la barra de tareas).
    header(t("settings.start_minimized"), {t("settings.mic_send_no"), t("settings.mic_send_yes")}, d.start_minimized,
           MG_START_MIN, -1);
    divider();

    // 4b. El widget del escritorio: no, al fondo (detrás de las ventanas) o arriba de todo.
    header(t("settings.widget"), {t("settings.widget_off"), t("settings.widget_desktop"), t("settings.widget_top")}, d.widget,
           MG_WIDGET, SS_WIDGET);
    y += MD;
    {
      float bl = std::round(baseline_for(ui.mono_sm, y));
      draw_text(cv, ui.mono_sm, x, bl, t("settings.widget_orient"), ink(th.text2));
      modes(x + w, bl, {t("settings.widget_horizontal"), t("settings.widget_vertical")}, d.widget_vertical, true,
            MG_WIDGET_ORIENT);
      y += 16;
    }
    divider();

    // 4c. Solo en Windows (en Linux no hay overlay).
#ifdef _WIN32
    // 4c. La letra del tema en el escritorio: dónde va, el tamaño de la letra y de la caja, y cómo queda.
    header(t("settings.lyrics"), {t("settings.lyrics_off"), t("settings.lyrics_on")}, d.lyrics, MG_LYRICS, SS_LYRICS);
    y += MD;
    {
      float bl = std::round(baseline_for(ui.mono_sm, y));
      draw_text(cv, ui.mono_sm, x, bl, t("settings.lyrics_pos"), ink(th.text2));
      modes(x + w, bl,
            {t("settings.lyrics_left"), t("settings.lyrics_top"), t("settings.lyrics_right"), t("settings.lyrics_bottom")},
            d.lyrics_pos, true, MG_LYRICS_POS);
      y += 16;
    }
    y += SM;
    {
      const float fw = 56;
      float rx = x;
      const std::pair<std::string, int> nums[] = {{t("settings.lyrics_size"), Z_FIELD_LY_SIZE},
                                                  {t("settings.lyrics_width"), Z_FIELD_LY_W},
                                                  {t("settings.lyrics_height"), Z_FIELD_LY_H}};
      for (const auto& [label, zone] : nums) {
        rx += text(ui.mono_sm, rx, y, label, th.text2) + SM;
        field(zone, rx, y, fw);
        rx += fw + LG;
      }
      action(ui.mono_sm, ui.icon_12, x + w, y, t(d.lyrics_preview ? "settings.lyrics_preview_off" : "settings.lyrics_preview"), 0, 0,
             Z_LYRICS_PREVIEW);
      y += 16;
    }
    y += MD;
    {
      // La pantalla en chico, con la caja donde va y la letra al tamaño que va a tener.
      const Rect& sc = d.screen;
      float pw = std::min(w, 420.0f);
      float k = pw / std::max(1, sc.w);
      Rect pr{(int)x, (int)y, (int)pw, std::max(1, (int)std::round(sc.h * k))};
      cv.fill_round_rect(pr, 6, th.raised);
      cv.stroke_round_rect(pr, 6, th.line);
      Rect lr = lyrics_rect(sc, d.lyrics_pos, d.lyrics_w, d.lyrics_h);
      Rect br{pr.x + (int)std::round((lr.x - sc.x) * k), pr.y + (int)std::round((lr.y - sc.y) * k),
              std::max(1, (int)std::round(lr.w * k)), std::max(1, (int)std::round(lr.h * k))};
      lyrics_box(br, k);
      y += pr.h + SM;
      if (!d.lyrics_status.empty()) {
        text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, d.lyrics_status, w), th.text2);
        y += 16;
      }
    }
    divider();
#endif

    // 5. Idioma: los de la carpeta lang/, cada uno con su nombre.
    std::vector<std::string> langs;
    for (const Language& l : i18n_languages()) langs.push_back(l.name);
    header(t("settings.language"), langs, d.language, MG_LANG, SS_LANG);
    divider();

    // 6. Voz a texto (el micrófono del chat): los modelos de whisper, para bajar y elegir cuál se usa.
    // Sin micrófono: solo el título, con "no hay micrófono" (va en settings_err); nada para elegir.
    if (!d.mic_ok) {
      header(t("settings.voice"), {}, 0, -1, SS_VOICE);
    } else {
      std::vector<std::string> vlangs{t("settings.voice_auto")};
      for (const Language& l : i18n_languages()) vlangs.push_back(l.name);
      header(t("settings.voice"), vlangs, d.voice_lang, MG_VOICE_LANG, SS_VOICE);
      y += MD;
      // El botón del mouse para hablar (mantener apretado, desde cualquier programa) y si se manda solo.
      auto option = [&](const std::string& label, const std::vector<std::string>& opts, int active, int group, uint32_t off = 0) {
        float bl = std::round(baseline_for(ui.mono_sm, y));
        draw_text(cv, ui.mono_sm, x, bl, label, ink(th.text2));
        modes(x + w, bl, opts, active, true, group, off);
        y += 16;
      };
      // Google, grisado si no hay api key de google (y abajo, qué falta). Sin whisper (Windows de 32 bits)
      // no hay nada que elegir: va por Google y solo queda el aviso si falta la clave.
      if (d.voice_local_ok)
        option(t("settings.voice_engine"), {t("settings.voice_local"), t("settings.voice_google")}, d.voice_engine,
               MG_VOICE_ENGINE, d.voice_google_ok ? 0 : 2);
      if (!d.voice_google_ok) {
        if (d.voice_local_ok) y += XS;
        std::string s = t("settings.voice_google_key");
        text(ui.mono_sm, x + w - text_width(ui.mono_sm, s), y, s, th.text2);
        y += 16;
      }
      if (d.voice_local_ok || !d.voice_google_ok) y += SM;  // si no quedó nada arriba, no hace falta el espacio
      option(t("settings.mic_hold"), {t("settings.mic_hold_click"), t("settings.mic_hold_hold")}, d.mic_hold, MG_MIC_HOLD);
      y += SM;
      option(t("settings.mic_button"),
             {t("settings.mic_none"), t("settings.mic_back"), t("settings.mic_forward"), t("settings.mic_middle")},
             d.mic_button, MG_MIC_BUTTON);
      y += SM;
      option(t("settings.mic_send"), {t("settings.mic_send_no"), t("settings.mic_send_yes")}, d.mic_send, MG_MIC_SEND);
      y += MD;
      for (size_t i = 0; i < d.voice.size(); ++i) {
        const AppData::VoiceRow& v = d.voice[i];
        int za = Z_VOICE + VOICE_ACTIONS * (int)i;
        // A la derecha, lo que se puede hacer: bajar / cancelar, usar / en uso, borrar.
        float right = x + w;
        auto put = [&](const std::string& s, int z, Color c) {
          float lw = text_width(ui.mono_sm, s);
          right -= lw;
          bool hot = z && st.hover == z;
          text(ui.mono_sm, right, y, s, hot ? th.text : c);
          if (z) button_zone(Rect{(int)right - 2, (int)y - 2, (int)lw + 4, 20}, z);
          right -= MD;
        };
        if (v.downloading) {
          put(t("settings.voice_cancel"), za + VOICE_CANCEL, th.text2);
          put(v.status, 0, th.accent);
        } else if (!v.ready) {
          put(t("settings.voice_get"), za + VOICE_GET, th.accent);
        } else {
          put(t("settings.voice_delete"), za + VOICE_DEL, th.text2);
          if (v.selected) put(t("settings.voice_in_use"), 0, th.accent);
          else put(t("settings.voice_use"), za + VOICE_USE, th.accent);
        }
        // A la izquierda: nombre (recomendado) · peso · para qué sirve.
        float nx = x + text(ui.mono_sm, x, y, v.name, v.selected ? th.accent : v.ready ? th.text : th.text2);
        if (v.recommended) nx += text(ui.mono_sm, nx, y, " " + t("settings.voice_recommended"), th.accent);
        std::string rest = " · " + v.size + " · " + v.desc;
        float room = right - nx;
        if (room > 0) text(ui.mono_sm, nx, y, ellipsize(ui.mono_sm, rest, room), th.text2);
        y += 16 + (i + 1 < d.voice.size() ? XS : 0);
      }
    }

    cv.pop_clip();
    d.settings_h = y + d.settings_scroll - y_top;
    d.settings_stops[1] = ui.zones_.stop_count();
    // Las zonas que quedaron fuera de la vista (con scroll) no se pueden clickear.
    ui.zones_.clip(first_zone, view);
    scrollbar(Rect{m.x + m.w + 14, m.y, 3, m.h}, total, m.h, d.settings_scroll);
  }

  // La letra del escritorio en `box`: el fondo oscuro, la línea que se canta en amarillo al medio, las de
  // antes arriba y las que siguen abajo, cada vez más apagadas. Todo por `scale` (la vista previa).
  void lyrics_box(const Rect& box, float scale) {
    cv.fill_round_rect(box, 16 * scale, th.bg, 0.78f);
    std::vector<std::string> sample;
    const std::vector<std::string>* lines = &d.lyric_lines;
    int now = d.lyric_now;
    // El preview (el botón de ajustes) va siempre con el texto de prueba, suene algo o no.
    if (lines->empty() || d.lyrics_preview) {
      sample = split(t("settings.lyrics_sample"), '\n');
      lines = &sample;
      now = 1;
    }
    float pad = 20 * scale;
    float maxw = box.w - 2 * pad;
    // Más de 8000 px por letra no entra en ninguna pantalla (y el dibujo de cada letra ocuparía gigas).
    float size = std::clamp(d.lyrics_size * scale, 1.0f, 8000.0f);
    TextStyle st{&ui.sans_800, size, std::round(size * 1.3f)};
    if (maxw < 4 || box.h < 4) return;  // una letra más grande que la caja queda cortada, pero se ve
    cv.push_clip(Rect{box.x, box.y, box.w, box.h});
    int anchor = std::clamp(now, 0, (int)lines->size() - 1);
    auto lay = [&](int i) {
      return layout_paragraph({Span{st, ink(th.text), (*lines)[i]}}, st, maxw);
    };
    auto draw = [&](int i, const ParagraphLayout& l, float top) {
      int dist = std::abs(i - anchor);
      bool cur = i == now;
      Color c = cur ? th.accent : th.text;
      float op = cur ? 1.0f : dist <= 1 ? 0.6f : 0.35f;
      for (size_t r = 0; r < l.lines.size(); ++r) {
        const ParagraphLayout::Line& ln = l.lines[r];
        float lx = box.x + (box.w - ln.width) / 2;
        float bl = std::round(baseline_for(st, top + r * l.line_height, l.line_height));
        for (const ParagraphLayout::Piece& p : ln.pieces) draw_text(cv, st, lx + p.x, bl, p.text, ink(c, op));
      }
    };
    float gap = std::round(size * 0.25f);
    // Una línea vacía (una pausa) ocupa medio renglón.
    auto height = [&](const ParagraphLayout& l) { return l.lines.empty() ? st.line_height / 2 : l.height(); };
    ParagraphLayout al = lay(anchor);
    float atop = box.y + (box.h - height(al)) / 2;
    draw(anchor, al, atop);
    float top = atop;
    for (int i = anchor - 1; i >= 0 && top > box.y; --i) {
      ParagraphLayout l = lay(i);
      top -= height(l) + gap;
      draw(i, l, top);
    }
    float bottom = atop + height(al) + gap;
    for (int i = anchor + 1; i < (int)lines->size() && bottom < box.bottom(); ++i) {
      ParagraphLayout l = lay(i);
      draw(i, l, bottom);
      bottom += height(l) + gap;
    }
    cv.pop_clip();
  }

  // "✓ conectado ⟳" alineado a la derecha en (right, top). Clic = probar de nuevo.
  void ollama_status(float right, float top) {
    if (d.ollama == Probe::None) return;
    if (d.ollama == Probe::Checking) {
      action(ui.mono_sm, ui.icon_12, right, top, t("settings.checking"), 0, 0, 0, &th.text2);
      return;
    }
    bool ok = d.ollama == Probe::Ok;
    action(ui.mono_sm, ui.icon_12, right, top, t(ok ? "settings.connected" : "settings.no_answer"), ok ? ICON_CHECK : 0, ICON_REFRESH,
           Z_OLLAMA_CHECK, ok ? nullptr : &th.error);
  }
};

}  // namespace

void Ui::draw_marquee(Canvas& cv, const UiState& s, AppData& data) {
  if (marquee_.w <= 0) return;
  Painter p{{cv, theme(s), zones_, s.hover}, *this, s, data};
  // Lo de atrás, tal cual el fondo (la tarjeta de la columna, con su grano).
  Rect m = marquee_;
  if (back_.width() == cv.width() && back_.height() == cv.height()) {
    for (int y = std::max(0, m.y); y < std::min(cv.height(), m.bottom()); ++y)
      std::copy_n(back_.pixels() + (size_t)y * cv.width() + std::max(0, m.x), std::max(0, std::min(cv.width(), m.right()) - std::max(0, m.x)),
                  cv.pixels() + (size_t)y * cv.width() + std::max(0, m.x));
  } else {
    cv.fill_rect(m, theme(s).sidebar);
  }
  p.now_title(marquee_);
}

void Ui::add_anim(const Rect& r) {
  if (r.w <= 0 || r.h <= 0) return;
  if (anim_.w <= 0 || anim_.h <= 0) {
    anim_ = r;
    return;
  }
  int x0 = std::min(anim_.x, r.x), y0 = std::min(anim_.y, r.y);
  int x1 = std::max(anim_.right(), r.right()), y1 = std::max(anim_.bottom(), r.bottom());
  anim_ = Rect{x0, y0, x1 - x0, y1 - y0};
}

// The cached background into cv, only inside its clip (a clipped repaint must not touch the rest).
static void copy_back(Canvas& cv, const Canvas& back) {
  const Rect c = cv.clip();
  const int W = cv.width();
  for (int y = std::max(0, c.y); y < std::min(cv.height(), c.bottom()); ++y) {
    const int x0 = std::max(0, c.x), x1 = std::min(W, c.right());
    if (x1 > x0) std::copy_n(back.pixels() + (size_t)y * W + x0, x1 - x0, cv.pixels() + (size_t)y * W + x0);
  }
}

void Ui::backdrop(Canvas& cv, const Theme& th, const Rect& col, int split, int foot) {
  const int W = cv.width(), H = cv.height();
  if (back_.width() != W || back_.height() != H || col.x != back_col_.x || col.y != back_col_.y || col.w != back_col_.w ||
      col.h != back_col_.h || split != back_split_ || foot != back_foot_) {
    back_col_ = col;
    back_split_ = split;
    back_foot_ = foot;
    // El grano: un mosaico fijo de -1, 0 y 1, que además disimula los escalones del degradado.
    constexpr int T = 128;
    static int8_t grain[T * T];
    static bool ready = false;
    if (!ready) {
      uint32_t r = 2463534242u;
      for (int8_t& g : grain) {
        r ^= r << 13, r ^= r >> 17, r ^= r << 5;
        g = (int8_t)((int)(r >> 8) % 3 - 1);
      }
      ready = true;
    }
    auto put = [](int v) { return (uint32_t)std::clamp(v, 0, 255); };
    auto ramp = [](float t, float t0, float v0, float t1, float v1) { return v0 + (v1 - v0) * (t - t0) / (t1 - t0); };
    back_.resize(W, H);
    back_.clear(th.bg);
    // Abajo (mockups, chat-border-shading): primero oscurece, hasta el 38 % del alto, y encima un amarillo
    // muy suave hasta el 34 %.
    for (int y = std::max(0, H - (int)(H * 0.38f)); y < H; ++y) {
      float t = (float)(H - 1 - y) / H;
      float dark = t < 0.18f ? ramp(t, 0, 0.42f, 0.18f, 0.18f) : std::max(0.0f, ramp(t, 0.18f, 0.18f, 0.38f, 0));
      float k = std::min(1.0f, t / 0.14f);
      float warm = t < 0.14f ? ramp(t, 0, 0.045f, 0.14f, 0.035f) : std::max(0.0f, ramp(t, 0.14f, 0.035f, 0.34f, 0));
      float mask = t < 0.18f ? ramp(t, 0, 1, 0.18f, 0.6f) : std::max(0.0f, ramp(t, 0.18f, 0.6f, 0.38f, 0));
      const float bg[3] = {(float)color_r(th.bg), (float)color_g(th.bg), (float)color_b(th.bg)};
      const float black[3] = {5, 3, 2}, w0[3] = {255, 230, 0}, w1[3] = {210, 150, 50};
      float c[3];
      for (int i = 0; i < 3; ++i) {
        c[i] = bg[i] + (black[i] - bg[i]) * dark;
        c[i] += (w0[i] + (w1[i] - w0[i]) * k - c[i]) * warm;
      }
      uint32_t* row = back_.pixels() + (size_t)y * W;
      const int8_t* g = grain + (y % T) * T;
      for (int x = 0; x < W; ++x) {
        float n = g[x % T] * mask + g[(x + 61) % T] * 0.33f;
        row[x] = put((int)std::lround(c[0] + n)) << 16 | put((int)std::lround(c[1] + n)) << 8 | put((int)std::lround(c[2] + n));
      }
    }
    // La columna (rounded-2xl, borde suave), con su grano.
    if (col.w <= 0) {
      copy_back(cv, back_);
      return;
    }
    // split > 0: tres tarjetas, la de arriba (lo que suena) de ese alto, la de abajo (escanear y ajustes) de
    // `foot`, y la de las pestañas en el medio, a col_gap(H).
    std::vector<Rect> cards;
    if (split > 0) {
      cards.push_back(Rect{col.x, col.y, col.w, split});
      cards.push_back(Rect{col.x, col.y + split + col_gap(H), col.w, col.h - split - foot - 2 * col_gap(H)});
      cards.push_back(Rect{col.x, col.bottom() - foot, col.w, foot});
    } else {
      cards.push_back(col);
    }
    for (const Rect& r : cards) {
      back_.fill_round_rect(r, 16, th.sidebar);
      for (int y = r.y + 8; y < r.bottom() - 8; ++y) {
        uint32_t* row = back_.pixels() + (size_t)y * W;
        const int8_t* g = grain + (y % T) * T;
        for (int x = r.x + 8; x < r.right() - 8 && x < W; ++x) {
          int n = g[x % T];
          row[x] = put((int)color_r(th.sidebar) + n) << 16 | put((int)color_g(th.sidebar) + n) << 8 | put((int)color_b(th.sidebar) + n);
        }
      }
      back_.stroke_round_rect(r, 16, th.line, 1.0f, 0.5f);
    }
  }
  copy_back(cv, back_);
}

void Ui::draw_widget(Canvas& cv, int hover, AppData& data) {
  std::swap(zones_, widget_zones_);
  zones_.clear();
  UiState s;
  s.hover = hover;
  Painter p{{cv, theme(s), zones_, hover}, *this, s, data};
  if (cv.height() > cv.width()) p.widget_v();
  else p.widget();
  std::swap(zones_, widget_zones_);
}

void Ui::draw(Canvas& cv, const UiState& s, AppData& data) {
  zones_.clear();
  const Theme& th = theme(s);
  marquee_ = Rect{};
  anim_ = Rect{};
  Painter p{{cv, th, zones_, s.hover, s.focus}, *this, s, data};
  const bool alone = s.screen == Screen::License || s.screen == Screen::Restore;  // sin la columna ni nada más
  backdrop(cv, th, alone ? Rect{} : p.column(), alone ? 0 : p.now_split(), alone ? 0 : p.nav_foot());
  p.watermark(alone ? 0 : p.main_left());
  if (alone) {
    if (s.screen == Screen::Restore) p.restore();
    else p.license();
    p.window_buttons();
    return;
  }
  p.sidebar();
  switch (s.screen) {
    case Screen::Chat: p.chat(); break;
    case Screen::Scan: p.scan(); break;
    case Screen::Settings: p.settings(); break;
    case Screen::License: case Screen::Restore: break;
  }
  if (data.band.open) p.band_panel();
  else if (data.album.open) p.album_panel();
  p.window_buttons();
}

void Ui::draw_lyrics(Canvas& cv, const Rect& box, AppData& data, float scale) {
  Zones none;
  UiState s;
  Painter p{{cv, theme(s), none, 0}, *this, s, data};
  p.lyrics_box(box, scale);
}
