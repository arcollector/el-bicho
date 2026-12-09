#pragma once
// Fase 7: etiquetar las bandas de la colección (géneros, país y una nota) una sola vez por banda.
//
// Por cada banda sin etiquetar:
//   1. Se busca en Wikidata (datos CC0, se pueden usar en un programa que se vende). La búsqueda
//      pide solo cosas con id de artista de MusicBrainz o de Discogs: bandas y músicos, no temas ni
//      ciudades con el mismo nombre. Lo encontrado queda en artists.wd, así cortar y seguir no
//      repite pedidos. Sin internet no se etiqueta: queda para la próxima.
//   2. El LLM, en tandas, decide con eso, los discos que tenés, sus tags y el .nfo. Si no sabe,
//      queda vacío ("Desconocido"): no inventa.
//   3. Queda en bicho.db (artists.genres / country / notes). Lo corregido a mano no se toca.
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "llm/client.h"
#include "os/thread.h"

// --- Wikidata (las funciones de lectura van aparte para probarlas sin internet) ---------------

// Un candidato de Wikidata, con los ids de lo que hay que traducir a nombres.
struct WdEntity {
  std::string id, label, description;
  std::vector<std::string> genre_ids, country_ids, place_ids;  // P136; P495 / P27; P740
  std::string since;                                          // año de P571 / P2031 / P569
};
// list=search → los ids ("Q123") en orden.
std::vector<std::string> wd_parse_search(const std::string& json);
// wbgetentities → los candidatos (con props=labels|descriptions|claims) o solo los nombres (props=labels).
bool wd_parse_entities(const std::string& json, std::vector<WdEntity>& out);
// "Q123 Nasum: Swedish grindcore band · genres: grindcore · country: Sweden · formed in: Örebro · since 1992"
std::string wd_line(const WdEntity& e, const std::map<std::string, std::string>& names);
// URL de la búsqueda de artistas en Wikidata para un nombre.
std::string wd_search_url(const std::string& name);

// --- El LLM --------------------------------------------------------------------------------

struct TagInput {
  std::string name;
  std::vector<std::string> albums;
  std::string nfo;  // ya limpio
  std::string wd;   // líneas de candidatos de Wikidata, o vacío
};
struct TagOutput {
  bool ok = false;  // el LLM contestó por esta banda
  std::string genres, country, notes;  // genres: "grindcore; death metal"
};
std::string tag_prompt(const std::vector<TagInput>& batch);
// La respuesta del LLM → una salida por banda de la tanda (ok = false si no vino).
std::vector<TagOutput> tag_parse(const std::string& reply, size_t n);

// --- El etiquetado -------------------------------------------------------------------------

struct TagStatus {
  enum Phase { Idle, Running, Done, Cancelled, Failed } phase = Idle;
  int total = 0, done = 0;   // bandas de esta pasada
  int wd_found = 0;          // con algo en Wikidata
  std::string current;       // la banda que se está mirando
  std::string error;         // Failed: sin Wikidata o sin LLM (lo que falta queda para la próxima)
  std::vector<std::string> log;  // paso a paso (bicho-cli etiquetar -v)
  bool busy() const { return phase == Running; }
  int percent() const { return total ? done * 100 / total : 0; }
};

struct TagOptions {
  LlmConfig llm;          // kind None: solo Wikidata, y solo lo seguro (un único candidato con ese nombre)
  int batch = 12;         // bandas por pedido al LLM (entran en 8192 tokens de Ollama)
  const std::atomic<bool>* hold = nullptr;  // mientras sea true no se le pide nada al LLM (hay un chat esperando)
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
