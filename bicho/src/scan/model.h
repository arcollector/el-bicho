#pragma once
// Lo que el escáner sabe de un disco y sus temas, antes de guardarlo en el índice.
#include <cstdint>
#include <string>
#include <vector>

struct TrackInfo {
  std::string rel_path;   // relativa a la carpeta del disco ("CD2\01-tema.flac")
  int disc = 0;
  int tracknum = 0;
  std::string title, artist, genre;
  int duration_s = 0;
};

struct AlbumInfo {
  std::string root, rel_path;   // la carpeta del disco = root + rel_path
  std::string artist, album, source, genre, label, format, nfo_text;
  int year = 0;
  bool has_nfo = false;
  int64_t folder_mtime = 0;
  std::vector<TrackInfo> tracks;
};

// Datos sueltos de una fuente (nombre de carpeta, .nfo o tags). Vacío = no lo sabe.
struct AlbumGuess {
  std::string artist, album, source, genre, label, group, catalog;
  int year = 0;
};
