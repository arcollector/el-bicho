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
};

// `player` es el nombre del reproductor, para la respuesta ("Ya suena en Winamp").
DjAnswer dj_answer(const Library& lib, const SearchResult& r, const std::string& query, const std::string& player);
std::string track_line(const Library& lib, int track, int n);
std::string format_time(int seconds);  // 3:41 → "03:41"; 1:02:03 → "1:02:03"

constexpr int kMaxListLines = 40;  // más de esto se resume con "… y N más"
