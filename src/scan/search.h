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

struct ArtistMatch {
  std::string name;          // como se escribe en el índice; vacío = no está
  float score = 0;
  std::vector<int> tracks;   // todos sus temas, en orden de disco
};

class Searcher {
 public:
  void build(const Library& lib);
  SearchResult search(const std::string& query) const;
  // Un artista por su nombre entero ("as i lay dyin" → As I Lay Dying). Para lo que nombra el LLM.
  ArtistMatch find_artist(const std::string& name) const;
  std::vector<std::string> artist_names() const;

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
