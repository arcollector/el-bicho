#pragma once
// La conversación de un chat: mensajes del usuario, respuestas del bicho y listas de temas.
// Se puede seleccionar con el mouse de un mensaje a otro, copiar, y clickear links.
#include <cstdint>
#include <string>
#include <vector>

#include "gui/rich_text.h"

class Ui;

// Un tema de una lista del chat, con lo necesario para mandarlo al reproductor.
struct MsgTrack {
  std::string path, title;  // title: "Artista - Tema" para la lista .m3u8
  int duration_s = 0;
  std::string name{}, artist{};  // para mostrarlo en dos renglones (sale del índice: no se guarda)
};

// Un botón debajo de una respuesta, con lo que ofreció el bicho ("poné Syfilis", "encolar Vader +
// Decapitated", "ver la banda"): un clic lo hace sin escribirlo. Lo propone el LLM (herramienta offer).
struct QuickAction {
  enum Kind { Play, Queue, Band } kind = Play;
  std::string label;              // como lo escribió el LLM, en el idioma del usuario
  std::string artist;             // Band: la banda (el nombre del índice)
  std::vector<MsgTrack> tracks;   // Play, Queue: los temas
  bool done = false;              // ya se clickeó: "✓ sonando en winamp" (no se guarda)
};

struct Message {
  enum Kind { User, Bicho, Tracks } kind = Bicho;
  std::string src;                  // User: texto plano. Bicho: markup (ver markup.h)
  std::vector<std::string> tracks;  // Tracks: una línea por tema
  int mode = 0;                     // Tracks: 0 = reemplazar lista, 1 = encolar
  bool own = false;                 // Tracks: la lista que arma el usuario en este chat; vale la última (puede estar vacía)
  std::vector<MsgTrack> play;       // Tracks: los archivos (puede haber más que líneas mostradas)
  int64_t db_id = 0;                // fila en messages (0 = no guardado)
  // Debajo de la última parte de cada respuesta: "ollama · qwen3 4B · hace 3 minutos".
  std::string meta;                 // con qué se contestó ("búsqueda directa" si no hubo LLM)
  int64_t time = 0;                 // cuándo (segundos Unix); 0 = sin hora
  int tokens = 0;                   // tokens que generó el LLM (0 = no hubo LLM o no los informó)
  int tokens_in = 0;                // los que leyó, sumando todas las vueltas (instrucciones, chat, resultados)
  double gen_ms = 0;                // cuánto tardó en generarlos: tokens / gen_ms = tok/s
  double total_ms = 0;              // cuánto tardó la respuesta entera, del Enter a la respuesta (0 = no se sabe)
  std::string steps;                // Bicho: las herramientas que usó y lo que devolvieron (JSON, brain_steps_json)
  std::vector<QuickAction> actions; // Bicho: los botones de abajo del texto (hasta 3)
  // User: el globo mientras pasa a texto lo que dijiste. Bicho: mientras piensa (bailando). Tres puntitos
  // y una ✕, sin texto (no se guarda).
  bool busy = false;
  double busy_ms = 0;               // cuánto hace (los puntitos titilan)
  int names_gen = 0;                // Tracks: con qué carga del índice se llenaron name y artist de `play`

  // Calculado por Conversation::layout.
  RichText rich;
  RichLayout lay;
  float y = 0, h = 0;      // posición dentro del contenido
  float text_h = 0;        // alto del texto (en Tracks, el de la pastilla)
  float foot_y = -1;       // la línea de modelo y hora, relativa a y (-1 = no lleva)
  float tx = 0, ty = 0;    // dónde empieza el texto, relativo al borde izquierdo y a y (burbuja, sangría)
  float box_w = 0;         // User: ancho de la burbuja. Tracks: de la pastilla
  bool avatar = false;     // primera parte de una respuesta: lleva la carita del bicho a la izquierda
  struct QuickBox {
    float x, y, w;         // relativos al borde izquierdo y a y; el alto es kQuickH
  };
  std::vector<QuickBox> quick;  // dónde va cada botón de `actions`
};

// El texto de un botón: lo que escribió el LLM o, ya clickeado, lo que pasó ("sonando en winamp", con el
// reproductor que se dijo con quick_set_player).
std::string quick_label(const QuickAction& a);
void quick_set_player(const std::string& name);

// "5 temas · 18:24" de una lista (sin el tiempo si no se sabe); la del usuario, "tu lista · 5 temas · 18:24".
std::string list_meta(const Message& m);
// "hace 5 segundos", "hace 12 minutos", "hace 3 horas", "ayer 23:41", "hace 3 días", "12 nov", "12 nov 2025".
// Los textos están todos acá, para traducirlos de una vez.
std::string time_ago(int64_t t, int64_t now);
// "48 tok/s", "4,8 tok/s"; vacío si no hay datos.
std::string tok_rate(int tokens, double gen_ms);
std::string tok_count(int in, int out);
// "15 s en responder", "1 min 12 s en responder"; vacío si no hay datos.
std::string answer_time(double total_ms);

// Los íconos del pie de cada respuesta: copiar la respuesta, editar el pedido y rehacerlo, borrar los dos.
// Copiar / editar / borrar van debajo de cada respuesta; copiar / volver a mandar, debajo de cada pedido.
enum FootAction { FOOT_COPY, FOOT_EDIT, FOOT_DELETE, FOOT_RESEND, FOOT_ACTIONS };

constexpr int kQuickMax = 3;  // botones por respuesta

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
  int shown_list = -1;       // la lista que está en la columna (su pastilla va en amarillo)

  void add(Message m);       // agrega y marca para recalcular (si estaba abajo, sigue abajo)
  void relayout() { dirty_ = true; }  // cambió algo que mide distinto (el texto de un botón clickeado)
  void clear();
  void remove(int i);        // saca un mensaje (el "pensando…" cuando llega la respuesta)

  // Recalcula el corte de línea si cambió el ancho o los mensajes.
  void layout(const Ui& ui, float width);
  float content_height() const { return content_h_; }
  void set_view_height(float h);
  float view_height() const { return view_h_; }
  // La hora más reciente que se muestra (para saber cada cuánto redibujar); 0 si no hay.
  int64_t newest_time() const;
  void scroll_by(float dy);
  void scroll_to_bottom();
  bool at_bottom() const { return scroll >= content_h_ - view_h_ - 1; }

  // (x, y) relativos al borde de arriba a la izquierda del contenido visible.
  ConvoPos hit(float x, float y) const;
  // Link bajo el punto: devuelve la URL (vacía si no hay) y deja hover_msg/hover_link.
  std::string link_at(float x, float y, int* msg = nullptr, int* link = nullptr) const;
  bool text_at(float x, float y) const;  // hay texto ahí (para el cursor en forma de I)

  void mouse_down(float x, float y, int clicks, bool shift);
  void mouse_drag(float x, float y);
  void select_all();
  // Para los íconos del pie: el pedido de la respuesta k (-1 si no hay), su última parte y su texto.
  int request_of(int k) const;
  int answer_end(int k) const;
  std::string answer_text(int k) const;

  bool has_selection() const { return anchor != caret; }
  std::string selected_text() const;

  // Dibuja en `view` (en píxeles de la ventana). `list_base` + msg: la pastilla de una lista;
  // `act_base` + FOOT_ACTIONS*msg + acción: los íconos del pie; `quick_base` + kQuickMax*msg + i: los botones.
  void draw(Canvas& cv, Ui& ui, const Theme& th, const Rect& view, int hover_zone, int list_base,
            int act_base, int quick_base) const;

 private:
  void clamp_scroll();
  float width_ = -1;
  bool dirty_ = true;
  float content_h_ = 0, view_h_ = 0;
  int drag_mode_ = 0;
  ConvoPos drag_a_, drag_b_;
};
