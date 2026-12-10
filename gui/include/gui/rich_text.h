#pragma once
// Texto con formato mezclado dentro de un mismo párrafo (negritas, mono, colores, links),
// con corte de línea, hit-test, caret y selección. Lo usan la conversación y los campos editables.
//
// Todo se indexa por carácter (punto de código), no por byte: el carácter i del texto es la
// posición i del layout. `RichLayout::byte` traduce a bytes del UTF-8 cuando hace falta.
#include <string>
#include <string_view>
#include <vector>

#include "gui/canvas.h"
#include "gui/text.h"
#include "gui/theme.h"

// Color por rol del tema, así el mismo texto sirve en claro y en oscuro.
enum class InkRole : uint8_t { Text, Text2, Accent, Error, Line };
Color ink_color(const Theme& th, InkRole r);

struct RichRun {
  int end = 0;  // índice de carácter donde termina (exclusivo); empieza donde termina el anterior
  TextStyle style;
  InkRole role = InkRole::Text;
  int link = -1;  // índice en RichText::links, o -1
};

struct RichText {
  std::string text;               // UTF-8
  std::vector<RichRun> runs;      // contiguos, cubren todo el texto
  std::vector<std::string> links; // destino de cada link ("https://...", "bicho:...")
  int chars = 0;                  // cantidad de caracteres

  void clear() { text.clear(); runs.clear(); links.clear(); chars = 0; }
  // Agrega texto con un estilo. Si coincide con el tramo anterior, lo extiende.
  void append(std::string_view s, const TextStyle& st, InkRole role = InkRole::Text, int link = -1);
  int add_link(std::string url) { links.push_back(std::move(url)); return (int)links.size() - 1; }
  const RichRun& run_at(int ch) const;  // tramo del carácter `ch`
};

struct RichLayout {
  struct Line {
    int first = 0, last = 0;  // caracteres [first, last); incluye espacios finales y el '\n'
    float top = 0, height = 0, baseline = 0;
    float width = 0;          // sin contar los espacios finales
  };
  std::vector<float> x;       // por carácter: posición relativa al borde izquierdo
  std::vector<float> adv;     // por carácter: avance (0 para '\n')
  std::vector<int> line_of;   // por carácter: línea
  std::vector<uint32_t> byte; // por carácter, más uno al final: offset en bytes
  std::vector<uint32_t> cps;  // por carácter: el punto de código
  std::vector<Line> lines;
  float width = 0, height = 0;
  float max_w = 0;
  float indent = 0;

  int chars() const { return (int)x.size(); }
  // Carácter más cercano a (px, py) para poner el caret: 0..chars().
  int hit(float px, float py) const;
  // Carácter bajo (px, py), o -1 si no hay texto ahí (para links).
  int char_at(float px, float py) const;
  // Posición del caret antes del carácter `i` (i == chars() es el final).
  void caret(int i, float& cx, int& line) const;
  // Rectángulos de la selección [a, b) relativos al origen del layout.
  std::vector<Rect> selection_rects(int a, int b, float origin_x, float origin_y) const;
  // Subcadena UTF-8 de los caracteres [a, b).
  std::string slice(const std::string& text, int a, int b) const;
};

// Corte de línea tipo `white-space: pre-wrap`: se respetan los espacios y los '\n';
// se corta después de un espacio, y una palabra más larga que el ancho se parte.
// `base` da el interlineado mínimo y la línea base de cada línea (como el estilo del párrafo en CSS).
// `indent`: la primera línea empieza más a la derecha (lo que va antes se dibuja aparte).
RichLayout layout_rich(const RichText& t, const TextStyle& base, float max_w, float indent = 0);

struct RichDraw {
  const Theme* theme = nullptr;
  int sel_a = 0, sel_b = 0;  // selección [a, b) en caracteres
  int hover_link = -1;       // link bajo el mouse: se subraya
  float opacity = 1.0f;
};
void draw_rich(Canvas& cv, const RichText& t, const RichLayout& lay, float x, float y, const RichDraw& d);

// Palabras (doble clic y Ctrl+flechas).
bool is_word_char(uint32_t cp);
void word_range(const RichLayout& lay, int i, int& a, int& b);  // palabra (o tira de espacios) en i
int prev_word(const RichLayout& lay, int i);                    // Ctrl+izquierda
int next_word(const RichLayout& lay, int i);                    // Ctrl+derecha
// Párrafo / línea lógica (entre '\n') que contiene a i, para el triple clic.
void para_range(const RichLayout& lay, int i, int& a, int& b);
