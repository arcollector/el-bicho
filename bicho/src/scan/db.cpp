#include "scan/db.h"
#include "core/i18n.h"

#include <sqlite3.h>

#include <ctime>
#include <set>

#include "core/strutil.h"
#include "os/fs.h"

#ifdef _WIN32
#include "gui/win_text.h"
#else
static bool win_is_nt() { return true; }
#endif

namespace {

const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS artists(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  norm_name TEXT NOT NULL UNIQUE,
  genres TEXT, country TEXT, notes TEXT,          -- fase 7
  locked INTEGER NOT NULL DEFAULT 0               -- corregido a mano: el escáner no lo toca
);
CREATE TABLE IF NOT EXISTS albums(
  id INTEGER PRIMARY KEY,
  root TEXT NOT NULL,
  rel_path TEXT NOT NULL,
  artist_id INTEGER REFERENCES artists(id),
  artist TEXT, album TEXT, year INTEGER, source TEXT, genre TEXT, label TEXT, format TEXT,
  nfo_text TEXT,
  has_nfo INTEGER NOT NULL DEFAULT 0,
  track_count INTEGER NOT NULL DEFAULT 0,
  folder_mtime INTEGER NOT NULL DEFAULT 0,
  scanned_at INTEGER NOT NULL DEFAULT 0,
  UNIQUE(root, rel_path)
);
CREATE TABLE IF NOT EXISTS tracks(
  id INTEGER PRIMARY KEY,
  album_id INTEGER NOT NULL REFERENCES albums(id) ON DELETE CASCADE,
  rel_path TEXT NOT NULL,
  disc INTEGER, tracknum INTEGER, title TEXT, artist TEXT, duration_s INTEGER, genre TEXT
);
CREATE INDEX IF NOT EXISTS tracks_album ON tracks(album_id);
CREATE INDEX IF NOT EXISTS albums_artist ON albums(artist_id);
CREATE TABLE IF NOT EXISTS moments(               -- "esta parte está buenísima": un momento de un tema
  id INTEGER PRIMARY KEY,
  path TEXT NOT NULL,                             -- el archivo (ruta completa, como la da el reproductor)
  pos_s INTEGER NOT NULL,                         -- el segundo
  title TEXT,                                     -- lo que sonaba ("Tiësto — Essential Mix")
  note TEXT,                                      -- lo que dijo el usuario, tal cual
  created INTEGER NOT NULL DEFAULT 0
);
DROP TABLE IF EXISTS band_photos;                 -- antes se guardaban las fotos: no, se piden siempre
PRAGMA user_version = 1;
)SQL";

struct Stmt {
  sqlite3_stmt* s;
  explicit Stmt(sqlite3_stmt* st) : s(st) {}
  ~Stmt() {
    if (s) sqlite3_finalize(s);
  }
  explicit operator bool() const { return s != nullptr; }
  void text(int i, const std::string& v) { sqlite3_bind_text(s, i, v.data(), (int)v.size(), SQLITE_TRANSIENT); }
  void text_or_null(int i, const std::string& v) {
    if (v.empty()) sqlite3_bind_null(s, i);
    else text(i, v);
  }
  void i64(int i, int64_t v) { sqlite3_bind_int64(s, i, v); }
  void int_or_null(int i, int v) {
    if (v) sqlite3_bind_int(s, i, v);
    else sqlite3_bind_null(s, i);
  }
  bool step_row() { return sqlite3_step(s) == SQLITE_ROW; }
  bool run() {
    int rc = sqlite3_step(s);
    return rc == SQLITE_DONE || rc == SQLITE_ROW;
  }
  std::string col_text(int i) {
    const unsigned char* t = sqlite3_column_text(s, i);
    return t ? std::string((const char*)t, (size_t)sqlite3_column_bytes(s, i)) : std::string();
  }
  int64_t col_i64(int i) { return sqlite3_column_int64(s, i); }
};

}  // namespace

std::string rel_to_db(const std::string& rel) {
  std::string r = rel;
  for (char& c : r)
    if (c == '\\') c = '/';
  return r;
}

std::string rel_from_db(const std::string& rel) {
  std::string r = rel;
  for (char& c : r)
    if (c == '/' || c == '\\') c = kPathSep;
  return r;
}

Db::~Db() { close(); }

bool Db::open(const std::string& path, std::string* err) {
  close();
  // En Windows, sqlite3_open_v2 recibe UTF-8 y adentro usa la API W: las rutas con acentos andan.
  int rc = sqlite3_open_v2(path.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                           nullptr);
  if (rc != SQLITE_OK) {
    err_ = db_ ? sqlite3_errmsg(db_) : ::t("db.open_base");
    if (err) *err = err_;
    close();
    return false;
  }
  sqlite3_busy_timeout(db_, 10000);  // the scanner and the window write at the same time
  // WAL: the window can read while the scanner writes. Not on 9x, which has no shared file locks (see
  // src/scan/sqlite_xp.h): there the plain rollback journal goes.
  exec(win_is_nt() ? "PRAGMA journal_mode=WAL" : "PRAGMA journal_mode=DELETE");
  exec("PRAGMA foreign_keys=ON");
  if (!exec(kSchema)) {
    if (err) *err = err_;
    close();
    return false;
  }
  // Fase 7: columnas nuevas en bases viejas. Si ya están, SQLite da error y no pasa nada.
  for (const char* col : {"artists ADD COLUMN wd TEXT", "artists ADD COLUMN wd_at INTEGER",
                          "artists ADD COLUMN tagged_at INTEGER", "tracks ADD COLUMN artist_id INTEGER",
                          "artists ADD COLUMN tag_v INTEGER", "artists ADD COLUMN dg_at INTEGER",
                          "artists ADD COLUMN wiki TEXT", "artists ADD COLUMN wiki_at INTEGER",
                          "albums ADD COLUMN wiki TEXT", "albums ADD COLUMN wiki_at INTEGER",
                          "artists ADD COLUMN wiki_img TEXT"})
    sqlite3_exec(db_, ("ALTER TABLE " + std::string(col)).c_str(), nullptr, nullptr, nullptr);
  exec("CREATE INDEX IF NOT EXISTS tracks_artist ON tracks(artist_id)");
  exec("CREATE TABLE IF NOT EXISTS discogs(artist_id INTEGER NOT NULL, dname TEXT, year INTEGER, title TEXT, "
       "genres TEXT, styles TEXT)");
  exec("CREATE INDEX IF NOT EXISTS discogs_artist ON discogs(artist_id)");
  exec("CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT)");
  // La letra de cada tema (para el overlay): LRC o texto suelto; "" = se buscó y no hay. `key`: el del índice.
  exec("CREATE TABLE IF NOT EXISTS lyrics(key TEXT PRIMARY KEY, text TEXT NOT NULL, source TEXT, at INTEGER)");
  // Dos nombres de la colección que son (o no) el mismo artista, según el LLM ("Yngwie J. Malmsteen" y
  // "Yngwie Malmsteen"). Por norm_name, así sobrevive a los escaneos. same = 1: `a` es el nombre que queda.
  exec("CREATE TABLE IF NOT EXISTS artist_same(a TEXT NOT NULL, b TEXT NOT NULL, same INTEGER NOT NULL, PRIMARY KEY(a, b))");
  // "Varios" lo inventaba el escáner (carpetas "VA-..." y compilados): esos discos se vuelven a leer
  // en el próximo escaneo, con lo que digan la carpeta y los tags.
  exec("UPDATE albums SET folder_mtime = 0 WHERE artist = 'Varios'");
  if (meta("scan_v") != std::to_string(kScanVersion) && exec("UPDATE albums SET folder_mtime = 0"))
    set_meta("scan_v", std::to_string(kScanVersion));
  fill_track_artists();
  return true;
}

// Bases escaneadas antes de la fase 7: los temas no tienen artist_id. Se completa una vez, sin
// volver a escanear.
void Db::fill_track_artists() {
  Stmt any(prepare("SELECT 1 FROM tracks WHERE artist_id IS NULL LIMIT 1"));
  if (!any || !any.step_row()) return;
  if (!begin()) return;
  std::vector<std::string> names;
  {
    Stmt q(prepare("SELECT DISTINCT t.artist FROM tracks t JOIN albums al ON al.id = t.album_id "
                   "WHERE t.artist_id IS NULL AND coalesce(t.artist, '') != ''"));
    while (q && q.step_row()) names.push_back(q.col_text(0));
  }
  Stmt up(prepare("UPDATE tracks SET artist_id = ?1 WHERE artist_id IS NULL AND artist = ?2"));
  for (const std::string& n : names) {
    int64_t id = artist_id(n);
    if (!id || !up) continue;
    sqlite3_reset(up.s);
    up.i64(1, id);
    up.text(2, n);
    up.run();
  }
  // Sin artista en el tag: el del disco.
  exec("UPDATE tracks SET artist_id = (SELECT artist_id FROM albums WHERE albums.id = tracks.album_id) "
       "WHERE artist_id IS NULL");
  commit();
}

void Db::close() {
  if (db_) sqlite3_close_v2(db_);
  db_ = nullptr;
}

bool Db::exec(const char* sql) {
  if (!db_) return false;
  char* msg = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &msg) != SQLITE_OK) {
    err_ = msg ? msg : ::t("db.sqlite");
    sqlite3_free(msg);
    return false;
  }
  return true;
}

sqlite3_stmt* Db::prepare(const char* sql) {
  sqlite3_stmt* s = nullptr;
  if (!db_ || sqlite3_prepare_v2(db_, sql, -1, &s, nullptr) != SQLITE_OK) {
    if (db_) err_ = sqlite3_errmsg(db_);
    return nullptr;
  }
  return s;
}

std::map<std::string, KnownAlbum> Db::known_albums(const std::string& root, const std::string& prefix0) {
  std::map<std::string, KnownAlbum> out;
  std::string prefix = rel_to_db(prefix0);
  Stmt q(prepare("SELECT rel_path, folder_mtime, track_count, has_nfo FROM albums WHERE root = ?1 AND "
                 "(?2 = '' OR rel_path = ?2 OR substr(rel_path, 1, length(?2) + 1) = ?2 || '/')"));
  if (!q) return out;
  q.text(1, root);
  q.text(2, prefix);
  while (q.step_row()) {
    KnownAlbum k;
    k.mtime = q.col_i64(1);
    k.tracks = (int)q.col_i64(2);
    k.has_nfo = q.col_i64(3) != 0;
    out[q.col_text(0)] = k;
  }
  return out;
}

int64_t Db::artist_id(const std::string& name) {
  std::string norm = norm_name(name);
  if (norm.empty()) return 0;
  Stmt ins(prepare("INSERT INTO artists(name, norm_name) VALUES(?1, ?2) ON CONFLICT(norm_name) DO NOTHING"));
  if (!ins) return 0;
  ins.text(1, name);
  ins.text(2, norm);
  if (!ins.run()) return 0;
  Stmt sel(prepare("SELECT id FROM artists WHERE norm_name = ?1"));
  sel.text(1, norm);
  return sel.step_row() ? sel.col_i64(0) : 0;
}

bool Db::save_album(const AlbumInfo& a) {
  int64_t artist_id = this->artist_id(a.artist);
  if (!artist_id && !norm_name(a.artist).empty()) return false;
  Stmt up(prepare(
      "INSERT INTO albums(root, rel_path, artist_id, artist, album, year, source, genre, label, format, nfo_text, "
      "has_nfo, track_count, folder_mtime, scanned_at) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15) "
      "ON CONFLICT(root, rel_path) DO UPDATE SET artist_id=excluded.artist_id, artist=excluded.artist, "
      "album=excluded.album, year=excluded.year, source=excluded.source, genre=excluded.genre, "
      "label=excluded.label, format=excluded.format, nfo_text=excluded.nfo_text, has_nfo=excluded.has_nfo, "
      "track_count=excluded.track_count, folder_mtime=excluded.folder_mtime, scanned_at=excluded.scanned_at "
      "RETURNING id"));
  if (!up) return false;
  up.text(1, a.root);
  up.text(2, rel_to_db(a.rel_path));
  if (artist_id) up.i64(3, artist_id);
  else sqlite3_bind_null(up.s, 3);
  up.text_or_null(4, a.artist);
  up.text_or_null(5, a.album);
  up.int_or_null(6, a.year);
  up.text_or_null(7, a.source);
  up.text_or_null(8, a.genre);
  up.text_or_null(9, a.label);
  up.text_or_null(10, a.format);
  up.text_or_null(11, a.nfo_text);
  up.i64(12, a.has_nfo ? 1 : 0);
  up.i64(13, (int64_t)a.tracks.size());
  up.i64(14, a.folder_mtime);
  up.i64(15, (int64_t)std::time(nullptr));
  if (!up.step_row()) {
    err_ = sqlite3_errmsg(db_);
    return false;
  }
  int64_t album_id = up.col_i64(0);
  sqlite3_reset(up.s);

  Stmt del(prepare("DELETE FROM tracks WHERE album_id = ?1"));
  del.i64(1, album_id);
  if (!del.run()) return false;
  Stmt ti(prepare("INSERT INTO tracks(album_id, rel_path, disc, tracknum, title, artist, duration_s, genre, artist_id) "
                  "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9)"));
  if (!ti) return false;
  // Cada tema con su artista: en un compilado, el de cada tema (Nitzer Ebb en el soundtrack de Saw).
  std::map<std::string, int64_t> ids;
  for (const TrackInfo& t : a.tracks) {
    std::string tn = norm_name(t.artist);
    int64_t tid = artist_id;
    if (!tn.empty() && tn != norm_name(a.artist)) {
      auto it = ids.find(tn);
      tid = it != ids.end() ? it->second : (ids[tn] = this->artist_id(t.artist));
    }
    sqlite3_reset(ti.s);
    if (tid) ti.i64(9, tid);
    else sqlite3_bind_null(ti.s, 9);
    ti.i64(1, album_id);
    ti.text(2, rel_to_db(t.rel_path));
    ti.int_or_null(3, t.disc);
    ti.int_or_null(4, t.tracknum);
    ti.text_or_null(5, t.title);
    ti.text_or_null(6, t.artist);
    ti.int_or_null(7, t.duration_s);
    ti.text_or_null(8, t.genre);
    if (!ti.run()) {
      err_ = sqlite3_errmsg(db_);
      return false;
    }
  }
  return true;
}

int Db::remove_missing(const std::string& root, const std::string& prefix, const std::vector<std::string>& seen) {
  std::set<std::string> keep;
  for (const std::string& s : seen) keep.insert(rel_to_db(s));
  std::map<std::string, KnownAlbum> known = known_albums(root, prefix);
  Stmt del(prepare("DELETE FROM albums WHERE root = ?1 AND rel_path = ?2"));
  if (!del) return 0;
  int n = 0;
  for (const auto& k : known) {
    if (keep.count(k.first)) continue;
    sqlite3_reset(del.s);
    del.text(1, root);
    del.text(2, k.first);
    if (del.run()) ++n;
  }
  return n;
}

int Db::remove_root(const std::string& root) {
  Stmt del(prepare("DELETE FROM albums WHERE root = ?1"));
  if (!del) return 0;
  del.text(1, root);
  del.run();
  int n = sqlite3_changes(db_);
  remove_orphan_artists();
  return n;
}

bool Db::move_root(const std::string& old_root, const std::string& new_root, const std::string& rel_of_old) {
  std::string pre = rel_to_db(rel_of_old);
  Stmt up(prepare("UPDATE OR REPLACE albums SET root = ?2, rel_path = CASE WHEN rel_path = '' THEN ?3 "
                  "ELSE ?3 || '/' || rel_path END WHERE root = ?1"));
  if (!up) return false;
  up.text(1, old_root);
  up.text(2, new_root);
  up.text(3, pre);
  return up.run();
}

void Db::remove_orphan_artists() {
  exec("DELETE FROM artists WHERE locked = 0 AND id NOT IN (SELECT artist_id FROM albums WHERE artist_id IS NOT NULL) "
       "AND id NOT IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)");
}

IndexStats Db::stats() {
  IndexStats s;
  Stmt q(prepare("SELECT (SELECT count(*) FROM albums), (SELECT count(*) FROM tracks), "
                 "(SELECT count(*) FROM artists), (SELECT count(*) FROM albums WHERE has_nfo), "
                 "(SELECT count(DISTINCT root) FROM albums), (SELECT coalesce(sum(duration_s), 0) FROM tracks)"));
  if (q && q.step_row()) {
    s.albums = q.col_i64(0);
    s.tracks = q.col_i64(1);
    s.artists = q.col_i64(2);
    s.nfos = q.col_i64(3);
    s.roots = q.col_i64(4);
    s.seconds = q.col_i64(5);
  }
  return s;
}

int64_t Db::album_count(const std::string& root) {
  Stmt q(prepare("SELECT count(*) FROM albums WHERE root = ?1"));
  if (!q) return 0;
  q.text(1, root);
  return q.step_row() ? q.col_i64(0) : 0;
}

bool Db::album_notes(int64_t album_id, AlbumNotes& out) {
  Stmt q(prepare("SELECT label, source, nfo_text FROM albums WHERE id = ?1"));
  if (!q) return false;
  q.i64(1, album_id);
  if (!q.step_row()) return false;
  out.label = q.col_text(0);
  out.source = q.col_text(1);
  out.nfo = q.col_text(2);
  return true;
}

std::vector<ArtistToTag> Db::artists_to_tag() {
  std::vector<ArtistToTag> out;
  // Las que tienen temas: las dueñas de un disco y las de los compilados. "Various Artists" no tiene
  // temas propios: no se etiqueta.
  Stmt q(prepare((std::string("SELECT id, name FROM artists WHERE locked = 0 AND (tagged_at IS NULL OR coalesce(tag_v, 1) < ") +
                 std::to_string(kTagVersion) + ") AND "
                 "id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL) ORDER BY name").c_str()));
  if (!q) return out;
  while (q.step_row()) {
    ArtistToTag a;
    a.id = q.col_i64(0);
    a.name = q.col_text(1);
    out.push_back(std::move(a));
  }
  Stmt al(prepare("SELECT album, year, genre, label, nfo_text FROM albums WHERE artist_id = ?1 ORDER BY year, album"));
  if (!al) return out;
  for (ArtistToTag& a : out) {
    sqlite3_reset(al.s);
    al.i64(1, a.id);
    while (al.step_row()) {
      std::string line = al.col_text(0);
      int64_t year = al.col_i64(1);
      if (year) line += " (" + std::to_string(year) + ")";
      for (int c : {2, 3}) {
        std::string v = al.col_text(c);
        if (!v.empty()) line += " \xC2\xB7 " + v;
      }
      if (a.albums.size() < 8) a.albums.push_back(line);
      if (a.nfo.empty()) a.nfo = al.col_text(4);
    }
  }
  // Los compilados donde aparece, con el tema (el .nfo de un compilado no dice nada de una banda).
  Stmt co(prepare("SELECT al.album, al.year, al.genre, t.title FROM tracks t JOIN albums al ON al.id = t.album_id "
                  "WHERE t.artist_id = ?1 AND (al.artist_id IS NULL OR al.artist_id != ?1) ORDER BY al.year, al.album"));
  if (!co) return out;
  for (ArtistToTag& a : out) {
    sqlite3_reset(co.s);
    co.i64(1, a.id);
    int shown = 0;
    while (co.step_row() && shown < 6) {
      std::string line = "on the compilation " + co.col_text(0);
      int64_t year = co.col_i64(1);
      if (year) line += " (" + std::to_string(year) + ")";
      if (!co.col_text(2).empty()) line += " \xC2\xB7 " + co.col_text(2);
      if (!co.col_text(3).empty()) line += ": " + co.col_text(3);
      a.albums.push_back(line);
      ++shown;
    }
  }
  Stmt dg(prepare("SELECT dname, year, title, genres, styles FROM discogs WHERE artist_id = ?1 ORDER BY dname, year"));
  if (!dg) return out;
  for (ArtistToTag& a : out) {
    sqlite3_reset(dg.s);
    dg.i64(1, a.id);
    while (dg.step_row()) {
      DiscogsRow r;
      r.dname = dg.col_text(0);
      r.year = (int)dg.col_i64(1);
      r.title = dg.col_text(2);
      r.genres = dg.col_text(3);
      r.styles = dg.col_text(4);
      a.discogs.push_back(std::move(r));
    }
  }
  return out;
}

std::vector<std::pair<int64_t, std::string>> Db::band_names(bool unchecked) {
  std::vector<std::pair<int64_t, std::string>> out;
  Stmt q(prepare(unchecked ? "SELECT id, name FROM artists WHERE dg_at IS NULL AND "
                             "id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)"
                           : "SELECT id, name FROM artists WHERE id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)"));
  if (!q) return out;
  while (q.step_row()) out.push_back({q.col_i64(0), q.col_text(1)});
  return out;
}

int Db::discogs_unchecked() {
  Stmt q(prepare("SELECT count(*) FROM artists WHERE dg_at IS NULL AND locked = 0 AND "
                 "id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)"));
  return q && q.step_row() ? (int)q.col_i64(0) : 0;
}

bool Db::save_discogs(const std::vector<std::pair<int64_t, DiscogsRow>>& rows, const std::vector<int64_t>& checked,
                      bool full) {
  if (!begin()) return false;
  bool ok = true;
  if (full) ok = exec("DELETE FROM discogs");
  {
    Stmt del(prepare("DELETE FROM discogs WHERE artist_id = ?1"));
    Stmt mark(prepare("UPDATE artists SET dg_at = ?2 WHERE id = ?1"));
    Stmt ins(prepare("INSERT INTO discogs(artist_id, dname, year, title, genres, styles) VALUES(?1, ?2, ?3, ?4, ?5, ?6)"));
    ok = ok && del && mark && ins;
    int64_t now = (int64_t)std::time(nullptr);
    for (size_t i = 0; ok && i < checked.size(); ++i) {
      if (!full) {
        sqlite3_reset(del.s);
        del.i64(1, checked[i]);
        ok = del.run();
      }
      sqlite3_reset(mark.s);
      mark.i64(1, checked[i]);
      mark.i64(2, now);
      ok = ok && mark.run();
    }
    for (size_t i = 0; ok && i < rows.size(); ++i) {
      const DiscogsRow& r = rows[i].second;
      sqlite3_reset(ins.s);
      ins.i64(1, rows[i].first);
      ins.text(2, r.dname);
      ins.int_or_null(3, r.year);
      ins.text(4, r.title);
      ins.text_or_null(5, r.genres);
      ins.text_or_null(6, r.styles);
      ok = ins.run();
    }
    // Las que tienen datos nuevos de Discogs se vuelven a etiquetar (las corregidas a mano no).
    Stmt requeue(prepare("UPDATE artists SET tag_v = NULL WHERE id = ?1 AND locked = 0"));
    ok = ok && requeue;
    std::set<int64_t> seen;
    for (size_t i = 0; ok && i < rows.size(); ++i) {
      if (!seen.insert(rows[i].first).second) continue;
      sqlite3_reset(requeue.s);
      requeue.i64(1, rows[i].first);
      ok = requeue.run();
    }
  }
  if (!ok) {
    std::string e = err_.empty() ? sqlite3_errmsg(db_) : err_;
    rollback();
    err_ = e;
    return false;
  }
  return commit();
}

std::string Db::meta(const std::string& key) {
  Stmt q(prepare("SELECT value FROM meta WHERE key = ?1"));
  if (!q) return "";
  q.text(1, key);
  return q.step_row() ? q.col_text(0) : "";
}

bool Db::set_meta(const std::string& key, const std::string& value) {
  Stmt q(prepare("INSERT OR REPLACE INTO meta(key, value) VALUES(?1, ?2)"));
  if (!q) return false;
  q.text(1, key);
  q.text(2, value);
  return q.run();
}

bool Db::set_artist_tags(int64_t id, const std::string& genres, const std::string& country, const std::string& notes) {
  Stmt q(prepare((std::string("UPDATE artists SET genres = ?2, country = ?3, notes = ?4, tagged_at = ?5, tag_v = ") +
                 std::to_string(kTagVersion) + " WHERE id = ?1 AND locked = 0").c_str()));
  if (!q) return false;
  q.i64(1, id);
  q.text_or_null(2, genres);
  q.text_or_null(3, country);
  q.text_or_null(4, notes);
  q.i64(5, (int64_t)std::time(nullptr));
  return q.run();
}

bool Db::band_info(const std::string& name, BandInfo* out) {
  Stmt sel(prepare("SELECT id, name, coalesce(genres, ''), coalesce(country, ''), coalesce(notes, ''), locked, "
                   "coalesce(wiki, ''), coalesce(wiki_at, 0), wiki_img FROM artists WHERE norm_name = "
                   // otro nombre del mismo artista (artist_same): el que queda
                   "coalesce((SELECT a FROM artist_same WHERE b = ?1 AND same = 1 AND a IN (SELECT norm_name FROM artists)), ?1)"));
  if (!sel) return false;
  sel.text(1, norm_name(name));
  if (!sel.step_row()) return false;
  out->id = sel.col_i64(0);
  out->name = sel.col_text(1);
  out->genres = sel.col_text(2);
  out->country = sel.col_text(3);
  out->notes = sel.col_text(4);
  out->locked = sel.col_i64(5) != 0;
  out->wiki = sel.col_text(6);
  out->wiki_at = sel.col_i64(7);
  out->has_img = sqlite3_column_type(sel.s, 8) != SQLITE_NULL;
  out->wiki_img = sel.col_text(8);
  out->discogs.clear();
  Stmt dg(prepare("SELECT coalesce(year, 0), title FROM discogs WHERE artist_id = ?1 AND coalesce(title, '') <> '' "
                  "ORDER BY year, title"));
  if (dg) {
    dg.i64(1, out->id);
    while (dg.step_row()) out->discogs.push_back({(int)dg.col_i64(0), dg.col_text(1)});
  }
  return true;
}

bool Db::album_extra(int64_t id, AlbumExtra* out) {
  Stmt sel(prepare("SELECT coalesce(label, ''), coalesce(format, ''), coalesce(source, ''), coalesce(wiki, ''), "
                   "coalesce(wiki_at, 0), coalesce(artist_id, 0) FROM albums WHERE id = ?1"));
  if (!sel) return false;
  sel.i64(1, id);
  if (!sel.step_row()) return false;
  out->label = sel.col_text(0);
  out->format = sel.col_text(1);
  out->source = sel.col_text(2);
  out->wiki = sel.col_text(3);
  out->wiki_at = sel.col_i64(4);
  int64_t artist = sel.col_i64(5);
  out->discogs.clear();
  Stmt dg(prepare("SELECT coalesce(year, 0), coalesce(title, ''), coalesce(genres, ''), coalesce(styles, '') "
                  "FROM discogs WHERE artist_id = ?1"));
  if (dg && artist) {
    dg.i64(1, artist);
    while (dg.step_row()) {
      AlbumExtra::Release r;
      r.year = (int)dg.col_i64(0);
      r.title = dg.col_text(1);
      r.genres = dg.col_text(2);
      r.styles = dg.col_text(3);
      out->discogs.push_back(r);
    }
  }
  return true;
}

bool Db::lyrics(const std::string& key, std::string* text, std::string* source, int64_t* at) {
  Stmt q(prepare("SELECT text, source, at FROM lyrics WHERE key = ?1"));
  if (!q) return false;
  q.text(1, key);
  if (!q.step_row()) return false;
  *text = q.col_text(0);
  if (source) *source = q.col_text(1);
  if (at) *at = q.col_i64(2);
  return true;
}

bool Db::set_lyrics(const std::string& key, const std::string& text, const std::string& source) {
  Stmt up(prepare("INSERT OR REPLACE INTO lyrics(key, text, source, at) VALUES(?1, ?2, ?3, ?4)"));
  if (!up) return false;
  up.text(1, key);
  up.text(2, text);
  up.text(3, source);
  up.i64(4, (int64_t)std::time(nullptr));
  return up.run();
}

bool Db::set_album_wiki(int64_t id, const std::string& wiki) {
  Stmt up(prepare("UPDATE albums SET wiki = ?2, wiki_at = ?3 WHERE id = ?1"));
  if (!up) return false;
  up.i64(1, id);
  up.text(2, wiki);
  up.i64(3, (int64_t)std::time(nullptr));
  return up.run();
}

bool Db::set_band_wiki(int64_t id, const std::string& wiki, const std::string& img) {
  Stmt up(prepare("UPDATE artists SET wiki = ?2, wiki_at = ?3, wiki_img = ?4 WHERE id = ?1"));
  if (!up) return false;
  up.i64(1, id);
  up.text(2, wiki);
  up.i64(3, (int64_t)std::time(nullptr));
  up.text(4, img);
  return up.run();
}

bool Db::fix_artist(const std::string& name, const std::string* genres, const std::string* country,
                    const std::string* notes, std::string* real_name) {
  Stmt sel(prepare("SELECT id, name FROM artists WHERE norm_name = ?1"));
  if (!sel) return false;
  sel.text(1, norm_name(name));
  if (!sel.step_row()) return false;
  int64_t id = sel.col_i64(0);
  if (real_name) *real_name = sel.col_text(1);
  Stmt up(prepare("UPDATE artists SET genres = coalesce(?2, genres), country = coalesce(?3, country), "
                  "notes = coalesce(?4, notes), locked = 1, tagged_at = coalesce(tagged_at, ?5) WHERE id = ?1"));
  if (!up) return false;
  up.i64(1, id);
  auto opt = [&](int i, const std::string* v) {
    if (v) up.text(i, *v);
    else sqlite3_bind_null(up.s, i);
  };
  opt(2, genres);
  opt(3, country);
  opt(4, notes);
  up.i64(5, (int64_t)std::time(nullptr));
  return up.run();
}

int64_t Db::add_moment(const std::string& path, int pos_s, const std::string& title, const std::string& note) {
  Stmt q(prepare("INSERT INTO moments(path, pos_s, title, note, created) VALUES(?1, ?2, ?3, ?4, ?5)"));
  if (!q) return 0;
  q.text(1, path);
  q.i64(2, pos_s);
  q.text_or_null(3, title);
  q.text_or_null(4, note);
  q.i64(5, (int64_t)std::time(nullptr));
  return q.run() ? sqlite3_last_insert_rowid(db_) : 0;
}

bool Db::moment(int64_t id, std::string* path, int* pos_s) {
  Stmt q(prepare("SELECT path, pos_s FROM moments WHERE id = ?1"));
  if (!q) return false;
  q.i64(1, id);
  if (!q.step_row()) return false;
  *path = q.col_text(0);
  *pos_s = (int)q.col_i64(1);
  return true;
}

std::vector<ArtistRow> Db::artist_rows() {
  std::vector<ArtistRow> out;
  Stmt q(prepare("SELECT ar.id, ar.name, ar.genres, ar.country, ar.notes, ar.locked, ar.tagged_at IS NOT NULL, "
                 "(SELECT count(DISTINCT album_id) FROM tracks WHERE artist_id = ar.id) FROM artists ar ORDER BY ar.name"));
  if (!q) return out;
  while (q.step_row()) {
    ArtistRow r;
    r.id = q.col_i64(0);
    r.name = q.col_text(1);
    r.genres = q.col_text(2);
    r.country = q.col_text(3);
    r.notes = q.col_text(4);
    r.locked = q.col_i64(5) != 0;
    r.tagged = q.col_i64(6) != 0;
    r.albums = (int)q.col_i64(7);
    out.push_back(std::move(r));
  }
  return out;
}

void Db::tag_counts(int& total, int& tagged) {
  total = tagged = 0;
  Stmt q(prepare((std::string("SELECT count(*), coalesce(sum((tagged_at IS NOT NULL AND coalesce(tag_v, 1) >= ") +
                 std::to_string(kTagVersion) + ") OR locked), 0) FROM artists WHERE "
                 "id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)").c_str()));
  if (q && q.step_row()) {
    total = (int)q.col_i64(0);
    tagged = (int)q.col_i64(1);
  }
}

std::vector<SameArtistRow> Db::artists_for_same() {
  std::vector<SameArtistRow> out;
  Stmt q(prepare("SELECT ar.id, ar.name, ar.norm_name, coalesce(ar.wd, ''), "
                 "(SELECT group_concat(coalesce(album, '') || CASE WHEN coalesce(year, 0) > 0 THEN ' (' || year || ')' ELSE '' END, '; ') "
                 " FROM (SELECT album, year FROM albums WHERE artist_id = ar.id ORDER BY year LIMIT 8)), "
                 "(SELECT count(*) FROM tracks t JOIN albums al ON al.id = t.album_id WHERE t.artist_id = ar.id "
                 " AND coalesce(al.artist_id, 0) <> ar.id) "
                 "FROM artists ar WHERE ar.id IN (SELECT artist_id FROM tracks WHERE artist_id IS NOT NULL)"));
  if (!q) return out;
  while (q.step_row()) {
    SameArtistRow r;
    r.id = q.col_i64(0);
    r.name = q.col_text(1);
    r.norm = q.col_text(2);
    r.wd = q.col_text(3);
    r.albums = q.col_text(4);
    r.loose = (int)q.col_i64(5);
    out.push_back(std::move(r));
  }
  return out;
}

std::vector<std::tuple<std::string, std::string, bool>> Db::same_decisions() {
  std::vector<std::tuple<std::string, std::string, bool>> out;
  Stmt q(prepare("SELECT a, b, same FROM artist_same"));
  if (!q) return out;
  while (q.step_row()) out.emplace_back(q.col_text(0), q.col_text(1), q.col_i64(2) != 0);
  return out;
}

bool Db::save_same(const std::string& main_norm, const std::string& other_norm, bool same) {
  // Un par se guarda una vez: si estaba al revés, se borra.
  Stmt del(prepare("DELETE FROM artist_same WHERE a = ?2 AND b = ?1"));
  if (del) {
    del.text(1, main_norm);
    del.text(2, other_norm);
    del.run();
  }
  Stmt q(prepare("INSERT OR REPLACE INTO artist_same(a, b, same) VALUES(?1, ?2, ?3)"));
  if (!q) return false;
  q.text(1, main_norm);
  q.text(2, other_norm);
  q.i64(3, same ? 1 : 0);
  return q.run();
}

bool Db::reset_llm_tags() {
  return exec("UPDATE artists SET genres = NULL, country = NULL, notes = NULL, tagged_at = NULL, tag_v = NULL "
              "WHERE locked = 0") &&
         exec("DELETE FROM artist_same") &&
         exec("DELETE FROM meta WHERE key = 'tag_run'");  // la pasada nueva empieza de cero
}

bool db_check(const std::string& path, std::string* why) {
  if (!file_info(path).exists) return true;
  sqlite3* db = nullptr;
  if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
    if (why) *why = db ? sqlite3_errmsg(db) : "open";
    sqlite3_close(db);
    return false;
  }
  sqlite3_busy_timeout(db, 5000);
  std::string res;
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db, "PRAGMA quick_check", -1, &st, nullptr) == SQLITE_OK) {
    if (sqlite3_step(st) == SQLITE_ROW) {
      const unsigned char* s = sqlite3_column_text(st, 0);
      res = s ? (const char*)s : "";
    } else {
      res = sqlite3_errmsg(db);
    }
  } else {
    res = sqlite3_errmsg(db);
  }
  int code = sqlite3_errcode(db) & 0xff;
  sqlite3_finalize(st);
  // Otro bicho abierto (o el escáner) escribiendo: ocupado no es roto.
  bool ok = res == "ok" || code == SQLITE_BUSY || code == SQLITE_LOCKED;
  if (ok) sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", nullptr, nullptr, nullptr);
  sqlite3_close(db);
  if (!ok && why) *why = res;
  return ok;
}
