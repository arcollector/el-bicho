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

// Fase 7: una banda para etiquetar, con lo que la colección sabe de ella.
struct ArtistToTag {
  int64_t id = 0;
  std::string name;
  std::vector<std::string> albums;  // "Shift (2004) · Grindcore · Relapse"; los compilados donde aparece,
                                    // "on the compilation Saw (2004) · Soundtrack: Let Beauty Loose"
  std::string nfo;                  // el .nfo de uno de sus discos (crudo)
  bool wd_done = false;             // ya se buscó en Wikidata (wd: lo que se encontró, o vacío)
  std::string wd;
};

// Una banda del índice con sus etiquetas.
struct ArtistRow {
  int64_t id = 0;
  std::string name, genres, country, notes;
  bool locked = false, tagged = false;
  int albums = 0;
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

  // Fase 7. Las bandas sin etiquetar (y sin corregir a mano) que tienen discos. Sin `with_albums`,
  // solo id, nombre y lo de Wikidata (para buscarlas mientras se escanea).
  std::vector<ArtistToTag> artists_to_tag(bool with_albums = true);
  bool set_artist_wd(int64_t id, const std::string& wd);
  // Guarda lo que decidió el etiquetado. No toca las corregidas a mano.
  bool set_artist_tags(int64_t id, const std::string& genres, const std::string& country, const std::string& notes);
  // Corrección a mano: queda `locked` y el etiquetado no la vuelve a tocar. Lo que viene en null no cambia.
  // Devuelve false si no hay una banda con ese nombre.
  bool fix_artist(const std::string& name, const std::string* genres, const std::string* country,
                  const std::string* notes, std::string* real_name = nullptr);
  std::vector<ArtistRow> artist_rows();
  // Cuántas bandas hay con discos y cuántas ya están etiquetadas (o corregidas).
  void tag_counts(int& total, int& tagged);

  sqlite3* raw() { return db_; }

 private:
  int64_t artist_id(const std::string& name);  // la crea si no está; 0 si el nombre está vacío
  void fill_track_artists();
  sqlite3_stmt* prepare(const char* sql);
  sqlite3* db_ = nullptr;
  std::string err_;
};

// Separador de rutas relativas guardadas en el índice: siempre '/', así una misma colección
// se ve igual desde XP y desde Linux (R11).
std::string rel_to_db(const std::string& rel);
std::string rel_from_db(const std::string& rel);
