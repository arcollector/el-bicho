// Las tres pantallas del mock. Medidas sacadas de las clases de Tailwind de los mocks:
// ver plan.md, sección 1. Los textos y campos salen de AppData.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ui/ui.h"

namespace {

// Glifos de Material Symbols (assets/gen/icons.ttf).
constexpr uint32_t ICON_ALBUM = 0xE019, ICON_CLOSE = 0xE5CD, ICON_SQUARE = 0xE3C6, ICON_PAUSE = 0xE034,
                   ICON_PLAY = 0xE037, ICON_REMOVE = 0xE15B;

// Espaciados del mock (gutter-xs ... section).
constexpr int XS = 4, SM = 8, MD = 16, LG = 24, XL = 32, SECTION = 48;
constexpr int kSidebarW = 224, kMainMax = 672, kBarH = 49;

struct Painter {
  Canvas& cv;
  Ui& ui;
  const Theme& th;
  const UiState& st;
  AppData& d;

  Ink ink(Color c, float op = 1.0f) const { return Ink{c, op, th.text_lut}; }

  // Texto en una caja de línea que empieza en `top`. Devuelve el ancho.
  float text(const TextStyle& s, float x, float top, std::string_view t, Color c, float op = 1.0f) {
    return draw_text(cv, s, x, std::round(baseline_for(s, top)), t, ink(c, op));
  }

  void hline(int x, int y, int w, Color c) { cv.fill_rect(Rect{x, y, w, 1}, c); }
  void vline(int x, int y, int h, Color c) { cv.fill_rect(Rect{x, y, 1, h}, c); }

  // Ícono de Material Symbols centrado en una caja. Los íconos son simétricos dentro de su em,
  // así que centrar el dibujo da el mismo resultado que la caja de 1em del mock.
  void icon_centered(uint32_t cp, const TextStyle& s, const Rect& box, Color c, float op = 1.0f) {
    const Glyph& g = s.font->glyph(cp, s.size, 0);
    if (g.bmp.empty()) return;
    int gx = box.x + (box.w - g.w + 1) / 2, gy = box.y + (box.h - g.h + 1) / 2;
    cv.blend_mask(gx, gy, g.bmp.data(), g.w, g.h, g.w, c, op);
  }

  // Ícono en una caja de 1em x 1em con esquina arriba a la izquierda en (x, y).
  void icon(uint32_t cp, const TextStyle& s, float x, float y, Color c, float op = 1.0f) {
    int e = (int)std::round(s.size);
    icon_centered(cp, s, Rect{(int)std::round(x), (int)std::round(y), e, e}, c, op);
  }

  float modes(float x, float baseline, const std::vector<std::string>& items, int active, bool align_right,
              int group) {
    return ui.draw_modes(cv, th, x, baseline, items, active, align_right, st.hover, Z_MODES + 10 * group);
  }

  // Campo editable en (x, top) de ancho w. Agrega su zona.
  void field(int zone, float x, float top, float w) {
    TextEdit* f = d.field(zone);
    f->set_width(w);
    f->draw(cv, x, top, th, st.focus == zone, st.caret_on);
    ui.add_zone(Rect{(int)x, (int)top, (int)std::ceil(w), (int)std::ceil(f->height())}, zone);
  }

  // --- Marco -------------------------------------------------------------------

  void titlebar() {
    int W = cv.width();
    int h = Ui::kTitlebarH - 1;  // h-9 con border-b adentro
    cv.fill_rect(Rect{0, 0, W, h}, th.sidebar);
    hline(0, h, W, th.line);
    cv.draw_image(ui.logo20, MD, (h - 20) / 2 + 1, 4);
    text(ui.mono_sm, MD + 20 + SM, (h - 16) / 2.0f, "el bicho", th.text);

    struct Btn { int id; uint32_t icon; const TextStyle* s; };
    Btn btns[3] = {{Z_MINIMIZE, ICON_REMOVE, &ui.icon_14},
                   {Z_MAXIMIZE, ICON_SQUARE, &ui.icon_12},
                   {Z_CLOSE, ICON_CLOSE, &ui.icon_14}};
    ui.add_zone(Rect{0, 0, W - 3 * Ui::kButtonW, h}, Z_CAPTION);
    for (int i = 0; i < 3; ++i) {
      Rect r{W - (3 - i) * Ui::kButtonW, 0, Ui::kButtonW, h};
      bool hot = st.hover == btns[i].id;
      Color fg = th.text2;
      if (hot) {
        bool close = btns[i].id == Z_CLOSE;
        cv.fill_rect(r, close ? th.close_bg : th.hover);
        if (close) fg = th.close_fg;
      }
      icon_centered(btns[i].icon, *btns[i].s, r, fg);
      ui.add_zone(r, btns[i].id);
    }
  }

  void playback_bar() {
    int W = cv.width();
    int y0 = Ui::kTitlebarH;
    cv.fill_rect(Rect{0, y0, W, kBarH - 1}, th.bar_bg);
    hline(0, y0 + kBarH - 1, W, th.bar_line);

    int inner_w = std::min(kMainMax, W - 2 * MD);
    int x = MD + (W - 2 * MD - inner_w) / 2;
    int right = x + inner_w;
    // La fila mide 32: los botones heredan un interlineado de 24 (4 + 24 + 4). Todo va centrado.
    constexpr int kRow = 32;
    int cy = y0 + SM;

    // Derecha: play y pausa (p-1: 4 + ícono 15 + 4 de ancho), gap 4.
    int bw = 4 + 15 + 4;
    Rect pause{right - bw, cy, bw, kRow};
    Rect play{pause.x - XS - bw, cy, bw, kRow};
    icon_centered(ICON_PLAY, ui.icon_15, play, th.bar_fg, st.hover == Z_PLAY ? 0.75f : 1.0f);
    icon_centered(ICON_PAUSE, ui.icon_15, pause, th.bar_fg, st.hover == Z_PAUSE ? 0.75f : 1.0f);
    ui.add_zone(play, Z_PLAY);
    ui.add_zone(pause, Z_PAUSE);
    int left_max = play.x - MD;

    // Izquierda: tapa, ícono de disco, "Artista — Disco", tiempo.
    cv.draw_image(ui.cover28, x, cy + (kRow - 28) / 2, 4);
    float lx = x + 28 + SM;
    icon(ICON_ALBUM, ui.icon_15, lx, cy + (kRow - 15) / 2.0f, th.bar_fg);
    lx += 15 + SM;
    const char* time = "02:14";
    float tw = text_width(ui.mono_sm, time);
    std::string title = ellipsize(ui.body_sm, "Icon of Evil \xE2\x80\x94 Locust Worship", left_max - lx - SM - tw);
    lx += text(ui.body_sm, lx, cy + (kRow - 18) / 2.0f, title, th.bar_fg) + SM;
    text(ui.mono_sm, lx, cy + (kRow - 16) / 2.0f, time, th.bar_fg, 0.75f);
  }

  void sidebar() {
    int H = cv.height();
    int y0 = Ui::kTitlebarH + kBarH;
    cv.fill_rect(Rect{0, y0, kSidebarW - 1, H - y0}, th.sidebar);
    vline(kSidebarW - 1, y0, H - y0, th.line);
    int x = MD, w = kSidebarW - 1 - 2 * MD;

    // "+ nuevo chat"
    float y = y0 + MD;
    bool hot = st.hover == Z_NEW_CHAT;
    float nw = text(ui.mono_sm, x, y, "+ nuevo chat", hot ? th.accent : th.text);
    ui.add_zone(Rect{x, (int)y, (int)nw, 16}, Z_NEW_CHAT);
    y += 16 + LG;

    // Abajo: "escanear hdd" y "ajustes", con línea arriba.
    int by = H - MD - (26 + XS + 26);
    int list_bottom = by - MD - 1 - MD;

    // "chats" + lista (los que entran)
    text(ui.mono_sm, x, y, "chats", th.text2);
    y += 16 + XS + XS;
    int max_chats = Z_SCAN - Z_CHAT_0;
    for (int i = 0; i < (int)d.chats.size() && i < max_chats && y + 26 <= list_bottom; ++i) {
      bool active = st.screen == Screen::Chat && st.active_chat == i;
      bool h = st.hover == Z_CHAT_0 + i;
      const TextStyle& s = active ? ui.body_sm_medium : ui.body_sm;
      text(s, x, y + XS, ellipsize(s, d.chats[i].title, w), (active || h) ? th.text : th.text2);
      ui.add_zone(Rect{x, (int)y, w, 26}, Z_CHAT_0 + i);
      y += 26 + XS;
    }

    hline(x, by - MD - 1, w, th.line);
    struct Item { const char* label; int id; Screen screen; };
    Item items[2] = {{"escanear hdd", Z_SCAN, Screen::Scan}, {"ajustes", Z_SETTINGS, Screen::Settings}};
    for (const Item& it : items) {
      bool active = st.screen == it.screen;
      bool h = st.hover == it.id;
      const TextStyle& s = active ? ui.body_sm_medium : ui.body_sm;
      text(s, x, by + XS, it.label, (active || h) ? th.text : th.text2);
      ui.add_zone(Rect{x, by, w, 26}, it.id);
      by += 26 + XS;
    }
  }

  // Caja del contenido principal: max-w-2xl centrada, px-8 py-8.
  Rect main_box() {
    int W = cv.width(), H = cv.height();
    int y0 = Ui::kTitlebarH + kBarH;
    int avail = W - kSidebarW;
    int mw = std::min(kMainMax, avail);
    int mx = kSidebarW + (avail - mw) / 2;
    return Rect{mx + XL, y0 + XL, mw - 2 * XL, H - y0 - 2 * XL};
  }

  // --- Pantallas ---------------------------------------------------------------

  void chat() {
    Rect m = main_box();
    float x = m.x, w = m.w;

    // Línea para escribir, abajo de todo; crece hacia arriba hasta 6 líneas.
    float gx = text_width(ui.mono_md, ">");
    float ex = x + gx + SM;
    d.prompt.set_width(x + w - ex);
    float ph = d.prompt.height();
    float py = m.bottom() - ph;
    text(ui.mono_md, x, py + (24 - 18) / 2.0f, ">", th.text2);
    field(Z_PROMPT, ex, py, x + w - ex);

    if (st.active_chat < 0 || st.active_chat >= (int)d.chats.size()) return;
    Conversation& c = d.chats[st.active_chat].convo;
    Rect view{(int)x, m.y, (int)w, std::max(0, (int)py - XL - m.y)};
    c.layout(ui, w);
    c.set_view_height((float)view.h);
    // La zona de la conversación va abajo de las de los modos que dibuja.
    ui.add_zone(view, Z_CONVO);
    c.draw(cv, ui, th, view, st.hover, Z_TRACK_MODES);
  }

  void scan() {
    Rect m = main_box();
    float x = m.x, w = m.w;
    // Alturas: sección 1 = 24 + 24 + 27, sección 2 = 4+16+16+20+16+(16*4+4*3); separadas por 48.
    float h1 = 24 + LG + 27, h2 = 4 + MD + 16 + MD + (XS + 16) + MD + (4 * 16 + 3 * XS);
    float y = m.y + std::max(0.0f, (m.h - (h1 + SECTION + h2)) / 2);

    float bl = std::round(baseline_for(ui.title_lg, y));
    draw_text(cv, ui.title_lg, x, bl, "leyendo tu hdd de mierda...", ink(th.text));
    modes(x + w, bl, {"escanear todo el hdd", "leer tu folder de mierda"}, d.scan_mode, true, MG_SCAN);
    y += 24 + LG;

    float lw = text(ui.mono_sm, x, y + 1, "folder:", th.text2);
    field(Z_FIELD_FOLDER, x + lw + SM, y, w - lw - SM);
    hline((int)x, (int)y + 18 + SM, (int)w, st.focus == Z_FIELD_FOLDER ? th.accent : th.line);
    y += 27 + SECTION;

    cv.fill_rect(Rect{(int)x, (int)y, (int)w, 4}, th.hover);
    cv.fill_rect(Rect{(int)x, (int)y, (int)std::round(w * 0.54f), 4}, th.accent);
    y += 4 + MD;
    text(ui.mono_sm, x, y, "1.842 / 3.412 carpetas \xC2\xB7 28.410 temas \xC2\xB7 612 .nfo", th.text2);
    float pw = text_width(ui.mono_sm, "54%");
    text(ui.mono_sm, x + w - pw, y, "54%", th.text2);
    y += 16 + MD + XS;
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, "C:\\Musica\\Grind\\Nasum-Shift-2004\\00-nasum-shift.nfo", w), th.text);
    y += 16 + MD + MD;
    const char* log[] = {"ok As I Lay Dying \xE2\x80\x94 Shadows Are Security (2005) \xC2\xB7 flac \xC2\xB7 .nfo",
                         "ok Icon of Evil \xE2\x80\x94 Locust Worship (2011) \xC2\xB7 flac \xC2\xB7 .nfo",
                         "ok The Screams Of Widow's Son \xE2\x80\x94 Perverse Violence (2024) \xC2\xB7 flac \xC2\xB7 .nfo",
                         "... Nasum \xE2\x80\x94 Shift (2004)"};
    for (int i = 0; i < 4; ++i) {
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, log[i], w), i == 3 ? th.text : th.text2);
      y += 16 + XS;
    }
  }

  void settings() {
    Rect m = main_box();
    float x = m.x, w = m.w;
    // h1 (24) + 48 + secciones: 72 + 1 + 96 + 1 + 96 + 1 + 40
    float total = 24 + SECTION + (16 + MD + 16 + LG) + 1 + (LG + 48 + LG) + 1 + (LG + 48 + LG) + 1 + (LG + 16);
    float y = m.y + std::max(0.0f, (m.h - total) / 2);

    text(ui.title_lg, x, y, "ajustes", th.text);
    y += 24 + SECTION;

    auto section = [&](bool first, bool last, const char* label, std::vector<std::string> opts, int active,
                       int group, const char* flabel, int fzone) {
      if (!first) {
        hline((int)x, (int)y, (int)w, th.line);
        y += 1 + LG;
      }
      float bl = std::round(baseline_for(ui.mono_sm, y));
      draw_text(cv, ui.mono_sm, x, bl, label, ink(th.text2));
      if (!opts.empty()) modes(x + w, bl, opts, active, true, group);
      y += 16;
      if (flabel) {
        y += MD;
        float lw = text(ui.mono_sm, x, y, flabel, th.text2);
        field(fzone, x + lw + SM, y, w - lw - SM);
        y += 16;
      }
      if (!last) y += LG;
    };
    section(true, false, "reproductor", {"winamp (xp)", "audacious (linux)"}, d.player, MG_PLAYER, "ruta:",
            Z_FIELD_PLAYER);
    section(false, false, "cerebro (llm)", {"local / red", "externo"}, d.llm, MG_LLM, "host / key:", Z_FIELD_LLM);
    section(false, false, "carpetas", {}, 0, -1, "ra\xC3\xADz:", Z_FIELD_ROOTS);
    section(false, true, "tema", {"claro", "oscuro"}, st.dark ? 1 : 0, MG_THEME, nullptr, 0);
  }
};

}  // namespace

void Ui::draw(Canvas& cv, const UiState& s, AppData& data) {
  zones_.clear();
  const Theme& th = theme(s);
  cv.clear(th.bg);
  Painter p{cv, *this, th, s, data};
  p.titlebar();
  p.playback_bar();
  p.sidebar();
  switch (s.screen) {
    case Screen::Chat: p.chat(); break;
    case Screen::Scan: p.scan(); break;
    case Screen::Settings: p.settings(); break;
  }
}
