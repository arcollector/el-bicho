#pragma once
#include <cstdint>
#include <vector>

// Color 0xRRGGBB (sin alfa). La transparencia se pasa aparte como opacidad 0..1.
using Color = uint32_t;

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  Rect intersect(const Rect& o) const;
};

// Imagen RGBA en memoria (8 bits por canal, alfa sin premultiplicar).
struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
  bool empty() const { return w == 0 || h == 0; }
};

// Buffer de píxeles donde se dibuja toda la ventana.
// Formato de cada píxel: 0x00RRGGBB, que es lo que esperan GDI (DIB de 32 bits) y X11 (ZPixmap de 24/32).
class Canvas {
 public:
  void resize(int w, int h);
  int width() const { return w_; }
  int height() const { return h_; }
  const uint32_t* pixels() const { return px_.data(); }
  uint32_t* pixels() { return px_.data(); }

  // Recorte: todo lo que se dibuja queda dentro del rectángulo de arriba de la pila.
  void push_clip(const Rect& r);
  void pop_clip();
  const Rect& clip() const { return clip_.back(); }

  void clear(Color c);
  void fill_rect(const Rect& r, Color c, float opacity = 1.0f);
  // Mezcla una máscara de cobertura (0..255) con un color. La usan el texto y los íconos.
  // `lut` (opcional, 256 entradas) corrige la cobertura antes de mezclar: es la "gamma" del texto.
  void blend_mask(int x, int y, const uint8_t* mask, int mw, int mh, int stride, Color c, float opacity,
                  const uint8_t* lut = nullptr);
  // Dibuja una imagen ya escalada a su tamaño final, con esquinas redondeadas opcionales.
  void draw_image(const Image& img, int x, int y, int radius = 0, float opacity = 1.0f);
  // La imagen recortada en un círculo (su diámetro es el ancho de la imagen), centrada en (cx, cy) y girada
  // `angle` radianes en el sentido del reloj. Muestreo bilineal, borde con antialiasing.
  void draw_disc(const Image& img, float cx, float cy, float angle, float opacity = 1.0f);
  // Anillo entre los radios r_in y r_out (r_in = 0: círculo lleno), con antialiasing.
  void fill_ring(float cx, float cy, float r_in, float r_out, Color c, float opacity = 1.0f);
  // Rectángulo con las esquinas redondeadas, con antialiasing. Radios: arriba a la izquierda, arriba a la
  // derecha, abajo a la derecha y abajo a la izquierda.
  void fill_round_rect(const Rect& r, float tl, float tr, float br, float bl, Color c, float opacity = 1.0f);
  void fill_round_rect(const Rect& r, float radius, Color c, float opacity = 1.0f) {
    fill_round_rect(r, radius, radius, radius, radius, c, opacity);
  }
  // Solo el borde (de `width` px, por dentro), con las mismas esquinas.
  void stroke_round_rect(const Rect& r, float tl, float tr, float br, float bl, Color c, float width = 1.0f,
                         float opacity = 1.0f);
  void stroke_round_rect(const Rect& r, float radius, Color c, float width = 1.0f, float opacity = 1.0f) {
    stroke_round_rect(r, radius, radius, radius, radius, c, width, opacity);
  }

 private:
  int w_ = 0, h_ = 0;
  std::vector<uint32_t> px_;
  std::vector<Rect> clip_;
};

inline uint8_t color_r(Color c) { return (c >> 16) & 0xFF; }
inline uint8_t color_g(Color c) { return (c >> 8) & 0xFF; }
inline uint8_t color_b(Color c) { return c & 0xFF; }
