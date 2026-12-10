#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "gui/canvas.h"
#include "gui/font.h"

// Estilo tipográfico: fuente + tamaño + interlineado, como los tokens del mock (body-lg, mono-sm, etc.).
struct TextStyle {
  Font* font = nullptr;
  float size = 14;
  float line_height = 21;
};

// Opciones de dibujo comunes.
struct Ink {
  Color color = 0;
  float opacity = 1.0f;
  const uint8_t* lut = nullptr;  // gamma del texto (la pone el tema)
};

float text_width(const TextStyle& st, std::string_view s);

// Dibuja una línea de texto con la línea base en `baseline`. Devuelve el ancho dibujado.
float draw_text(Canvas& cv, const TextStyle& st, float x, float baseline, std::string_view s, const Ink& ink);

// Línea base de un texto de estilo `st` centrado en una caja de línea que empieza en `line_top`
// y mide `line_height` (como CSS: medio interlineado arriba y abajo).
float baseline_for(const TextStyle& st, float line_top, float line_height);
inline float baseline_for(const TextStyle& st, float line_top) {
  return baseline_for(st, line_top, st.line_height);
}

// Recorta con "…" para que entre en `max_w`.
std::string ellipsize(const TextStyle& st, std::string_view s, float max_w);
// Igual pero corta en el medio: "C:Musica…-tema.mp3" (para rutas, que importan por las puntas).
std::string ellipsize_middle(const TextStyle& st, std::string_view s, float max_w);

// Avance del carácter "0" (la unidad `ch` de CSS).
float ch_width(const TextStyle& st);

// --- Párrafos con tramos de distinto estilo ---------------------------------
// Versión mínima para la fase 1: corte de línea por palabras, espacios colapsados como en HTML.
// El motor completo (selección, links, edición) es de la fase 2.
struct Span {
  TextStyle style;
  Ink ink;
  std::string text;
  float margin_right = 0;  // espacio fijo después del tramo (el mr-2 del ">" del chat)
};

struct ParagraphLayout {
  struct Piece {
    int span;
    std::string text;
    float x;  // relativo al inicio de la línea
  };
  struct Line {
    std::vector<Piece> pieces;
    float width = 0;
  };
  std::vector<Line> lines;
  float line_height = 0;
  float height() const { return lines.size() * line_height; }
};

// El interlineado y la línea base salen de `base` (el estilo del párrafo, como en CSS).
ParagraphLayout layout_paragraph(const std::vector<Span>& spans, const TextStyle& base, float max_w);
void draw_paragraph(Canvas& cv, const std::vector<Span>& spans, const TextStyle& base, const ParagraphLayout& lay,
                    float x, float y);
