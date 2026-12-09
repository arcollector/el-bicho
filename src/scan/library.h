#pragma once
// El índice cargado en memoria para buscar rápido y saber qué es cada archivo que suena.
// Se recarga entero después de cada escaneo (50.000 temas ocupan unos pocos MB).
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class Db;

struct LibTrack {
  int album = -1;                 // índice en Library::albums
  std::string rel_path;           // relativa a la carpeta del disco
  std::string title, artist;      // artist: el del tema (en compilados difiere del disco)
  int disc = 0, tracknum = 0, duration_s = 0;
  std::string norm_title, norm_artist;
};

struct LibAlbum {
  int64_t id = 0;
  std::string root, rel_path;
  std::string artist, album, genre;
  int year = 0;
  std::string norm_artist, norm_album;
  std::vector<int> tracks;        // índices en Library::tracks, en orden de disco y número
};

class Library {
 public:
  bool load(Db& db);
  void clear();
  bool empty() const { return tracks.empty(); }

  std::string album_dir(int album) const;
  std::string track_path(int track) const;
  // Tema de un archivo (la ruta que devuelve el reproductor). -1 si no está en el índice.
  int find_path(const std::string& path) const;

  std::vector<LibAlbum> albums;
  std::vector<LibTrack> tracks;

 private:
  std::unordered_map<std::string, int> by_path_;
};

// Clave para comparar rutas: en Windows sin mayúsculas y con '\'.
std::string path_key(const std::string& p);
