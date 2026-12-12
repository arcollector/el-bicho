#pragma once
// Markup mínimo de las respuestas del bicho, convertido a RichText:
//   **negrita**   `mono`   [texto](https://...)   [texto](bicho:...)   {acento|texto}
//   {gris|...} {error|...} {texto|...}   \* escapa el carácter siguiente.
// Las URLs sueltas (http:// o https://) se vuelven links solas.
// Lo que no cierra bien se muestra tal cual: nunca se pierde texto.
#include <string_view>

#include "gui/rich_text.h"

struct MarkupStyles {
  TextStyle normal, bold, mono;
  InkRole role = InkRole::Text;  // color por defecto
  bool bold_accent = false;      // la negrita va en el color de acento (las respuestas del bicho)
};

void markup_append(RichText& out, std::string_view src, const MarkupStyles& st);

// Texto plano, sin interpretar nada.
inline void plain_append(RichText& out, std::string_view src, const TextStyle& st, InkRole role = InkRole::Text) {
  out.append(src, st, role);
}
