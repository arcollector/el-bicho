#pragma once
// La conversación de un chat: mensajes del usuario, respuestas del bicho y listas de temas.
// Se puede seleccionar con el mouse de un mensaje a otro, copiar, y clickear links.
#include <cstdint>
#include <string>
#include <vector>

#include "ui/rich_text.h"

class Ui;

// Un tema de una lista del chat, con lo necesario para mandarlo al reproductor.
struct MsgTrack {
  std::string path, title;  // title: "Artista - Tema" para la lista .m3u8
  int duration_s = 0;
};

struct Message {
  enum Kind { User, Bicho, Tracks } kind = Bicho;
  std::string src;                  // User: texto plano. Bicho: markup (ver markup.h)
  std::vector<std::string> tracks;  // Tracks: una línea por tema
  int mode = 0;                     // Tracks: 0 = reemplazar lista, 1 = encolar
  std::vector<MsgTrack> play;       // Tracks: los archivos (puede haber más que líneas mostradas)
  int64_t db_id = 0;                // fila en messages (0 = no guardado)

  // Calculado por Conversation::layout.
  RichText rich;
  RichLayout lay;
  float y = 0, h = 0;      // posición dentro del contenido
  float text_h = 0;        // alto del texto (en Tracks, sin la fila de modos)
};

// Posición de texto en la conversación: mensaje + carácter.
struct ConvoPos {
  int msg = 0, ch = 0;
  bool operator<(const ConvoPos& o) const { return msg < o.msg || (msg == o.msg && ch < o.ch); }
  bool operator==(const ConvoPos& o) const { return msg == o.msg && ch == o.ch; }
  bool operator!=(const ConvoPos& o) const { return !(*this == o); }
};

class Conversation {
 public:
  std::vector<Message> msgs;
  float scroll = 0;          // píxeles desde arriba
  ConvoPos anchor, caret;    // selección [min, max)
  int hover_msg = -1, hover_link = -1;

  void add(Message m);       // agrega y marca para recalcular (si estaba abajo, sigue abajo)
  void clear();
  void remove(int i);        // saca un mensaje (el "pensando…" cuando llega la respuesta)

  // Recalcula el corte de línea si cambió el ancho o los mensajes.
  void layout(const Ui& ui, float width);
  float content_height() const { return content_h_; }
  void set_view_height(float h);
  float view_height() const { return view_h_; }
  void scroll_by(float dy);
  void scroll_to_bottom();
  bool at_bottom() const { return scroll >= content_h_ - view_h_ - 1; }

  // (x, y) relativos al borde de arriba a la izquierda del contenido visible.
  ConvoPos hit(float x, float y) const;
  // Link bajo el punto: devuelve la URL (vacía si no hay) y deja hover_msg/hover_link.
  std::string link_at(float x, float y, int* msg = nullptr, int* link = nullptr) const;
  // Modos "reemplazar / encolar": zonas en coordenadas del contenido visible.
  bool text_at(float x, float y) const;  // hay texto ahí (para el cursor en forma de I)

  void mouse_down(float x, float y, int clicks, bool shift);
  void mouse_drag(float x, float y);
  void select_all();
  bool has_selection() const { return anchor != caret; }
  std::string selected_text() const;

  // Dibuja en `view` (en píxeles de la ventana). `zone_base` + 2*msg + item: zonas de los modos.
  void draw(Canvas& cv, Ui& ui, const Theme& th, const Rect& view, int hover_zone, int zone_base) const;

 private:
  void clamp_scroll();
  float width_ = -1;
  bool dirty_ = true;
  float content_h_ = 0, view_h_ = 0;
  int drag_mode_ = 0;
  ConvoPos drag_a_, drag_b_;
};
