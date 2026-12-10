#pragma once
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

// Glifo ya rasterizado, en coordenadas relativas al punto de la línea base.
struct Glyph {
  int x0 = 0, y0 = 0, w = 0, h = 0;
  std::vector<uint8_t> bmp;
};

// Una fuente TrueType (un archivo, un peso) dibujada con stb_truetype.
// Los tamaños son en píxeles de "em", como el font-size de CSS.
class Font {
 public:
  Font();
  ~Font();
  // Los bytes del .ttf tienen que seguir vivos mientras se use la fuente. `index`: la cara, en un .ttc.
  bool load(const unsigned char* ttf, int index = 0);

  // Fuente a la que se recurre si esta no tiene un carácter.
  void set_fallback(Font* f) { fallback_ = f; }

  float ascent(float px) const;   // positivo, hacia arriba
  float descent(float px) const;  // positivo, hacia abajo
  bool has(uint32_t cp) const;

  // Avance horizontal y ajuste de kerning entre dos caracteres.
  float advance(uint32_t cp, float px) const;
  float kern(uint32_t a, uint32_t b, float px) const;

  // Glifo de `cp` con desplazamiento subpíxel `subx` (0..3, en cuartos de píxel).
  const Glyph& glyph(uint32_t cp, float px, int subx);

  // La fuente que de verdad dibuja `cp`: esta, alguna de reserva o, si ninguna lo tiene, una del sistema.
  Font* resolve(uint32_t cp);

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
  Font* fallback_ = nullptr;
};

// Fuentes del sistema como último recurso (coreano, japonés, chino, símbolos): Windows las busca en su
// lista de respaldo, Linux en sus carpetas de fuentes. Se cargan recién cuando aparece un carácter que
// ninguna fuente del programa tiene. Apagado, el dibujo no depende de la máquina (para las pruebas).
void font_system_fallback(bool on);
Font* font_system_find(uint32_t cp);

// Decodifica un carácter UTF-8 desde s[i] y avanza i. Bytes inválidos se devuelven como U+FFFD.
uint32_t utf8_next(const char* s, size_t n, size_t& i);
