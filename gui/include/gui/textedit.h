#pragma once
// Campo de texto editable (una o varias líneas), dibujado por nosotros.
// Usa el mismo motor que la conversación (rich_text), así el caret, la selección y el
// corte de línea se comportan igual en todos lados.
#include <string>
#include <vector>

#include "gui/keys.h"
#include "gui/rich_text.h"

enum class EditAction {
  None,
  Changed,      // cambió el texto
  Moved,        // solo se movió el caret o la selección
  Submit,       // Enter (en el prompt: mandar el pedido)
  Cancel,       // Esc
  Copy,         // el que llama pone selected_text() en el portapapeles
  Cut,          // ídem, y el texto ya se borró
  PasteRequest, // el que llama pide el portapapeles y después llama a paste()
  HistoryPrev,  // flecha arriba en la primera línea (historial del prompt)
  HistoryNext,  // flecha abajo en la última línea
};

class TextEdit {
 public:
  TextStyle style;
  InkRole role = InkRole::Text;
  bool wrap = true;        // false: una línea con scroll horizontal; Enter manda
  bool multiline = true;   // Shift+Enter inserta un salto de línea
  int max_lines = 6;       // con wrap: crece hasta acá y después hace scroll
  std::string placeholder;
  std::string ghost;       // en gris después del texto, con el foco (una sugerencia: la acepta quien la usa)

  void set_text(const std::string& utf8);  // borra el historial de deshacer
  const std::string& text() const { return text_; }
  bool empty() const { return text_.empty(); }

  // Ancho disponible: hay que llamarla antes de dibujar o de mandar eventos de mouse.
  void set_width(float w);
  float width() const { return width_; }
  // Alto visible (entre 1 y max_lines líneas).
  float height() const;

  void draw(Canvas& cv, float x, float y, const Theme& th, bool focused, bool caret_on) const;

  // Entrada. Las coordenadas del mouse son relativas al (x, y) con que se dibujó.
  EditAction key(int key, int mods);
  EditAction input_char(uint32_t cp);
  EditAction paste(const std::string& utf8);
  void mouse_down(float lx, float ly, int clicks, bool shift);
  void mouse_drag(float lx, float ly);
  void select_all();

  bool has_selection() const { return caret_ != anchor_; }
  std::string selected_text() const;
  int caret() const { return caret_; }
  bool caret_at_end() const { return caret_ == lay_.chars(); }
  // Línea del caret / cantidad de líneas (para el historial del prompt).
  int caret_line() const;
  int line_count() const { return (int)lay_.lines.size(); }

 private:
  void relayout();
  void replace(int a, int b, const std::string& s, int kind);
  void move_to(int pos, bool extend);
  void ensure_visible();
  void push_undo(int kind);
  int line_move(int dir);  // posición una línea arriba/abajo, con la x "preferida"

  std::string text_;
  RichText rich_;
  RichLayout lay_;
  float width_ = 100;
  int caret_ = 0, anchor_ = 0;
  float pref_x_ = -1;           // x a mantener al subir/bajar
  float scroll_x_ = 0, scroll_y_ = 0;
  int drag_mode_ = 0;           // 1 = letras, 2 = palabras, 3 = líneas
  int drag_a_ = 0, drag_b_ = 0; // palabra/línea donde empezó el arrastre

  struct Snapshot {
    std::string text;
    int caret, anchor;
  };
  std::vector<Snapshot> undo_, redo_;
  int last_kind_ = 0;  // para agrupar: 1 = escribir letras, 2 = borrar, 0 = otro
};
