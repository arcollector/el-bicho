#pragma once
// Sin LLM todavía (fase 5): el pedido se busca directo en el índice y se arma la respuesta.
#include <string>
#include <vector>

#include "scan/library.h"
#include "scan/search.h"
#include "ui/conversation.h"

struct DjAnswer {
  std::string text;                 // markup de la respuesta del bicho
  std::vector<std::string> lines;   // "01 Terror Rises — The Screams Of Widow's Son 04:02"
  std::vector<MsgTrack> play;
  int start_s = -1;                 // el primero arranca en ese segundo (un momento guardado)
  bool show_only = false;           // la lista va a la pantalla pero no suena (la herramienta show)
  std::vector<QuickAction> actions; // los botones que ofreció el LLM (herramienta offer), debajo del texto
};

// `player` es el nombre del reproductor, para la respuesta ("Ya suena en Winamp").
DjAnswer dj_answer(const Library& lib, const SearchResult& r, const std::string& query, const std::string& player);
std::string track_line(const Library& lib, int track, int n);
// Las líneas y los archivos de una lista de temas (sin tocar `text`).
void dj_fill(const Library& lib, const std::vector<int>& tracks, DjAnswer& a);
std::string track_artist(const Library& lib, int track);  // el del tema, o el del disco
// Escapa lo que el markup interpreta (`*`, `` ` ``, `[`, `{`, `\`).
std::string md_escape(const std::string& s);

// Buscar en internet lo que no está en la colección: `service` es youtube (el único).
// web_search_url: la URL de la búsqueda (vacía si el servicio no es ninguno de esos). web_links: los tres
// links para el chat ([YouTube](bicho:web/youtube/...)), con `query` tal cual.
std::string web_search_url(const std::string& service, const std::string& query);
std::string web_link(const std::string& service, const std::string& query);
std::string web_links(const std::string& query);

constexpr int kMaxListLines = 40;  // más de esto se resume con "… y N más"
