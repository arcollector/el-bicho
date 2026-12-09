#include "scan/db.h"

#include <sqlite3.h>

#include <ctime>
#include <set>

#include "core/strutil.h"
#include "os/fs.h"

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
    err_ = db_ ? sqlite3_errmsg(db_) : "no pude abrir la base";
    if (err) *err = err_;
    close();
    return false;
  }
  sqlite3_busy_timeout(db_, 10000);  // el escáner y la ventana escriben a la vez
  // WAL: la ventana puede leer mientras el escáner escribe.
  exec("PRAGMA journal_mode=WAL");
  exec("PRAGMA foreign_keys=ON");
  if (!exec(kSchema)) {
    if (err) *err = err_;
    close();
    return false;
  }
  return true;
}

void Db::close() {
  if (db_) sqlite3_close_v2(db_);
  db_ = nullptr;
}

bool Db::exec(const char* sql) {
  if (!db_) return false;
  char* msg = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &msg) != SQLITE_OK) {
    err_ = msg ? msg : "error de SQLite";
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

bool Db::save_album(const AlbumInfo& a) {
  int64_t artist_id = 0;
  std::string norm = norm_name(a.artist);
  if (!norm.empty()) {
    Stmt ins(prepare("INSERT INTO artists(name, norm_name) VALUES(?1, ?2) ON CONFLICT(norm_name) DO NOTHING"));
    if (!ins) return false;
    ins.text(1, a.artist);
    ins.text(2, norm);
    if (!ins.run()) return false;
    Stmt sel(prepare("SELECT id FROM artists WHERE norm_name = ?1"));
    sel.text(1, norm);
    if (sel.step_row()) artist_id = sel.col_i64(0);
  }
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
  Stmt ti(prepare("INSERT INTO tracks(album_id, rel_path, disc, tracknum, title, artist, duration_s, genre) "
                  "VALUES(?1,?2,?3,?4,?5,?6,?7,?8)"));
  if (!ti) return false;
  for (const TrackInfo& t : a.tracks) {
    sqlite3_reset(ti.s);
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
  exec("DELETE FROM artists WHERE locked = 0 AND id NOT IN (SELECT artist_id FROM albums WHERE artist_id IS NOT NULL)");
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
