#pragma once
// El índice cargado en memoria para buscar rápido y saber qué es cada archivo que suena.
// Se recarga entero después de cada escaneo (50.000 temas ocupan unos pocos MB).
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class Db;

struct LibTrack {
  int64_t id = 0;                 // tracks.id en bicho.db
  int album = -1;                 // índice en Library::albums
  std::string rel_path;           // relativa a la carpeta del disco
  std::string title, artist;      // artist: el del tema (en compilados difiere del disco)
  int disc = 0, tracknum = 0, duration_s = 0;
  std::string norm_title, norm_artist;
  int band = -1;                  // índice en Library::bands: el artista del tema (en compilados, el suyo)
};

// Fase 7: lo que se sabe de una banda ("grindcore; death metal", "Sweden", una nota). Vacío si no se
// etiquetó todavía.
struct LibBand {
  std::string name, genres, country, notes;
};

struct LibAlbum {
  int64_t id = 0;
  std::string root, rel_path;
  std::string artist, album, genre;
  int year = 0;
  std::string norm_artist, norm_album;
  std::vector<int> tracks;        // índices en Library::tracks, en orden de disco y número
  int band = -1;                  // índice en Library::bands: el artista del disco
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
  // De tracks.id / albums.id de bicho.db al índice en tracks / albums. -1 si no está.
  int track_index(int64_t id) const;
  int album_index(int64_t id) const;

  std::vector<LibAlbum> albums;
  std::vector<LibTrack> tracks;
  std::vector<LibBand> bands;
  // La banda de un disco o de un tema (una vacía si no hay).
  const LibBand& band_of_album(int a) const;
  const LibBand& band_of_track(int t) const;

 private:
  std::unordered_map<std::string, int> by_path_;
  std::unordered_map<int64_t, int> track_by_id_, album_by_id_;
};

// Clave para comparar rutas: en Windows sin mayúsculas y con '\'.
std::string path_key(const std::string& p);
