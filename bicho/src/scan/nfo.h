#pragma once
// Los .nfo de la escena: texto de DOS (cp437) con dibujos de bloques, a veces Windows-1252 o UTF-8.
#include <string>
#include <vector>

#include "scan/model.h"

// Bytes del archivo → UTF-8.
std::string nfo_decode(const std::string& raw);

struct NfoTrack {
  int num = 0;
  std::string title;      // sin el "Artista - " si lo tiene
  int duration_s = 0;
};

struct NfoInfo {
  AlbumGuess guess;       // artista, disco, género, año, sello, fuente
  std::vector<NfoTrack> tracks;
};

// Busca "Genre", "Year", "Label", etc. y el tracklist en el texto ya decodificado.
NfoInfo nfo_parse(const std::string& text);
