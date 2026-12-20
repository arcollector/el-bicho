#pragma once
// El cerebro: el pedido del usuario → respuesta del bicho, temas que suenan y órdenes al reproductor.
// El LLM recibe el pedido, lo anterior del chat y herramientas (consultar bicho.db con SQL, poner temas,
// manejar el reproductor, Wikipedia) y decide solo qué usar: el programa ejecuta y le devuelve los
// resultados hasta que contesta. Nunca ve la colección entera, y solo suena lo que existe en el índice.
// Si no hay LLM o falla, se usa la búsqueda directa de la fase 4.
#include <atomic>
#include <string>
#include <vector>

#include "llm/client.h"
#include "play/dj.h"
#include "play/player.h"
#include "scan/library.h"
#include "scan/search.h"

struct BrainRequest {
  std::string text;                     // el pedido
  std::vector<LlmMsg> history;          // lo anterior del chat, del más viejo al más nuevo: cada pedido ("user"), sus pasos (BrainResult::steps) y la respuesta ("assistant")
  std::string now_playing;              // "Icon of Evil — Locust Worship (2011): Locust", o vacío
  int now_track = -1;                   // el tema que suena en la biblioteca (-1: nada o no está)
  std::vector<int> playlist;            // la lista que el usuario va armando en este chat (temas de la biblioteca, en orden)
  std::vector<int> queue;               // la lista que tiene el reproductor, la que mandó el bicho (vacía: no se sabe)
  bool queue_is_playlist = false;       // y es la que arma el usuario
  std::string looking_at;               // el panel abierto: "the band Avril Lavigne", "the album Meteora (album:20) by Linkin Park"
  std::string db_path;                  // bicho.db, para leer el .nfo y el sello al preguntar por una banda
  std::string now_file;                 // el archivo que suena y en qué segundo va (save_moment); vacío o -1 si nada
  int now_pos_s = -1;
  int now_volume = -1;                  // el volumen del reproductor, 0..100 (-1: no se sabe)
};

// "Icon of Evil — Locust Worship (2011): Locust [Death Metal]": lo que suena, para el LLM.
std::string now_playing_desc(const Library& lib, int track);

// El .nfo para el LLM: sin dibujos, sin la lista de temas ni los datos técnicos (bitrate, tamaño...).
std::string nfo_for_llm(const std::string& nfo, size_t max_bytes = 1200);

struct BrainResult {
  DjAnswer answer;            // text (markup) y la lista de temas
  bool own_changed = false;   // la lista del usuario cambió, o pidió verla: va en `own`
  bool own_play = false;      // y que suene
  DjAnswer own;               // solo lines y play (vacíos: la vació)
  std::string mode;           // las herramientas que usó ("search+play"), "chat" sin ninguna, o "search" sin LLM
  bool used_llm = false;
  std::string llm_error;      // el LLM falló: de entrada (se contestó con la búsqueda directa) o a mitad de camino (llm_cut)
  bool llm_cut = false;       // falló a mitad de camino, dos veces seguidas: quedó lo que alcanzó a hacer
  bool cancelled = false;
  bool library_changed = false;  // corrigió una banda (correct_band): hay que recargar el índice
  bool has_control = false;
  PlayerCmd control = PlayerCmd::Play;
  int volume = -1;            // el volumen que pidió (0..100), o -1
  std::vector<int> removed;   // temas a sacar de la lista del reproductor
  std::vector<LlmMsg> steps;  // las herramientas que pidió y lo que devolvieron, en orden: van al chat anterior del próximo pedido
  std::string log;            // cada vuelta con el LLM y cada herramienta, con tiempos (bicho-cli pedir -v)
  // Sumado de todas las llamadas al LLM del pedido (para "5 tok/s · 824 tokens" debajo de la respuesta).
  int tokens_in = 0, tokens_out = 0;
  double gen_ms = 0;
};

BrainResult brain_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req,
                         const std::atomic<bool>* cancel = nullptr);

// Los pasos de una respuesta, para guardarlos con ella (messages.steps) y volver a leerlos.
// Cuántas herramientas tiene el LLM (0 si su JSON no se lee: el LLM se quedaría sin ninguna). Para el selftest.
size_t brain_tool_count();
std::string brain_steps_json(const std::vector<LlmMsg>& steps);
std::vector<LlmMsg> brain_steps_parse(const std::string& json);

// Wikipedia (herramienta "wikipedia" del chat): una búsqueda trae, en un solo pedido, el comienzo
// de los artículos que mejor coinciden. La URL y la lectura van aparte para probarlas sin internet.
std::string wiki_url(const std::string& query, const std::string& lang);
std::string wiki_parse(const std::string& json, size_t max_chars = 1500);
// El mejor artículo para `query` (panel de la banda): su título y el comienzo. Devuelve false si
// Wikipedia no contestó (`err` dice por qué); true con el título vacío si no hay artículo.
// Solo vale un artículo con el nombre `name` como título, o con una aclaración: "Fatal (band)".
// `must`: si no está vacío, el artículo tiene que nombrarlo (un disco: su banda).
// `image`: la URL de la foto del artículo (vacía si no tiene).
bool wiki_best(const std::string& query, const std::string& name, const std::string& lang, std::string* title,
               std::string* text, std::string* err, const std::string& must = "", std::string* image = nullptr);

// Saca los links que no van: [X](bicho:artist/Y) con Y fuera del índice, [X](bicho:album/N) con un N
// que no es un disco, y cualquier otro link.
std::string brain_clean_links(const std::string& markup, const Library& lib, const Searcher& se);

// URL de un artista para los links (espacios y paréntesis van como %XX) y la vuelta.
std::string artist_url(const std::string& name);
// La búsqueda directa (sin LLM): artistas, discos y temas que empiezan con lo que se escribió.
DjAnswer dj_browse(const Library& lib, const std::string& query);
std::string url_unescape(const std::string& s);
