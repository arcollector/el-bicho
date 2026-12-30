// gui-demo: el catálogo de los widgets de gui/, como un Storybook. A la izquierda la lista, a la derecha el
// widget elegido en todos sus estados; los que dicen "probalo" andan de verdad. Abajo, lo último que pasó.
//
//   gui-demo                  la ventana
//   gui-demo --png CARPETA    cada página a un PNG
//   gui-demo --check CARPETA  las dibuja de nuevo y las compara con esos PNG: 1 si alguna cambió
//
// Para agregar un widget: una función page_...() y su nombre en page_name(), page_file() y page().
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "gui/image.h"
#include "gui/rich_text.h"
#include "gui/widgets.h"
#include "gui/window.h"
#include "os/fs.h"
#include "stb/stb_image_write.h"
#include "ui/palette.h"
#include "ui/ui.h"

namespace {

constexpr uint32_t ICON_CHECK = 0xE668, ICON_REFRESH = 0xE5D5;

constexpr int kSide = 190;    // la columna
constexpr int kPad = 24;
constexpr int kLabel = 170;   // ancho de los rótulos de cada estado
constexpr int kLog = 32;      // la franja de abajo
constexpr int kRowH = 28;
constexpr int kBlinkMs = 530;

enum {
  Z_NAV = 1,            // + página
  Z_FIELD = 100,        // + campo
  Z_ACTION = 200,
  Z_MODES = 300,
  Z_PROGRESS = 400,
  Z_RICH = 500,
  Z_STILL = 9000,       // las muestras quietas: no se clickean
};

enum { F_PLACEHOLDER, F_SHORT, F_LONG, F_SELECTED, F_GHOST, F_MULTI, F_MANY, F_COUNT };

class Demo : public WindowHandler {
 public:
  bool init() {
    if (!ui_.init()) return false;
    for (TextEdit& f : fields_) {
      f.style = ui_.mono_sm;
      f.wrap = f.multiline = false;
    }
    fields_[F_PLACEHOLDER].placeholder = "el placeholder, en gris";
    fields_[F_SHORT].set_text("Ñandú, pingüino, corazón");
    fields_[F_LONG].set_text("C:\\Musica\\Grindcore\\Nasum\\2004 - Shift\\una carpeta con un nombre larguísimo que no entra en el campo\\01 - Particles.mp3");
    fields_[F_SELECTED].set_text("todo seleccionado");
    fields_[F_SELECTED].select_all();
    fields_[F_GHOST].set_text("deepseek");
    fields_[F_GHOST].ghost = "-flash";
    for (int i : {F_MULTI, F_MANY}) {
      fields_[i].style = ui_.body_md;
      fields_[i].wrap = fields_[i].multiline = true;
    }
    fields_[F_MULTI].set_text("Con wrap, el texto que no entra en el ancho sigue en el renglón de abajo, y Shift+Enter corta.\nAsí.");
    fields_[F_MANY].max_lines = 3;
    fields_[F_MANY].set_text("uno\ndos\ntres\ncuatro\ncinco (muestra 3 renglones, el resto se scrollea)");

    rich_.append("Texto normal, ", ui_.body_lg);
    rich_.append("negrita", ui_.body_lg_bold);
    rich_.append(", ", ui_.body_lg);
    rich_.append("mono", ui_.mono_md, InkRole::Accent);
    rich_.append(", gris", ui_.body_lg, InkRole::Text2);
    rich_.append(", error", ui_.body_lg, InkRole::Error);
    rich_.append(" y ", ui_.body_lg);
    rich_.append("un link", ui_.body_lg, InkRole::Accent, rich_.add_link("demo:link"));
    rich_.append(". Cada renglón se corta después de un espacio, y unapalabramáslargaqueelanchodisponibleseparteporelmedio.\n"
                 "Otro párrafo, después de un salto.", ui_.body_lg);
    return true;
  }

  // --- Dibujo -----------------------------------------------------------------

  static constexpr int kPages = 10;
  const char* page_name(int p) const {
    static const char* const names[kPages] = {"texto", "colores", "íconos", "field", "action",
                                              "modes", "progress", "texto con formato", "imágenes", "formas"};
    return names[p];
  }
  // El nombre del PNG: sin acentos ni espacios.
  static const char* page_file(int p) {
    static const char* const names[kPages] = {"texto", "colores", "iconos", "field", "action",
                                              "modes", "progress", "rich_text", "imagenes", "formas"};
    return names[p];
  }

  const Canvas& on_paint(int w, int h) override {
    draw(w, h);
    return cv_;
  }

  // La página entera, sin la columna ni nada del mouse.
  const Canvas& still(int p) {
    page_ = p;
    hover_ = 0;
    focus_ = 0;
    scroll_ = 0;
    const int w = 820;
    for (int pass = 0; pass < 2; ++pass) {  // la primera mide el alto
      cv_.resize(w, pass ? content_h_ : 100);
      cv_.clear(th().bg);
      zones_.clear();
      page(0, 0, w);
    }
    return cv_;
  }

  // --- Eventos ----------------------------------------------------------------

  void on_event(const WinEvent& e) override {
    switch (e.type) {
      case WinEvent::MouseMove: mouse_move(e); break;
      case WinEvent::MouseDown: if (e.button == 1) mouse_down(e); break;
      case WinEvent::MouseUp: if (e.button == 1) mouse_up(e); break;
      case WinEvent::MouseLeave: hover_ = 0; break;
      case WinEvent::Wheel: scroll_by((int)std::lround(-e.wheel * 48)); break;
      case WinEvent::KeyDown: key(e); break;
      case WinEvent::Char:
        if (TextEdit* f = focused()) edited(f->input_char(e.cp));
        break;
      case WinEvent::Paste:
        if (TextEdit* f = focused()) edited(f->paste(e.text));
        break;
      case WinEvent::Timer: caret_on_ = !caret_on_; break;
      case WinEvent::FocusLost: drag_ = 0; break;
      case WinEvent::Resize: scroll_by(0); break;
      default: return;
    }
    window_invalidate();
  }

 private:
  const Theme& th() const { return theme_bicho(); }
  Gui gui(int hover) { return Gui{cv_, th(), zones_, hover}; }
  TextEdit* focused() {
    int i = focus_ - Z_FIELD;
    return i >= 0 && i < F_COUNT ? &fields_[i] : nullptr;
  }

  void draw(int w, int h) {
    if (!dark_) {
      dark_ = true;
      window_set_dark(true);
      window_set_title_colors(th().sidebar, th().text, th().sidebar);
      window_set_timer(kBlinkMs);
    }
    cv_.resize(w, h);
    cv_.clear(th().bg);
    zones_.clear();
    view_h_ = h - kLog;

    Rect view{kSide, 0, w - kSide, view_h_};
    cv_.push_clip(view);
    page(kSide, -scroll_, w - kSide);
    cv_.pop_clip();
    zones_.clip(0, view);

    Gui g = gui(hover_);
    cv_.fill_rect(Rect{0, 0, kSide, h}, th().sidebar);
    g.vline(kSide - 1, 0, h, th().line);
    for (int i = 0; i < kPages; ++i) {
      Rect r{0, 12 + i * kRowH, kSide - 1, kRowH};
      bool on = i == page_, hot = hover_ == Z_NAV + i;
      if (on || hot) cv_.fill_rect(r, on ? th().accent_bg : th().hover);
      g.text(on ? ui_.body_sm_bold : ui_.body_sm, 16, r.y + 5.0f, page_name(i), on ? th().accent_fg : hot ? th().text : th().text2);
      zones_.add(r, Z_NAV + i);
    }

    cv_.fill_rect(Rect{kSide, h - kLog, w - kSide, kLog}, th().sidebar);
    g.hline(kSide, h - kLog, w - kSide, th().line);
    g.text(ui_.mono_sm, kSide + kPad, h - kLog + 8.0f, ellipsize(ui_.mono_sm, log_, w - kSide - 2.0f * kPad), th().text2);
  }

  // `y_` baja a medida que se dibuja; x_ y w_ son la columna de las muestras.
  void page(int left, int top, int w) {
    left_ = (float)left + kPad;
    x_ = left_ + kLabel;
    w_ = (float)(w - 2 * kPad - kLabel);
    y_ = (float)top + kPad;
    Gui g = gui(0);
    g.text(ui_.title_lg, left_, y_, page_name(page_), th().text);
    y_ += 24 + 20;
    switch (page_) {
      case 0: page_text(); break;
      case 1: page_colors(); break;
      case 2: page_icons(); break;
      case 3: page_field(); break;
      case 4: page_action(); break;
      case 5: page_modes(); break;
      case 6: page_progress(); break;
      case 7: page_rich(); break;
      case 8: page_images(); break;
      case 9: page_shapes(); break;
    }
    content_h_ = (int)std::ceil(y_ - top) + kPad;
  }

  void label(const char* s) { gui(0).text(ui_.mono_sm, left_, y_, s, th().text2); }
  void next(float h) { y_ += h + 16; }

  void page_text() {
    Gui g = gui(0);
    const std::pair<const char*, const TextStyle*> styles[] = {
        {"title_lg", &ui_.title_lg},       {"body_lg", &ui_.body_lg},       {"body_lg_bold", &ui_.body_lg_bold},
        {"body_md", &ui_.body_md},         {"body_md_medium", &ui_.body_md_medium}, {"body_md_bold", &ui_.body_md_bold},
        {"body_sm", &ui_.body_sm},         {"body_sm_medium", &ui_.body_sm_medium}, {"body_sm_bold", &ui_.body_sm_bold},
        {"label_md", &ui_.label_md},       {"mono_md", &ui_.mono_md},       {"mono_sm", &ui_.mono_sm},
        {"mono_sm_bold", &ui_.mono_sm_bold}};
    for (const auto& [name, st] : styles) {
      label(name);
      char sz[32];
      std::snprintf(sz, sizeof sz, "  %g/%g", st->size, st->line_height);
      g.text(*st, x_, y_, std::string("Ñandú, corazón, ¿qué suena? 0123") + sz, th().text);
      y_ += st->line_height + 8;
    }
    y_ += 8;
    label("opacidad 1 / 0.6 / 0.3");
    float x = x_;
    for (float op : {1.0f, 0.6f, 0.3f}) x += g.text(ui_.body_md, x, y_, "texto", th().text, op) + 16;
    next(22);
    label("tracked");
    g.tracked(ui_.mono_sm, x_, y_, "tu colección", 1.5f, th().text2);
    next(16);
    const std::string path = "C:\\Musica\\Grindcore\\Nasum\\2004 - Shift\\01 - Particles.mp3";
    label("ellipsize");
    g.text(ui_.mono_sm, x_, y_, ellipsize(ui_.mono_sm, path, 260), th().text);
    next(16);
    label("ellipsize_middle");
    g.text(ui_.mono_sm, x_, y_, ellipsize_middle(ui_.mono_sm, path, 260), th().text);
    next(16);
  }

  void page_colors() {
    Gui g = gui(0);
    const Theme& t = th();
    const std::pair<const char*, Color> cols[] = {
        {"bg", t.bg},           {"sidebar", t.sidebar},     {"hover", t.hover},         {"raised", t.raised},
        {"line", t.line},       {"text", t.text},           {"text2", t.text2},         {"accent", t.accent},
        {"on_accent", t.on_accent}, {"accent_bg", t.accent_bg}, {"accent_fg", t.accent_fg}, {"selection", t.selection},
        {"error", t.error},     {"close_bg", t.close_bg},   {"close_fg", t.close_fg},   {"bar_bg", t.bar_bg},
        {"bar_fg", t.bar_fg},   {"bar_line", t.bar_line},   {"disc_line", t.disc_line}};
    for (const auto& [name, c] : cols) {
      label(name);
      Rect r{(int)x_, (int)y_ - 2, 80, 20};
      cv_.fill_rect(r, c);
      cv_.stroke_round_rect(r, 0, t.line);
      char hex[16];
      std::snprintf(hex, sizeof hex, "#%06X", (unsigned)c);
      g.text(ui_.mono_sm, x_ + 96, y_, hex, t.text);
      y_ += 26;
    }
  }

  void page_icons() {
    Gui g = gui(0);
    const std::pair<const char*, uint32_t> icons[] = {
        {"add", 0xE145},          {"arrow_forward", 0xE5C8}, {"check", 0xE668},       {"chevron_left", 0xE5CB},
        {"chevron_right", 0xE5CC}, {"close", 0xE5CD},        {"content_copy", 0xE14D}, {"delete", 0xE92E},
        {"edit", 0xF097},         {"expand_less", 0xE5CE},   {"expand_more", 0xE5CF}, {"more_vert", 0xE5D4},
        {"more_horiz", 0xE5D3},   {"pause", 0xE034},         {"play_arrow", 0xE037},  {"skip_previous", 0xE045},
        {"skip_next", 0xE044},    {"playlist_add", 0xE03B},  {"library_music", 0xE030}, {"push_pin", 0xF10D},
        {"refresh", 0xE5D5},      {"speed", 0xE9E4},         {"timer", 0xE425},       {"toll", 0xE8E0},
        {"mic", 0xE31D},          {"volume_up", 0xE050},     {"volume_off", 0xE04F},  {"warning", 0xE002}};
    label("12 / 14 / 15");
    y_ += 28;
    for (const auto& [name, cp] : icons) {
      label(name);
      float x = x_;
      for (const TextStyle* s : {&ui_.icon_12, &ui_.icon_14, &ui_.icon_15}) {
        g.icon(cp, *s, x, y_ + std::round((16 - s->size) / 2), th().text);
        x += 32;
      }
      char hex[16];
      std::snprintf(hex, sizeof hex, "0x%04X", (unsigned)cp);
      g.text(ui_.mono_sm, x, y_, hex, th().text2);
      y_ += 24;
    }
  }

  void field_row(const char* name, int i, float w) {
    label(name);
    // En las fotos no hay foco: se ve como con el foco, así salen el caret, la selección y la sugerencia.
    bool on = focus_ == Z_FIELD + i || (shot_ && i != F_PLACEHOLDER);
    gui(hover_).field(fields_[i], Z_FIELD + i, x_, y_, w, on, shot_ || caret_on_);
    float h = fields_[i].height();
    gui(0).hline((int)x_, (int)(y_ + h) + 3, (int)w, on ? th().accent : th().line);
    next(h + 4);
  }
  void page_field() {
    const float w = std::min(w_, 420.0f);
    field_row("vacío", F_PLACEHOLDER, w);
    field_row("con texto", F_SHORT, w);
    field_row("no entra", F_LONG, w);
    field_row("seleccionado", F_SELECTED, w);
    field_row("con sugerencia", F_GHOST, w);
    field_row("varias líneas", F_MULTI, w);
    field_row("max_lines = 3", F_MANY, w);
    note("Probalos: clic, doble y triple clic, arrastrar, Ctrl+A/C/X/V/Z/Y, Ctrl+flechas, Enter, Esc. La raya de abajo es de este catálogo.");
  }

  void page_action() {
    struct Row { const char* name; uint32_t lead, trail; int zone; const Color* color; };
    const Row rows[] = {{"solo texto", 0, 0, 1, nullptr},
                        {"ícono antes", ICON_CHECK, 0, 2, nullptr},
                        {"ícono después", 0, ICON_REFRESH, 3, nullptr},
                        {"los dos", ICON_CHECK, ICON_REFRESH, 4, nullptr},
                        {"sin zona (rótulo)", ICON_CHECK, 0, 0, &th().text2},
                        {"con color (error)", 0, ICON_REFRESH, 5, &th().error}};
    Gui head = gui(0);
    head.text(ui_.mono_sm, x_, y_, "probalo", th().text2);
    head.text(ui_.mono_sm, x_ + 170, y_, "normal", th().text2);
    head.text(ui_.mono_sm, x_ + 320, y_, "con el mouse", th().text2);
    next(16);
    for (const Row& r : rows) {
      label(r.name);
      auto at = [&](float right, int hover, int zone) {
        gui(hover).action(ui_.mono_sm, ui_.icon_12, right, y_, "escanear", r.lead, r.trail, zone, r.color);
      };
      // Alineado a la derecha: `right` es el borde de cada columna.
      at(x_ + 110, hover_, r.zone ? Z_ACTION + r.zone : 0);
      at(x_ + 280, 0, r.zone ? Z_STILL : 0);
      at(x_ + 430, Z_STILL, r.zone ? Z_STILL : 0);
      next(16);
    }
  }

  void page_modes() {
    const std::vector<std::string> items = {"todo el disco", "una carpeta", "nada"};
    auto base = [&] { return std::round(baseline_for(ui_.mono_sm, y_)); };
    label("probalo");
    gui(hover_).modes(ui_.mono_sm, x_, base(), items, mode_, false, Z_MODES);
    next(16);
    label("elegida la primera");
    gui(0).modes(ui_.mono_sm, x_, base(), items, 0, false, Z_STILL);
    next(16);
    label("mouse en la segunda");
    gui(Z_STILL + 1).modes(ui_.mono_sm, x_, base(), items, 0, false, Z_STILL);
    next(16);
    label("ninguna elegida");
    gui(0).modes(ui_.mono_sm, x_, base(), {"no", "sí"}, -1, false, Z_STILL);
    next(16);
    label("la segunda apagada");
    gui(0).modes(ui_.mono_sm, x_, base(), items, 0, false, Z_STILL, 1u << 1);
    next(16);
    label("a la derecha");
    gui(0).modes(ui_.mono_sm, x_ + std::min(w_, 420.0f), base(), items, 2, true, Z_STILL);
    next(16);
  }

  void page_progress() {
    const float w = std::min(w_, 420.0f);
    label("probalo (arrastrá)");
    gui(hover_).progress(x_, y_ + 6, w, 4, progress_);
    zones_.add(Rect{(int)x_, (int)y_ - 2, (int)w, 20}, Z_PROGRESS);
    next(16);
    const std::pair<const char*, float> ps[] = {{"0", 0}, {"0.001", 0.001f}, {"0.5", 0.5f}, {"1", 1}, {"1.5 (se pasa)", 1.5f}};
    for (const auto& [name, p] : ps) {
      label(name);
      gui(0).progress(x_, y_ + 6, w, 4, p);
      next(16);
    }
    label("de 10 de alto");
    gui(0).progress(x_, y_ + 3, w, 10, 0.54f);
    next(16);
  }

  void rich_row(const char* name, float w, float indent, int a, int b, int hover_link, bool live) {
    label(name);
    RichLayout lay = layout_rich(rich_, ui_.body_lg, w, indent);
    RichDraw d;
    d.theme = &th();
    d.sel_a = a;
    d.sel_b = b;
    d.hover_link = hover_link;
    draw_rich(cv_, rich_, lay, x_, y_, d);
    if (live) {
      zones_.add(Rect{(int)x_, (int)y_, (int)std::ceil(w), (int)std::ceil(lay.height)}, Z_RICH);
      rich_x_ = x_;
      rich_y_ = y_;
      rich_lay_ = lay;
    }
    next(lay.height);
  }
  void page_rich() {
    const float w = std::min(w_, 560.0f);
    rich_row("probalo", w, 0, std::min(sel_a_, sel_b_), std::max(sel_a_, sel_b_), hover_link_, true);
    rich_row("seleccionado", w, 0, 8, 60, -1, false);
    rich_row("mouse en el link", w, 0, 0, 0, 0, false);
    rich_row("angosto", std::min(w_, 220.0f), 0, 0, 0, -1, false);
    rich_row("indent = 40", w, 40, 0, 0, -1, false);
  }

  void page_images() {
    const Image& img = ui_.no_cover96;
    label("radius 0 / 8 / 48");
    int x = (int)x_, y = (int)y_;
    for (int r : {0, 8, 48}) {
      cv_.draw_image(img, x, y, r);
      x += 112;
    }
    next(96);
    label("opacidad 1 / 0.6 / 0.3");
    x = (int)x_, y = (int)y_;
    for (float op : {1.0f, 0.6f, 0.3f}) {
      cv_.draw_image(img, x, y, 8, op);
      x += 112;
    }
    next(96);
    label("draw_disc, girando");
    for (int i = 0; i < 4; ++i) cv_.draw_disc(img, x_ + 48 + i * 112, y_ + 48, i * 0.785398f);
    next(96);
    label("image_scale 64/32/16");
    x = (int)x_, y = (int)y_;
    for (int s : {64, 32, 16}) {
      cv_.draw_image(image_scale(img, s, s), x, y);
      x += s + 16;
    }
    next(64);
    label("con transparencia");
    cv_.draw_image(ui_.avatar, (int)x_, (int)y_);
    cv_.fill_rect(Rect{(int)x_ + 48, (int)y_, 32, 32}, th().accent);
    cv_.draw_image(ui_.avatar, (int)x_ + 48, (int)y_);
    next(32);
    label("placeholder_cover");
    cv_.draw_image(ui_.cover42, (int)x_, (int)y_);
    next(42);
  }

  void page_shapes() {
    const Theme& t = th();
    auto box = [&](int i, int h = 48) { return Rect{(int)x_ + i * 112, (int)y_, 96, h}; };
    label("fill_rect 1/0.6/0.3");
    for (int i = 0; i < 3; ++i) cv_.fill_rect(box(i), t.accent, i == 0 ? 1.0f : i == 1 ? 0.6f : 0.3f);
    next(48);
    label("fill_round_rect");
    cv_.fill_round_rect(box(0), 4, t.raised);
    cv_.fill_round_rect(box(1), 12, t.raised);
    cv_.fill_round_rect(box(2), 24, t.raised);
    cv_.fill_round_rect(box(3), 16, 16, 16, 2, t.raised);
    next(48);
    label("stroke_round_rect");
    cv_.stroke_round_rect(box(0), 0, t.line);
    cv_.stroke_round_rect(box(1), 12, t.accent);
    cv_.stroke_round_rect(box(2), 24, t.accent, 2);
    cv_.stroke_round_rect(box(3), 16, 16, 16, 2, t.text2);
    next(48);
    label("fill_ring");
    cv_.fill_ring(x_ + 24, y_ + 24, 0, 24, t.accent);
    cv_.fill_ring(x_ + 136, y_ + 24, 12, 24, t.accent);
    cv_.fill_ring(x_ + 248, y_ + 24, 22.5f, 24, t.text2);
    next(48);
    label("push_clip");
    Rect c = box(0);
    cv_.push_clip(c);
    cv_.fill_ring((float)c.right(), (float)c.bottom(), 0, 60, t.accent);
    cv_.pop_clip();
    cv_.stroke_round_rect(c, 0, t.line);
    next(48);
    label("hline / vline");
    gui(0).hline((int)x_, (int)y_ + 8, 96, t.line);
    gui(0).vline((int)x_ + 112, (int)y_, 16, t.line);
    next(16);
  }

  void note(const char* s) {
    RichText r;
    r.append(s, ui_.body_sm, InkRole::Text2);
    RichLayout lay = layout_rich(r, ui_.body_sm, w_);
    RichDraw d;
    d.theme = &th();
    draw_rich(cv_, r, lay, x_, y_, d);
    next(lay.height);
  }

  // --- Entrada ----------------------------------------------------------------

  void scroll_by(int d) { scroll_ = std::max(0, std::min(scroll_ + d, content_h_ - view_h_)); }

  void go(int p) {
    page_ = p;
    scroll_ = focus_ = 0;
    hover_link_ = -1;
    sel_a_ = sel_b_ = 0;
    log_ = page_name(p);
  }

  // Dónde está el mouse adentro de un campo (los campos se dibujan desde la esquina de su zona, salvo si
  // está scrolleado a medias: por eso se guarda cuánto se recortó arriba).
  bool in_field(int z, int x, int y, float& lx, float& ly) {
    const Zone* zn = zones_.find(z);
    if (!zn) return false;
    const float full = std::ceil(fields_[z - Z_FIELD].height());
    const float cut = zn->r.y == 0 ? full - zn->r.h : 0;
    lx = (float)(x - zn->r.x);
    ly = (float)(y - zn->r.y) + cut;
    return true;
  }

  void progress_at(int x) {
    if (const Zone* z = zones_.find(Z_PROGRESS)) {
      progress_ = std::min(1.0f, std::max(0.0f, (float)(x - z->r.x) / z->r.w));
      char s[48];
      std::snprintf(s, sizeof s, "progress: %.2f", progress_);
      log_ = s;
    }
  }

  static bool is_field(int z) { return z >= Z_FIELD && z < Z_FIELD + F_COUNT; }

  void mouse_move(const WinEvent& e) {
    float lx, ly;
    if (is_field(drag_) && in_field(drag_, e.x, e.y, lx, ly)) fields_[drag_ - Z_FIELD].mouse_drag(lx, ly);
    if (drag_ == Z_PROGRESS) progress_at(e.x);
    if (drag_ == Z_RICH) sel_b_ = rich_lay_.hit(e.x - rich_x_, e.y - rich_y_);
    hover_ = zones_.hit(e.x, e.y);
    hover_link_ = hover_ == Z_RICH ? link_at(e.x, e.y) : -1;
    bool hand = hover_link_ >= 0 || (hover_ && hover_ < Z_STILL && !is_field(hover_) && hover_ != Z_RICH);
    window_set_cursor(hand ? CURSOR_HAND : is_field(hover_) || hover_ == Z_RICH ? CURSOR_IBEAM : CURSOR_ARROW);
  }

  int link_at(int x, int y) const {
    int c = rich_lay_.char_at(x - rich_x_, y - rich_y_);
    return c < 0 ? -1 : rich_.run_at(c).link;
  }

  int count_clicks(const WinEvent& e) {
    // Los seguidos en el mismo lugar: 2 elige la palabra y 3 el párrafo.
    bool same = std::abs(e.x - click_x_) < 4 && std::abs(e.y - click_y_) < 4 && now_ms() - click_t_ < 450;
    clicks_ = same ? clicks_ % 3 + 1 : 1;
    click_x_ = e.x;
    click_y_ = e.y;
    click_t_ = now_ms();
    return clicks_;
  }
  static double now_ms();

  void mouse_down(const WinEvent& e) {
    int z = zones_.hit(e.x, e.y);
    int clicks = count_clicks(e);
    focus_ = 0;
    pressed_ = z;
    drag_ = z;
    if (is_field(z)) {
      float lx, ly;
      focus_ = z;
      caret_on_ = true;
      if (in_field(z, e.x, e.y, lx, ly)) fields_[z - Z_FIELD].mouse_down(lx, ly, clicks, e.mods & KMOD_SHIFT);
    } else if (z == Z_PROGRESS) {
      progress_at(e.x);
    } else if (z == Z_RICH) {
      focus_ = Z_RICH;
      int c = rich_lay_.hit(e.x - rich_x_, e.y - rich_y_);
      sel_a_ = sel_b_ = c;
      if (clicks == 2) word_range(rich_lay_, c, sel_a_, sel_b_);
      if (clicks == 3) para_range(rich_lay_, c, sel_a_, sel_b_);
      if (clicks > 1) drag_ = 0;
    } else {
      drag_ = 0;
    }
  }

  void mouse_up(const WinEvent& e) {
    drag_ = 0;
    int z = zones_.hit(e.x, e.y);
    if (z != pressed_) return;
    if (z >= Z_NAV && z < Z_NAV + kPages) {
      go(z - Z_NAV);
    } else if (z > Z_ACTION && z < Z_MODES) {
      log_ = "action: clic en la zona " + std::to_string(z) + " (van " + std::to_string(++count_) + ")";
    } else if (z >= Z_MODES && z < Z_PROGRESS) {
      mode_ = z - Z_MODES;
      log_ = "modes: elegida la " + std::to_string(mode_);
    } else if (z == Z_RICH && sel_a_ == sel_b_) {
      int l = link_at(e.x, e.y);
      if (l >= 0) log_ = "link: " + rich_.links[l];
    }
  }

  void key(const WinEvent& e) {
    caret_on_ = true;
    // Tab / Shift+Tab: the next / previous field or button on the page; a field comes with its text selected.
    if (e.key == KEY_TAB) {
      if (int z = zones_.next_stop(focus_, (e.mods & KMOD_SHIFT) != 0)) {
        focus_ = z;
        if (TextEdit* f = focused()) f->select_all();
      }
      return;
    }
    if (TextEdit* f = focused()) {
      edited(f->key(e.key, e.mods));
      return;
    }
    if (focus_ == Z_RICH && (e.mods & KMOD_CTRL)) {
      if (e.key == KEY_A) sel_a_ = 0, sel_b_ = rich_.chars;
      if (e.key == KEY_C && sel_a_ != sel_b_) {
        clipboard_set(rich_lay_.slice(rich_.text, std::min(sel_a_, sel_b_), std::max(sel_a_, sel_b_)));
        log_ = "copiado";
      }
      return;
    }
    switch (e.key) {
      case KEY_UP: go((page_ + kPages - 1) % kPages); break;
      case KEY_DOWN: go((page_ + 1) % kPages); break;
      case KEY_PGUP: scroll_by(-view_h_ / 2); break;
      case KEY_PGDN: scroll_by(view_h_ / 2); break;
      case KEY_HOME: scroll_by(-content_h_); break;
      case KEY_END: scroll_by(content_h_); break;
      default: break;
    }
  }

  void edited(EditAction a) {
    static const char* const names[] = {"None", "Changed", "Moved", "Submit", "Cancel",
                                        "Copy", "Cut", "PasteRequest", "HistoryPrev", "HistoryNext"};
    TextEdit* f = focused();
    if (!f) return;
    if (a != EditAction::None) log_ = std::string("field: ") + names[(int)a] + "  \"" + f->text() + "\"";
    if (a == EditAction::Copy || a == EditAction::Cut) clipboard_set(f->selected_text());
    if (a == EditAction::Cut) f->key(KEY_DELETE, 0);
    if (a == EditAction::PasteRequest) clipboard_request();
    if (a == EditAction::Cancel) focus_ = 0;
  }

 public:
  void set_shot(bool on) { shot_ = on; }

 private:
  Ui ui_;
  Canvas cv_;
  Zones zones_;
  TextEdit fields_[F_COUNT];
  RichText rich_;
  RichLayout rich_lay_;
  float rich_x_ = 0, rich_y_ = 0;
  int sel_a_ = 0, sel_b_ = 0, hover_link_ = -1;
  std::string log_ = "flechas o clic: cambiar de widget";
  int page_ = 0, hover_ = 0, focus_ = 0, pressed_ = 0, drag_ = 0, scroll_ = 0;
  int content_h_ = 0, view_h_ = 0;
  float left_ = 0, x_ = 0, y_ = 0, w_ = 0;
  bool caret_on_ = true, shot_ = false, dark_ = false;
  int mode_ = 0, count_ = 0;
  float progress_ = 0.54f;
  int click_x_ = -9, click_y_ = -9, clicks_ = 0;
  double click_t_ = -1e9;
};

std::vector<unsigned char> rgb_of(const Canvas& cv) {
  std::vector<unsigned char> out((size_t)cv.width() * cv.height() * 3);
  for (size_t i = 0; i < out.size() / 3; ++i) {
    uint32_t p = cv.pixels()[i];
    out[i * 3] = color_r(p), out[i * 3 + 1] = color_g(p), out[i * 3 + 2] = color_b(p);
  }
  return out;
}

int shots(Demo& demo, const std::string& dir, bool check) {
  font_system_fallback(false);  // que no dependa de las fuentes de la máquina
  demo.set_shot(true);
  if (!check && !make_dirs(dir)) {
    std::fprintf(stderr, "no se puede crear %s\n", dir.c_str());
    return 1;
  }
  int bad = 0;
  for (int p = 0; p < Demo::kPages; ++p) {
    const Canvas& cv = demo.still(p);
    const std::string file = join_path(dir, std::string(Demo::page_file(p)) + ".png");
    const std::vector<unsigned char> now = rgb_of(cv);
    if (!check) {
      bool ok = stbi_write_png(file.c_str(), cv.width(), cv.height(), 3, now.data(), cv.width() * 3) != 0;
      std::printf("%s %s\n", ok ? "ok" : "FALLÓ", file.c_str());
      bad += !ok;
      continue;
    }
    std::string bytes;
    Image old;
    if (read_file(file, bytes)) old = image_decode((const unsigned char*)bytes.data(), bytes.size());
    if (old.empty()) {
      std::printf("falta      %s\n", file.c_str());
      ++bad;
    } else if (old.w != cv.width() || old.h != cv.height()) {
      std::printf("cambió     %s: era %dx%d y es %dx%d\n", file.c_str(), old.w, old.h, cv.width(), cv.height());
      ++bad;
    } else {
      size_t diff = 0;
      for (size_t i = 0; i < now.size() / 3; ++i) diff += !std::equal(&now[i * 3], &now[i * 3] + 3, &old.rgba[i * 4]);
      if (diff) std::printf("cambió     %s: %u píxeles\n", file.c_str(), (unsigned)diff);
      else std::printf("igual      %s\n", file.c_str());
      bad += diff != 0;
    }
  }
  return bad ? 1 : 0;
}

int run(int argc, char** argv) {
  static Demo demo;
  if (!demo.init()) return 3;
  std::vector<std::string> args = utf8_args(argc, argv);
  if (args.size() == 3 && (args[1] == "--png" || args[1] == "--check")) return shots(demo, args[2], args[1] == "--check");
  if (args.size() > 1) {
    std::fprintf(stderr, "gui-demo [--png CARPETA | --check CARPETA]\n");
    return 2;
  }
  WindowSpec spec;
  spec.w = 1000;
  spec.h = 700;
  spec.min_w = 700;
  spec.min_h = 400;
  spec.title = "gui-demo";
  spec.app_id = "gui-demo";
  std::string err;
  int rc = window_run(&demo, spec, &err);
  if (!err.empty()) std::fprintf(stderr, "gui-demo: %s\n", err.c_str());
  return rc;
}

}  // namespace

#ifdef _WIN32
#include <windows.h>
double Demo::now_ms() { return (double)GetTickCount(); }
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return run(__argc, __argv); }
#else
#include <time.h>
double Demo::now_ms() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
int main(int argc, char** argv) { return run(argc, argv); }
#endif
