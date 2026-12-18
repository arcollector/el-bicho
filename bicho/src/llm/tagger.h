#pragma once
// Fase 7: etiquetar las bandas de la colección (géneros, país y una nota) una sola vez por banda.
//
// Por cada banda sin etiquetar:
//   1. Se busca en el volcado de Discogs (scan/discogs.h, CC0, sin internet) si hay uno: las bandas
//      nuevas se buscan ahí de una sola pasada y queda en bicho.db (tabla discogs).
//   2. El LLM, en tandas, decide con eso, los discos que tenés, sus tags y el .nfo. Si no sabe,
//      queda vacío ("Desconocido"): no inventa.
//   3. Queda en bicho.db (artists.genres / country / notes). Lo corregido a mano no se toca.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "llm/client.h"
#include "scan/db.h"
#include "os/thread.h"

// --- El LLM --------------------------------------------------------------------------------

struct TagInput {
  std::string name;
  std::vector<std::string> albums;
  std::string nfo;  // ya limpio
  std::vector<std::string> discogs;  // discogs_lines(): los artistas de Discogs con ese nombre
};
struct TagOutput {
  bool ok = false;  // el LLM contestó por esta banda
  std::string genres, country, notes;  // genres: "grindcore; death metal"
};
std::string tag_prompt(const std::vector<TagInput>& batch);
// La respuesta del LLM → una salida por banda de la tanda (ok = false si no vino).
std::vector<TagOutput> tag_parse(const std::string& reply, size_t n);

// --- El mismo artista escrito distinto -------------------------------------------------------
// "Yngwie J. Malmsteen" y "Yngwie Malmsteen" son dos artistas en los tags. Al etiquetar, los pares que
// se parecen (mismo Wikidata, mismo nombre sin espacios ni signos, las palabras de uno dentro del otro,
// casi la misma escritura) van al LLM en tandas, y lo que decide queda en artist_same: la biblioteca
// los junta en una banda. Los pares ya decididos no se vuelven a preguntar.

struct SamePair {
  size_t a = 0, b = 0;  // índices en las filas de artists_for_same
};
std::vector<SamePair> same_candidates(const std::vector<SameArtistRow>& rows,
                                      const std::vector<std::tuple<std::string, std::string, bool>>& decided, size_t max);
std::string same_prompt(const std::vector<SameArtistRow>& rows, const std::vector<SamePair>& batch);
struct SameOutput {
  bool ok = false;      // el LLM contestó por este par
  bool same = false;
  bool main_b = false;  // el nombre que queda es el de b
};
std::vector<SameOutput> same_parse(const std::string& reply, size_t n);
// Si hay pares sin decidir (para arrancar el etiquetado aunque todas las bandas estén etiquetadas).
bool same_pending(Db& db);

// --- El etiquetado -------------------------------------------------------------------------

struct TagStatus {
  enum Phase { Idle, Running, Done, Cancelled, Failed } phase = Idle;
  int total = 0, done = 0;   // todas las bandas / las etiquetadas
  bool reading = false;      // leyendo el volcado de Discogs (read_percent: cuánto)
  int read_percent = 0;
  bool no_dump = false;      // no hay volcado de Discogs: solo el LLM
  int dg_found = 0;          // de las de esta pasada, con algo en Discogs
  std::string current;       // la banda que se está mirando
  std::string error;         // Failed: sin LLM (lo que falta queda para la próxima)
  std::vector<std::string> log;  // paso a paso (bicho-cli etiquetar -v)
  // Lo que gastó el LLM en esta pasada (para "38 s · 94 tok/s · 142.810 → 18.450 tokens").
  // Sumado desde que empezó la pasada, aunque el bicho se haya cerrado en el medio (meta "tag_run").
  int llm_calls = 0, tokens_in = 0, tokens_out = 0;
  double gen_ms = 0, ms = 0;  // ms: lo que lleva la pasada entera
  std::string label;          // con qué modelo ("nvidia · deepseek-flash")
  int64_t run_start = 0;      // cuándo empezó la pasada (hora unix)
  double eta_ms = -1;         // cuánto falta, a la velocidad de esta sesión (-1 = todavía no se sabe)
  // Lo de este tramo solo (desde que se abrió el bicho esta vez); sess_ms = lo que lleva.
  int sess_calls = 0, sess_in = 0, sess_out = 0;
  double sess_gen_ms = 0, sess_ms = 0;
  bool busy() const { return phase == Running; }
  int percent() const { return total ? done * 100 / total : 0; }
};

struct TagOptions {
  LlmConfig llm;          // kind None: solo lo seguro de Discogs (un único artista con ese nombre)
  int batch = 12;         // bandas por pedido al LLM (entran en 8192 tokens de Ollama)
  const std::atomic<bool>* hold = nullptr;  // mientras sea true no se le pide nada al LLM (hay un chat esperando)
  std::string discogs_dump;  // vacío: el guardado en el índice o uno al lado del programa
};

// En el hilo que llama. `progress` se llama después de cada paso.
TagStatus tag_artists(const std::string& db_path, const TagOptions& o, const std::atomic<bool>* cancel,
                      const std::function<void(const TagStatus&)>& progress);

// En otro hilo, para la ventana (como el escáner).
class Tagger {
 public:
  ~Tagger();
  bool start(const std::string& db_path, const TagOptions& o, std::function<void()> on_change);
  void cancel();
  void wait();
  TagStatus snapshot();
  bool busy();
  // Un pedido del chat tiene prioridad: el etiquetado espera a que termine.
  void hold(bool on) { hold_ = on; }

 private:
  Thread thread_;
  Mutex mu_;
  TagStatus st_;
  std::atomic<bool> cancel_{false}, hold_{false};
  std::string db_path_;
  TagOptions opt_;
  std::function<void()> on_change_;
};
