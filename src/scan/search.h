#pragma once
// Búsqueda difusa en el índice: "screams of windows son terror rises" → el tema Terror Rises de
// The Screams Of Widow's Son. Trigramas para sacar candidatos rápido y Levenshtein por palabra para ordenarlos.
// Primero se busca el artista; lo que sobra del pedido se busca en sus temas y discos.
#include <string>
#include <vector>

#include "scan/library.h"

struct SearchResult {
  enum Kind { None, Track, Album, Artist } kind = None;
  std::vector<int> tracks;   // lo que hay que reproducir, en orden
  int track = -1, album = -1;
  std::string artist;        // como se escribe en el índice
  float score = 0;           // 0..1
};

class Searcher {
 public:
  void build(const Library& lib);
  SearchResult search(const std::string& query) const;

 private:
  struct Artist {
    std::string name, norm;
    std::vector<std::string> words;
    std::vector<int> albums;  // discos donde es el artista del disco
    std::vector<int> tracks;  // temas donde es el artista del tema (compilados)
  };
  const Library* lib_ = nullptr;
  std::vector<Artist> artists_;
  std::vector<std::vector<int>> artist_tri_;  // trigrama → artistas
  std::vector<std::vector<int>> title_tri_;   // trigrama → temas
};

// Distancia de edición (para palabras cortas, en bytes).
int levenshtein(const std::string& a, const std::string& b);
