// Las tres pantallas del mock. Medidas sacadas de las clases de Tailwind de los mocks:
// ver plan.md, sección 1. Los textos y campos salen de AppData.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

#include "ui/ui.h"

namespace {

// Glifos de Material Symbols (assets/gen/icons.ttf).
constexpr uint32_t ICON_ADD = 0xE145, ICON_PAUSE = 0xE034, ICON_PLAY = 0xE037, ICON_CHECK = 0xE668,
                   ICON_SKIP_NEXT = 0xE044, ICON_SKIP_PREV = 0xE045,
                   ICON_REFRESH = 0xE5D5, ICON_CLOSE = 0xE5CD, ICON_EXPAND_MORE = 0xE5CF, ICON_EXPAND_LESS = 0xE5CE;

// Espaciados del mock (gutter-xs ... section).
constexpr int XS = 4, SM = 8, MD = 16, LG = 24, XL = 32, SECTION = 48;
constexpr int kSidebarW = 224, kMainMax = 672, kBarH = 64;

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

  // Texto ASCII en mayúsculas con espacio extra entre letras (tracking). Devuelve el ancho.
  float tracked(const TextStyle& s, float x, float top, std::string_view t, float spacing, Color c) {
    float tx = x;
    for (char ch : t) {
      char up[2] = {(char)std::toupper((unsigned char)ch), 0};
      tx += text(s, tx, top, up, c) + spacing;
    }
    return tx - x;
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

  void playback_bar() {
    int W = cv.width();
    int y0 = 0;
    cv.fill_rect(Rect{0, y0, W, kBarH - 1}, th.bar_bg);
    hline(0, y0 + kBarH - 1, W, th.bar_line);

    int inner_w = std::min(kMainMax, W - 2 * MD);
    int x = MD + (W - 2 * MD - inner_w) / 2;
    int right = x + inner_w;
    // h-16 con borde abajo: 63 de contenido y todo centrado en vertical. Los botones miden 32 de alto
    // (heredan un interlineado de 24, más p-1).
    constexpr int kRow = 32;
    int cy = y0 + (kBarH - kRow) / 2;

    // Derecha: anterior, play, pausa, siguiente (p-1: 4 + ícono 15 + 4 de ancho), gap 4.
    int bw = 4 + 15 + 4;
    struct Btn { uint32_t icon; int zone; };
    const Btn btns[4] = {{ICON_SKIP_PREV, Z_PREV}, {ICON_PLAY, Z_PLAY}, {ICON_PAUSE, Z_PAUSE}, {ICON_SKIP_NEXT, Z_NEXT}};
    int bx = right - 4 * bw - 3 * XS;
    int left_max = bx - MD;
    for (const Btn& b : btns) {
      Rect r{bx, cy, bw, kRow};
      icon_centered(b.icon, ui.icon_15_semibold, r, th.bar_fg, st.hover == b.zone ? 0.75f : 1.0f);
      ui.add_zone(r, b.zone);
      bx += bw + XS;
    }

    // Escaneando en segundo plano: "escaneando… 54%" a la izquierda de los botones; lleva a la pantalla.
    if (!d.scan.bar.empty()) {
      float sw = text_width(ui.mono_sm, d.scan.bar);
      int sx = (int)std::round(left_max - sw);
      bool hot = st.hover == Z_SCAN_STATUS;
      text(ui.mono_sm, (float)sx, cy + (kRow - 16) / 2.0f, d.scan.bar, th.bar_fg, hot ? 1.0f : 0.75f);
      ui.add_zone(Rect{sx, cy, (int)std::ceil(sw), kRow}, Z_SCAN_STATUS);
      left_max = sx - LG;
    }

    // Izquierda: la tapa como un CD que gira (44 con borde de 1, agujero de 10 en el medio),
    // "Artista — Disco" y el tiempo, separados por 16.
    const NowView& now = d.now;
    constexpr int kDisc = 44;
    float dcx = x + kDisc / 2.0f, dcy = y0 + (kBarH - 1) / 2.0f;
    const Image& cover = now.cover.empty() ? ui.cover42 : now.cover;
    cv.draw_disc(cover, dcx, dcy, now.angle);
    cv.fill_ring(dcx, dcy, kDisc / 2.0f - 1, kDisc / 2.0f, th.disc_line);
    cv.fill_ring(dcx, dcy, 0, 5, th.bar_bg);
    cv.fill_ring(dcx, dcy, 4, 5, th.disc_line);
    float lx = x + kDisc + MD;
    bool idle = now.title.empty();
    const std::string& label = idle ? std::string("nada sonando") : now.title;
    float tw = now.time.empty() ? 0 : text_width(ui.mono_sm, now.time) + MD;
    std::string title = ellipsize(ui.body_sm, label, left_max - lx - tw);
    lx += text(ui.body_sm, lx, cy + (kRow - 18) / 2.0f, title, th.bar_fg, idle ? 0.75f : 1.0f) + MD;
    if (!now.time.empty()) text(ui.mono_sm, lx, cy + (kRow - 16) / 2.0f, now.time, th.bar_fg, 0.75f);
  }

  void sidebar() {
    int H = cv.height();
    int y0 = kBarH;
    cv.fill_rect(Rect{0, y0, kSidebarW - 1, H - y0}, th.sidebar);
    vline(kSidebarW - 1, y0, H - y0, th.line);
    int x = MD, w = kSidebarW - 1 - 2 * MD;

    // "+ nuevo chat": ícono de 14 (body-md, en una línea de 18), gap 4, texto body-sm en negrita.
    float y = y0 + MD;
    bool hot = st.hover == Z_NEW_CHAT;
    Color nc = hot ? th.accent : th.text;
    icon(ICON_ADD, ui.icon_14_bold, x, y + 2, nc);
    float nw = 14 + XS + text(ui.body_sm_bold, x + 14 + XS, y, "nuevo chat", nc);
    ui.add_zone(Rect{x, (int)y, (int)std::ceil(nw), 18}, Z_NEW_CHAT);
    y += 18 + LG;

    // Abajo: "escanear hdd" y "ajustes", con línea arriba.
    int by = H - MD - (26 + XS + 26);
    int list_bottom = by - MD - 1 - MD;

    // "CHATS" (mayúsculas, tracking-wider, pb-1 y raya abajo, mb-1) + lista (los que entran)
    tracked(ui.mono_sm, x, y, "CHATS", 0.05f * 11, th.text2);
    y += 16 + XS;
    hline(x, (int)y, w, th.line);
    y += 1 + XS + XS;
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
    int y0 = kBarH;
    int avail = W - kSidebarW;
    int mw = std::min(kMainMax, avail);
    int mx = kSidebarW + (avail - mw) / 2;
    return Rect{mx + XL, y0 + XL, mw - 2 * XL, H - y0 - 2 * XL};
  }

  // --- Pantallas ---------------------------------------------------------------

  void chat() {
    Rect m = main_box();
    float x = m.x, w = m.w;

    // Abajo de todo: raya, "> pedile algo al bicho..." (crece hacia arriba hasta 6 líneas) y, a la
    // derecha, el selector de modelo ("qwen3 4B ⌄").
    ModelPicker& mp = d.models;
    std::string label = mp.label.empty() ? std::string("sin llm") : mp.label;
    float label_w = text_width(ui.mono_sm, label);
    float pick_w = label_w + 6 + 12;  // gap-1.5 + ícono body-sm
    float gx = text_width(ui.mono_md, ">");
    float ex = x + gx + SM;
    float fw = x + w - pick_w - MD - ex;
    d.prompt.set_width(fw);
    float ph = d.prompt.height();
    float py = m.bottom() - ph;
    float line_y = py - MD - 1;
    hline((int)x, (int)line_y, (int)w, th.line);
    // Editando un pedido: el aviso va sobre la raya, a la derecha.
    // Si no, con un modelo chico, el aviso de que puede contestar cualquier cosa.
    if (!d.prompt_note.empty()) {
      float nw = text_width(ui.mono_sm, d.prompt_note);
      text(ui.mono_sm, x + w - nw, line_y - XS - 16, d.prompt_note, th.accent);
    } else if (!mp.warn.empty()) {
      float nw = text_width(ui.mono_sm, mp.warn);
      text(ui.mono_sm, x + w - nw, line_y - XS - 16, mp.warn, th.accent);
    }
    text(ui.mono_md, x, py + (24 - 18) / 2.0f, ">", th.text2);
    field(Z_PROMPT, ex, py, fw);

    float pick_x = x + w - pick_w, pick_y = std::round(py + (ph - 16) / 2);
    bool hot = st.hover == Z_MODEL_PICK;
    Color lc = mp.open || hot ? th.text : th.text2;
    text(ui.mono_sm, pick_x, pick_y, label, lc);
    icon(mp.open ? ICON_EXPAND_LESS : ICON_EXPAND_MORE, ui.icon_12, pick_x + label_w + 6, pick_y + 2,
         mp.open ? th.text2 : lc);
    ui.add_zone(Rect{(int)pick_x - 4, (int)pick_y - 4, (int)std::ceil(pick_w) + 8, 24}, Z_MODEL_PICK);

    if (st.active_chat >= 0 && st.active_chat < (int)d.chats.size()) {
      Conversation& c = d.chats[st.active_chat].convo;
      Rect view{(int)x, m.y, (int)w, std::max(0, (int)line_y - SECTION - m.y)};
      c.layout(ui, w);
      c.set_view_height((float)view.h);
      // La zona de la conversación va abajo de las de los modos que dibuja.
      ui.add_zone(view, Z_CONVO);
      c.draw(cv, ui, th, view, st.hover, Z_TRACK_MODES, Z_MSG_ACT);
    }
    if (mp.open) model_menu(x + w, pick_y, (float)kBarH + MD);
  }

  // El menú del selector, desplegado hacia arriba del botón (w-56, borde de 1 px).
  void model_menu(float right, float trigger_top, float top_limit) {
    ModelPicker& mp = d.models;
    constexpr int kW = 224, kHead = 24, kOpt = 28, kPadY = 6, kSep = 13, kPadX = 12;
    bool empty = mp.count() == 0;
    float ch = 2 * kPadY;
    for (size_t g = 0; g < mp.groups.size(); ++g) ch += (g ? kSep : 0) + kHead + kOpt * (float)mp.groups[g].items.size();
    if (empty) ch += kOpt;
    float bottom = trigger_top - SM;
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
    cv.fill_rect(box, th.bg);
    cv.fill_rect(Rect{box.x, box.y, box.w, 1}, th.line);
    cv.fill_rect(Rect{box.x, box.bottom() - 1, box.w, 1}, th.line);
    cv.fill_rect(Rect{box.x, box.y, 1, box.h}, th.line);
    cv.fill_rect(Rect{box.right() - 1, box.y, 1, box.h}, th.line);
    ui.add_zone(box, Z_MODEL_MENU);
    Rect inner{box.x + 1, box.y + 1, box.w - 2, box.h - 2};
    cv.push_clip(inner);
    float y = inner.y + kPadY - mp.scroll;
    float lx = inner.x + kPadX, rx = inner.right() - kPadX;
    auto zone = [&](const Rect& r, int id) {  // solo la parte visible del renglón
      int top = std::max(r.y, inner.y), bot = std::min(r.bottom(), inner.bottom());
      if (bot > top) ui.add_zone(Rect{r.x, top, r.w, bot - top}, id);
    };
    if (empty) {
      text(ui.mono_sm, lx, y + 6, "configur\xC3\xA1 un modelo en ajustes", th.text2);
      zone(Rect{inner.x, (int)y, inner.w, kOpt}, Z_SETTINGS);
    }
    int flat = 0;
    for (size_t g = 0; g < mp.groups.size(); ++g) {
      const ModelGroup& gr = mp.groups[g];
      if (g) {
        cv.fill_rect(Rect{inner.x, (int)std::round(y + 6), inner.w, 1}, th.line);
        y += kSep;
      }
      // Título del grupo: mayúsculas con tracking-wider (0.05em).
      tracked(ui.mono_sm, lx, y + 4, gr.title, 0.05f * 11, th.text2);
      y += kHead;
      for (const ModelItem& it : gr.items) {
        Rect row{inner.x, (int)std::round(y), inner.w, kOpt};
        bool sel = !it.choice.empty() && it.choice == mp.choice;
        bool hl = !it.choice.empty() && (st.hover == Z_MODEL_OPT + flat || mp.hot == flat);
        if (sel || hl) cv.fill_rect(row, th.sidebar);
        Color c = it.choice.empty() ? th.text2 : sel ? th.accent : th.text;
        float sw = it.size.empty() ? 0 : text_width(ui.mono_sm, it.size);
        text(ui.mono_sm, lx, y + 6, ellipsize(ui.mono_sm, it.name, rx - lx - sw - SM), c);
        if (sw > 0) text(ui.mono_sm, rx - sw, y + 6, it.size, sel ? th.accent : th.text2);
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
    // Alturas: título y folder = 24 + 24 + 27. Archivos: título, barra, contadores, archivo y el
    // registro (gap-md, pt-xs). Bandas, si hay: raya, pt-md, título, barra, contadores, la que se busca (gap-sm).
    float h1 = 24 + LG + 27;
    float h2_fixed = 16 + MD + 4 + MD + 16 + MD + XS + 16 + MD + XS;
    float h3 = bands ? SECTION + 1 + MD + 16 + SM + 4 + SM + 16 + SM + XS + 16 : 0;
    // El registro muestra lo que entra (hasta 8); el bloque no salta mientras se llena.
    int fit = (int)std::floor((m.h - h1 - SECTION - h2_fixed - h3 + XS) / (16 + XS));
    int rows = std::clamp(fit, 1, 8);
    int n = std::min((int)sv.log.size(), rows);
    int space = std::max(std::min(4, rows), n);
    float h2 = h2_fixed + space * 16 + (space - 1) * XS;
    float y = m.y + std::max(0.0f, (m.h - (h1 + SECTION + h2 + h3)) / 2);

    float bl = std::round(baseline_for(ui.title_lg, y));
    draw_text(cv, ui.title_lg, x, bl, "leyendo tu hdd de mierda...", ink(th.text));
    modes(x + w, bl, {"escanear todo el hdd", "leer tu folder de mierda"}, d.scan_mode, true, MG_SCAN);
    y += 24 + LG;

    // folder: [campo]  ✓ escaneado ⟳ (o "escanear ⟳", o "escaneando…" mientras lee).
    float go_w = scan_go(x + w, y + 1);
    float lw = text(ui.mono_sm, x, y + 1, "folder:", th.text2);
    field(Z_FIELD_FOLDER, x + lw + SM, y, w - lw - SM - (go_w > 0 ? go_w + MD : 0));
    hline((int)x, (int)y + 18 + SM, (int)w, st.focus == Z_FIELD_FOLDER ? th.accent : th.line);
    y += 27 + SECTION;

    // Título de sección con el porcentaje a la derecha, y la barra de 4.
    auto header = [&](const std::string& t, const std::string& pct) {
      float pw = pct.empty() ? 0 : text_width(ui.mono_sm, pct);
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, t, w - pw - (pw > 0 ? MD : 0)), th.text);
      if (pw > 0) text(ui.mono_sm, x + w - pw, y, pct, th.text);
      y += 16;
    };
    auto bar = [&](float p) {
      cv.fill_rect(Rect{(int)x, (int)y, (int)w, 4}, th.hover);
      p = std::min(1.0f, std::max(0.0f, p));
      if (p > 0) cv.fill_rect(Rect{(int)x, (int)y, std::max(1, (int)std::round(w * p)), 4}, th.accent);
      y += 4;
    };

    // 1. Los archivos.
    header(sv.title, sv.percent);
    y += MD;
    bar(sv.progress);
    y += MD;
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.counters, w), sv.counters_error ? th.error : th.text2);
    y += 16 + MD + XS;
    text(ui.mono_sm, x, y, ellipsize_middle(ui.mono_sm, sv.current, w), th.text);
    y += 16 + MD + XS;
    float log_top = y;
    for (int i = (int)sv.log.size() - n; i < (int)sv.log.size(); ++i) {
      const ScanLine& l = sv.log[i];
      Color c = l.kind == ScanLine::Err ? th.error : l.kind == ScanLine::Busy ? th.text : th.text2;
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, l.text, w), c);
      y += 16 + XS;
    }
    if (!bands) return;

    // 2. La info de las bandas.
    y = log_top + space * 16 + (space - 1) * XS + SECTION;
    hline((int)x, (int)y, (int)w, th.line);
    y += 1 + MD;
    if (sv.band_busy || sv.scanning) {
      header(sv.band_title, sv.band_percent);
    } else {
      float go_w = tag_go(x + w, y);
      text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.band_title, w - go_w - MD), th.text);
      y += 16;
    }
    y += SM;
    bar(sv.band_progress);
    y += SM;
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.band_counters, w), sv.band_error ? th.error : th.text2);
    y += 16 + SM + XS;
    text(ui.mono_sm, x, y, ellipsize(ui.mono_sm, sv.band_current, w), th.text);
  }

  // "✓ escaneado ⟳" alineado a la derecha en (right, top). Devuelve el ancho (0 si no hay nada).
  float scan_go(float right, float top) {
    const ScanView& sv = d.scan;
    if (sv.scanning) {
      const char* t = "escaneando\xE2\x80\xA6";
      float tw = text_width(ui.mono_sm, t);
      text(ui.mono_sm, right - tw, top, t, th.text2);
      return tw;
    }
    bool hot = st.hover == Z_SCAN_GO;
    float cx = right - 12;
    icon(ICON_REFRESH, ui.icon_12, cx, top + 2, th.text2);
    const char* t = sv.indexed ? "escaneado" : "escanear";
    float tw = text_width(ui.mono_sm, t);
    cx -= 6 + tw;
    text(ui.mono_sm, cx, top, t, hot ? th.accent : th.text);
    if (sv.indexed) {
      cx -= 6 + 12;
      icon(ICON_CHECK, ui.icon_12, cx, top + 2, th.accent);
    }
    ui.add_zone(Rect{(int)cx - 2, (int)top - 2, (int)(right - cx) + 4, 20}, Z_SCAN_GO);
    return right - cx;
  }

  // "etiquetar ⟳" (o "✓ etiquetado") alineado a la derecha, como el de escanear. Devuelve el ancho.
  float tag_go(float right, float top) {
    const ScanView& sv = d.scan;
    if (!sv.band_pending) {
      const char* t = "etiquetado";
      float tw = text_width(ui.mono_sm, t);
      text(ui.mono_sm, right - tw, top, t, th.text);
      icon(ICON_CHECK, ui.icon_12, right - tw - 6 - 12, top + 2, th.accent);
      return tw + 6 + 12;
    }
    bool hot = st.hover == Z_TAG_GO;
    float cx = right - 12;
    icon(ICON_REFRESH, ui.icon_12, cx, top + 2, th.text2);
    const char* t = "etiquetar";
    float tw = text_width(ui.mono_sm, t);
    cx -= 6 + tw;
    text(ui.mono_sm, cx, top, t, hot ? th.accent : th.text);
    ui.add_zone(Rect{(int)cx - 2, (int)top - 2, (int)(right - cx) + 4, 20}, Z_TAG_GO);
    return right - cx;
  }

  void settings() {
    Rect m = main_box();
    float x = m.x, w = m.w;
    int n = (int)d.nvidia_models.size();
    float list_h = n ? n * 16.0f + (n - 1) * XS : 0;
    // Bloque de nvidia: título, key, (XS + pt-1) lista (XS + pt-1) y "+": 16+4+16 + 8 + lista + 8 + 16.
    float nv_h = 16 + XS + 16 + 2 * XS + list_h + 2 * XS + 16;
    float llm_h = 16 + MD + (16 + XS + 16) + MD + nv_h;
    float total = 24 + SECTION + (16 + MD + 16 + LG) + 1 + LG + llm_h + LG + 1 + LG + (16 + MD + 16 + MD + 16) + LG + 1 +
                  LG + 16;
    // En 800x600 no entra: se mueve con la rueda (la zona de la vista va primero, abajo de todo).
    Rect view{kSidebarW, kBarH, cv.width() - kSidebarW, cv.height() - kBarH};
    float max_scroll = std::max(0.0f, total - m.h);
    d.settings_scroll = std::clamp(d.settings_scroll, 0.0f, max_scroll);
    float y = m.y + std::max(0.0f, (m.h - total) / 2) - d.settings_scroll;
    ui.add_zone(view, Z_SETTINGS_VIEW);
    size_t first_zone = ui.zones_.size();
    cv.push_clip(view);

    text(ui.title_lg, x, y, "ajustes", th.text);
    y += 24 + SECTION;

    // Título de sección a la izquierda, modos a la derecha y, en el medio, el aviso en color Error.
    auto header = [&](const char* label, std::vector<std::string> opts, int active, int group, int sect) {
      float bl = std::round(baseline_for(ui.mono_sm, y));
      float label_w = draw_text(cv, ui.mono_sm, x, bl, label, ink(th.text2));
      float modes_w = opts.empty() ? 0 : modes(x + w, bl, opts, active, true, group);
      const std::string& msg = sect == SS_ROOTS && !d.roots_confirm.empty() ? d.roots_confirm : d.settings_err[sect];
      if (!msg.empty()) {
        float mx = x + label_w + MD, mw = x + w - modes_w - (modes_w > 0 ? MD : 0) - mx;
        if (mw > 0) draw_text(cv, ui.mono_sm, mx, bl, ellipsize(ui.mono_sm, msg, mw), ink(th.error));
      }
      y += 16;
    };
    // "etiqueta: campo" en una línea.
    auto row = [&](float rx, const char* label, int zone) {
      float lw = text(ui.mono_sm, rx, y, label, th.text2);
      field(zone, rx + lw + SM, y, x + w - (rx + lw + SM));
      y += 16;
    };
    auto divider = [&] {
      y += LG;
      hline((int)x, (int)y, (int)w, th.line);
      y += 1 + LG;
    };

    // 1. Reproductor.
    header("reproductor", {"winamp (xp)", "audacious (linux)"}, d.player, MG_PLAYER, SS_PLAYER);
    y += MD;
    row(x, "ruta:", Z_FIELD_PLAYER);
    divider();

    // 2. Cerebro: Ollama y NVIDIA, cada uno con una raya a la izquierda (border-l + pl-gutter-md).
    header("cerebro (llm)", {}, 0, -1, SS_LLM);
    y += MD;
    float bx = x + 1 + MD;
    float top = y;
    text(ui.mono_sm, bx, y, "ollama", th.text);
    ollama_status(x + w, y);
    y += 16 + XS;
    row(bx, "url:", Z_FIELD_OLLAMA);
    vline((int)x, (int)top, (int)(y - top), th.line);
    y += MD;

    top = y;
    text(ui.mono_sm, bx, y, "nvidia", th.text);
    y += 16 + XS;
    row(bx, "api key:", Z_FIELD_NVKEY);
    y += 2 * XS;
    for (int i = 0; i < n; ++i) {
      text(ui.mono_sm, bx, y, ellipsize(ui.mono_sm, d.nvidia_models[i], x + w - bx - 12 - MD), th.text);
      bool hot = st.hover == Z_NV_DEL + i;
      icon(ICON_CLOSE, ui.icon_12, x + w - 12, y + 2, hot ? th.error : th.text2);
      ui.add_zone(Rect{(int)(x + w) - 16, (int)y - 2, 20, 20}, Z_NV_DEL + i);
      y += 16 + (i + 1 < n ? XS : 0);
    }
    y += 2 * XS;
    row(bx, "+", Z_FIELD_NVADD);
    vline((int)x, (int)top, (int)(y - top), th.line);
    divider();

    // 3. Fuente: carpetas, o un servidor (jellyfin / navidrome / plex: todavía no).
    header("fuente", {"carpetas", "jellyfin / navidrome / plex"}, d.source, MG_SOURCE, SS_ROOTS);
    y += MD;
    row(x, "ra\xC3\xADz:", Z_FIELD_ROOTS);
    y += MD;
    float lw = text(ui.mono_sm, x, y, "server:", th.text2);
    text(ui.mono_sm, x + lw + SM, y, ellipsize(ui.mono_sm, d.server, w - lw - SM), th.text2);
    y += 16;
    divider();

    // 4. Tema (no está en el mock: es de la ventana).
    header("tema", {"claro", "oscuro"}, st.dark ? 1 : 0, MG_THEME, SS_THEME);

    cv.pop_clip();
    // Las zonas que quedaron fuera de la vista (con scroll) no se pueden clickear.
    std::vector<Zone>& zs = ui.zones_;
    for (size_t i = first_zone; i < zs.size();) {
      Rect& r = zs[i].r;
      int t = std::max(r.y, view.y), b = std::min(r.bottom(), view.bottom());
      if (b <= t) {
        zs.erase(zs.begin() + i);
        continue;
      }
      r = Rect{r.x, t, r.w, b - t};
      ++i;
    }
  }

  // "✓ conectado ⟳" alineado a la derecha en (right, top). Clic = probar de nuevo.
  void ollama_status(float right, float top) {
    if (d.ollama == Probe::None) return;
    bool hot = st.hover == Z_OLLAMA_CHECK;
    float cx = right;
    if (d.ollama == Probe::Checking) {
      const char* t = "probando\xE2\x80\xA6";
      cx -= text_width(ui.mono_sm, t);
      text(ui.mono_sm, cx, top, t, th.text2);
      return;
    }
    cx -= 12;
    icon(ICON_REFRESH, ui.icon_12, cx, top + 2, th.text2);
    bool ok = d.ollama == Probe::Ok;
    const char* t = ok ? "conectado" : "no responde";
    float tw = text_width(ui.mono_sm, t);
    cx -= 6 + tw;
    text(ui.mono_sm, cx, top, t, ok ? (hot ? th.accent : th.text) : th.error);
    if (ok) {
      cx -= 6 + 12;
      icon(ICON_CHECK, ui.icon_12, cx, top + 2, th.accent);
    }
    ui.add_zone(Rect{(int)cx - 2, (int)top - 2, (int)(right - cx) + 4, 20}, Z_OLLAMA_CHECK);
  }
};

}  // namespace

void Ui::draw(Canvas& cv, const UiState& s, AppData& data) {
  zones_.clear();
  const Theme& th = theme(s);
  cv.clear(th.bg);
  Painter p{cv, *this, th, s, data};
  p.playback_bar();
  p.sidebar();
  switch (s.screen) {
    case Screen::Chat: p.chat(); break;
    case Screen::Scan: p.scan(); break;
    case Screen::Settings: p.settings(); break;
  }
}
