#pragma once
// El cerebro: pedido en castellano → lista de temas de tu colección + respuesta con personalidad.
//   A. El LLM interpreta el pedido y devuelve un JSON (modo, artistas, géneros, temas, discos).
//   B. El código lo busca en el índice: el LLM nunca ve la colección entera.
//   C. Si es un ánimo ("temas tristes"), el LLM elige de una lista corta de candidatos.
//   D. El LLM redacta la respuesta; el código saca los links a artistas que no están en el índice.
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
  std::vector<LlmMsg> history;          // lo anterior del chat: "user" / "assistant", del más viejo al más nuevo
  std::string now_playing;              // "Icon of Evil — Locust Worship (2011): Locust", o vacío
  int now_track = -1;                   // el tema que suena en la biblioteca (-1: nada o no está)
  std::string db_path;                  // bicho.db, para leer el .nfo y el sello al preguntar por una banda
};

// "Icon of Evil — Locust Worship (2011): Locust [Death Metal]": lo que suena, para el LLM.
std::string now_playing_desc(const Library& lib, int track);

// El .nfo para el LLM: sin dibujos, sin la lista de temas ni los datos técnicos (bitrate, tamaño...).
std::string nfo_for_llm(const std::string& nfo, size_t max_bytes = 1200);

struct BrainResult {
  DjAnswer answer;            // text (markup) y la lista de temas
  std::string mode;           // el que entendió el LLM ("best_of", "genre", ...), o "search" sin LLM
  bool used_llm = false;
  std::string llm_error;      // el LLM falló y se contestó con la búsqueda directa
  bool cancelled = false;
  bool has_control = false;
  PlayerCmd control = PlayerCmd::Play;
  std::string log;            // paso a paso, con tiempos y el JSON (bicho-cli pedir -v)
  // Sumado de todas las llamadas al LLM del pedido (para "5 tok/s · 824 tokens" debajo de la respuesta).
  int tokens_in = 0, tokens_out = 0;
  double gen_ms = 0;
};

BrainResult brain_answer(LlmConfig& llm, const Library& lib, const Searcher& se, const BrainRequest& req,
                         const std::atomic<bool>* cancel = nullptr);

// Saca los links que no van: [X](bicho:artista/Y) con Y fuera del índice, y cualquier otro link.
std::string brain_clean_links(const std::string& markup, const Searcher& se);

// URL de un artista para los links (espacios y paréntesis van como %XX) y la vuelta.
std::string artist_url(const std::string& name);
std::string url_unescape(const std::string& s);
