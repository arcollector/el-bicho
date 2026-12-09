#pragma once
// El índice de la colección en SQLite (bicho.db). Una conexión por hilo: el escáner abre la suya.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "scan/model.h"

struct sqlite3;
struct sqlite3_stmt;

struct IndexStats {
  int64_t albums = 0, tracks = 0, artists = 0, nfos = 0, roots = 0;
  int64_t seconds = 0;
};

// Lo que el índice ya sabe de un disco (para el escaneo incremental).
struct KnownAlbum {
  int64_t mtime = 0;
  int tracks = 0;
  bool has_nfo = false;
};

struct AlbumNotes {
  std::string label, source, nfo;
};

class Db {
 public:
  Db() = default;
  ~Db();
  Db(const Db&) = delete;
  Db& operator=(const Db&) = delete;

  bool open(const std::string& path, std::string* err = nullptr);
  void close();
  bool is_open() const { return db_ != nullptr; }
  const std::string& error() const { return err_; }

  bool exec(const char* sql);
  bool begin() { return exec("BEGIN IMMEDIATE"); }
  bool commit() { return exec("COMMIT"); }
  void rollback() { exec("ROLLBACK"); }

  // Discos guardados bajo root/prefix (prefix vacío = toda la raíz), por ruta relativa.
  std::map<std::string, KnownAlbum> known_albums(const std::string& root, const std::string& prefix);
  // Guarda (o reemplaza) un disco con sus temas.
  bool save_album(const AlbumInfo& a);
  // Borra discos que ya no están: los de root/prefix que no aparecen en `seen`.
  int remove_missing(const std::string& root, const std::string& prefix, const std::vector<std::string>& seen);
  // Saca del índice todo lo de una raíz.
  int remove_root(const std::string& root);
  // Una raíz vieja pasa a estar adentro de una nueva (C:\Musica → C:\): se reescriben las rutas.
  bool move_root(const std::string& old_root, const std::string& new_root, const std::string& rel_of_old);
  // Artistas que quedaron sin discos (y no fueron corregidos a mano).
  void remove_orphan_artists();
  IndexStats stats();
  int64_t album_count(const std::string& root);
  // Lo que no se carga en memoria con la biblioteca: sello, fuente y el .nfo (para "¿de dónde son?").
  bool album_notes(int64_t album_id, AlbumNotes& out);

  sqlite3* raw() { return db_; }

 private:
  sqlite3_stmt* prepare(const char* sql);
  sqlite3* db_ = nullptr;
  std::string err_;
};

// Separador de rutas relativas guardadas en el índice: siempre '/', así una misma colección
// se ve igual desde XP y desde Linux (R11).
std::string rel_to_db(const std::string& rel);
std::string rel_from_db(const std::string& rel);
