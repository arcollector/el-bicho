#pragma once
// Los widgets: cada uno se dibuja en el cuadro y deja su zona clickeable. El programa guarda su
// propio estado (qué opción está elegida, qué campo tiene el foco) y le dice a cada widget cómo
// dibujarse; con la zona que quedó bajo el mouse sabe qué se clickeó. Nada de esto sabe del bicho:
// los colores llegan en un Theme, las fuentes en TextStyle y los íconos como códigos de carácter.
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "gui/canvas.h"
#include "gui/text.h"
#include "gui/textedit.h"
#include "gui/theme.h"

// Una zona clickeable del último cuadro. `id` lo elige el programa (0 = ninguna).
struct Zone {
  Rect r;
  int id;
};

class Zones {
 public:
  void clear() {
    list_.clear();
    stops_.clear();
  }
  void add(const Rect& r, int id) { list_.push_back({r, id}); }
  // A text field or a button: a zone, and also a stop for Tab. The stops are kept whole, also the ones
  // clip() drops (one scrolled out of view is still reached with Tab).
  void add_stop(const Rect& r, int id) {
    add(r, id);
    stops_.push_back({r, id});
  }
  size_t stop_count() const { return stops_.size(); }
  // La zona en (x, y): la última agregada está arriba. 0 si no hay ninguna.
  int hit(int x, int y) const;
  const Zone* find(int id) const;
  const std::vector<Zone>& all() const { return list_; }
  size_t size() const { return list_.size(); }
  // Lo que se scrollea: las zonas desde `from` se recortan a la vista (arriba y abajo) y las que
  // quedaron afuera se sacan, así no se clickea lo que no se ve.
  void clip(size_t from, const Rect& view);

  // Tab / Shift+Tab: the stop after (or before) `current` in the order they were drawn, going round at
  // the ends; from none (or one not in the list), the first (or the last). Only stops [from, to) of the
  // ones drawn (one part of the window), and only the ones `ok` takes, if given. 0 if there is none.
  int next_stop(int current, bool back, size_t from = 0, size_t to = (size_t)-1,
                const std::function<bool(int)>& ok = nullptr) const;
  // Where a stop was drawn, whole (not clipped). nullptr if it was not drawn.
  const Zone* stop(int id) const;

 private:
  std::vector<Zone> list_;
  std::vector<Zone> stops_;
};

// How much to move a scroll offset (positive: further down) so that `r` shows inside `view`, with
// `margin` to spare. 0 if it already shows.
float scroll_to_show(const Rect& r, const Rect& view, float margin);

// Lo que hace falta para dibujar un cuadro: dónde, con qué colores, dónde anotar las zonas y cuál
// está bajo el mouse.
struct Gui {
  Canvas& cv;
  const Theme& th;
  Zones& zones;
  int hover = 0;
  int focus = 0;  // the stop that has the keyboard (Tab): a button draws a ring around it

  // A button's zone, also a Tab stop; with the keyboard on it, the ring around it.
  void button_zone(const Rect& r, int zone);

  Ink ink(Color c, float op = 1.0f) const { return Ink{c, op, th.text_lut}; }

  // Texto en una caja de línea que empieza en `top`. Devuelve el ancho.
  float text(const TextStyle& s, float x, float top, std::string_view t, Color c, float op = 1.0f);
  // Texto ASCII en mayúsculas con espacio extra entre letras. Devuelve el ancho.
  float tracked(const TextStyle& s, float x, float top, std::string_view t, float spacing, Color c);

  void hline(int x, int y, int w, Color c) { cv.fill_rect(Rect{x, y, w, 1}, c); }
  void vline(int x, int y, int h, Color c) { cv.fill_rect(Rect{x, y, 1, h}, c); }

  // Un ícono (un carácter de una fuente de íconos) centrado en una caja.
  void icon_centered(uint32_t cp, const TextStyle& s, const Rect& box, Color c, float op = 1.0f);
  // Un ícono en una caja de 1em x 1em con la esquina de arriba a la izquierda en (x, y).
  void icon(uint32_t cp, const TextStyle& s, float x, float y, Color c, float op = 1.0f);

  // Opciones "a / b / c": la elegida en acento y subrayada. Si `align_right`, `x` es el borde derecho.
  // Cada opción deja la zona zone_base + i. Devuelve el ancho total. Las de `off` (bit i = opción i)
  // van grisadas y sin zona: no se pueden elegir.
  float modes(const TextStyle& s, float x, float baseline, const std::vector<std::string>& items, int active,
              bool align_right, int zone_base, uint32_t off = 0);

  // Campo de texto en (x, top) de ancho w, con su zona.
  void field(TextEdit& f, int zone, float x, float top, float w, bool focused, bool caret_on);

  // Botón de texto alineado a la derecha en (right, top): "✓ texto ⟳". `lead` (en acento) y `trail`
  // (en gris) son íconos opcionales (0 = sin ícono). Con `zone` 0 es solo un rótulo: no se clickea.
  // Con `color`, el texto va siempre de ese color (por ejemplo, el de error). Devuelve el ancho.
  float action(const TextStyle& label, const TextStyle& icons, float right, float top, std::string_view t,
               uint32_t lead, uint32_t trail, int zone, const Color* color = nullptr);

  // Barra de progreso (p de 0 a 1).
  void progress(float x, float y, float w, float h, float p);
};
