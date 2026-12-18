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
  std::vector<std::string> aliases;  // otros nombres del mismo artista en la colección (artist_same)
};

struct LibAlbum {
  int64_t id = 0;
  std::string root, rel_path;
  std::string artist, album, genre;
  std::string format;             // albums.format: "flac", "mp3"... (en uno de un servidor, "mp3" solo si son todos)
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

  // Carpeta del disco. En uno de un servidor (scan/remote.h), la raíz "subsonic:<url>".
  std::string album_dir(int album) const;
  // Lo que se le manda al reproductor: el archivo, o en un disco de un servidor el link para escucharlo.
  std::string track_path(int track) const;
  // Cómo se guarda un tema fuera del índice (momentos): el archivo, o "subsonic:<url>#<id>" sin la clave.
  std::string track_key(int track) const;
  bool is_remote(int album) const;
  // De lo que se guarda (track_key) a lo que se le manda al reproductor: un tema de un servidor pasa a
  // su link (vacío sin la clave); un archivo queda igual.
  std::string playable(const std::string& key) const;
  // Si el tema de un servidor va pasado a MP3 (Winamp no toca FLAC ni nada que no sea MP3 por la red).
  bool remote_as_mp3(int track) const;
  // Tema de un archivo (la ruta que devuelve el reproductor, un link de un servidor o un track_key). -1 si
  // no está en el índice.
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
