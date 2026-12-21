#pragma once
// El índice de la colección en SQLite (bicho.db). Una conexión por hilo: el escáner abre la suya.
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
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

// Un disco de Discogs (del volcado de masters) de un artista con el mismo nombre que una banda.
struct DiscogsRow {
  std::string dname;   // el nombre en Discogs, con su "(2)" si hay varios: distingue artistas homónimos
  int year = 0;
  std::string title, genres, styles;  // genres / styles: "Rock; Electronic"
};

// Fase 7: una banda para etiquetar, con lo que la colección sabe de ella.
struct ArtistToTag {
  int64_t id = 0;
  std::string name;
  std::vector<std::string> albums;  // "Shift (2004) · Grindcore · Relapse"; los compilados donde aparece,
                                    // "on the compilation Saw (2004) · Soundtrack: Let Beauty Loose"
  std::string nfo;                  // el .nfo de uno de sus discos (crudo)
  std::vector<DiscogsRow> discogs;  // lo que hay en Discogs con ese nombre
};

// Un artista para ver si es el mismo que otro escrito distinto (llm/tagger.h).
struct SameArtistRow {
  int64_t id = 0;
  std::string name, norm, wd;       // wd: lo de Wikidata ("Q192260 Yngwie Malmsteen: Swedish guitarist ..."), puede estar mal
  std::string albums;               // "Trilogy (1986); Blue Lightning (2019)"
  int loose = 0;                    // temas en compilados de otros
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

  // Versión de las instrucciones del etiquetado. Al cambiarlas se sube: las bandas etiquetadas con
  // una versión anterior vuelven solas a la cola (las corregidas a mano no).
  //   1: la primera (confiaba en el género del tag y del .nfo antes que en lo que sabe el LLM).
  //   2: el género del tag y del .nfo es solo una pista; el subgénero que el LLM conoce manda.
  //   3: Discogs en lugar de Wikidata.
  static constexpr int kTagVersion = 4;
  // Versión de lo que lee el escáner (meta "scan_v"): al subirla, el próximo escaneo vuelve a leer
  // todos los discos.
  //   2: los títulos largos del bloque Lyrics3v2 de los mp3 viejos.
  static constexpr int kScanVersion = 2;

  // Fase 7. Las bandas sin etiquetar (y sin corregir a mano) que tienen discos.
  std::vector<ArtistToTag> artists_to_tag();

  // Discogs. Las bandas con discos (id, nombre); con `unchecked`, solo las que todavía no se
  // buscaron en el volcado.
  std::vector<std::pair<int64_t, std::string>> band_names(bool unchecked);
  int discogs_unchecked();
  // Guarda lo encontrado y marca `checked` como buscadas. `full`: se buscaron todas (se borra lo anterior).
  bool save_discogs(const std::vector<std::pair<int64_t, DiscogsRow>>& rows, const std::vector<int64_t>& checked,
                    bool full);
  // El volcado que se usó la última vez (para buscar ahí las bandas nuevas).
  std::string meta(const std::string& key);
  bool set_meta(const std::string& key, const std::string& value);
  // Guarda lo que decidió el etiquetado. No toca las corregidas a mano.
  bool set_artist_tags(int64_t id, const std::string& genres, const std::string& country, const std::string& notes);
  // Corrección a mano: queda `locked` y el etiquetado no la vuelve a tocar. Lo que viene en null no cambia.
  // Devuelve false si no hay una banda con ese nombre.
  bool fix_artist(const std::string& name, const std::string* genres, const std::string* country,
                  const std::string* notes, std::string* real_name = nullptr);
  std::vector<ArtistRow> artist_rows();

  // Momentos guardados ("esta parte está buenísima"): el archivo y el segundo. add_moment devuelve el id (0 si falló).
  int64_t add_moment(const std::string& path, int pos_s, const std::string& title, const std::string& note);
  bool moment(int64_t id, std::string* path, int* pos_s);

  // Lo que se sabe de una banda, para su panel. false si no hay una con ese nombre.
  struct BandInfo {
    int64_t id = 0;
    std::string name, genres, country, notes;
    bool locked = false;
    std::string wiki;     // el comienzo de su artículo de Wikipedia ("Título\ntexto"); vacío si no se buscó o no hay
    int64_t wiki_at = 0;  // cuándo se buscó (0 = nunca)
    std::string wiki_img; // la URL de la foto del artículo ("" = no tiene)
    bool has_img = false; // false: se buscó antes de que se anotara la URL de la foto (hay que buscar de nuevo)
    std::vector<std::pair<int, std::string>> discogs;  // (año, título) de sus discos en Discogs
  };
  bool band_info(const std::string& name, BandInfo* out);
  bool set_band_wiki(int64_t id, const std::string& wiki, const std::string& img);

  // Lo que se sabe de un disco, para su panel.
  struct AlbumExtra {
    std::string label, format, source;
    std::string wiki;  // como en BandInfo
    int64_t wiki_at = 0;
    struct Release {
      int year = 0;
      std::string title, genres, styles;
    };
    std::vector<Release> discogs;  // los de Discogs de su banda (para buscar el que es)
  };
  bool album_extra(int64_t id, AlbumExtra* out);
  bool set_album_wiki(int64_t id, const std::string& wiki);
  // La letra guardada de un tema (`key`: el del índice). false: nunca se buscó. text "": se buscó y no hay.
  bool lyrics(const std::string& key, std::string* text, std::string* source, int64_t* at);
  bool set_lyrics(const std::string& key, const std::string& text, const std::string& source);
  // Cuántas bandas hay con discos y cuántas ya están etiquetadas (o corregidas).
  void tag_counts(int& total, int& tagged);
  // Mismo artista escrito distinto. Los artistas con temas; las decisiones ya tomadas (a, b, same);
  // guardar una (same: `main` es el nombre que queda; si no, el orden no importa).
  // "re-etiquetar todo": borra lo que decidió el LLM (géneros, país, notas, nombres juntados); lo
  // corregido a mano queda.
  bool reset_llm_tags();
  std::vector<SameArtistRow> artists_for_same();
  std::vector<std::tuple<std::string, std::string, bool>> same_decisions();
  bool save_same(const std::string& main_norm, const std::string& other_norm, bool same);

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

// ¿El índice está sano? (PRAGMA quick_check). Si está bien, de paso pasa lo del -wal al archivo, así una
// copia de bicho.db sola tiene todo. Sin archivo: true (todavía no hay índice). why: lo que encontró.
bool db_check(const std::string& path, std::string* why = nullptr);
