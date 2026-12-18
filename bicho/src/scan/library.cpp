#include "scan/library.h"
#include "scan/remote.h"

#include <sqlite3.h>

#include <map>

#include "core/strutil.h"
#include "os/fs.h"
#include "scan/db.h"

namespace {

std::string col(sqlite3_stmt* s, int i) {
  const unsigned char* t = sqlite3_column_text(s, i);
  return t ? std::string((const char*)t, (size_t)sqlite3_column_bytes(s, i)) : std::string();
}

}  // namespace

std::string path_key(const std::string& p) {
  std::string k = clean_path(p);
#ifdef _WIN32
  // Mayúsculas → minúsculas en ASCII y en Latin-1 (suficiente para rutas en castellano).
  std::string out;
  size_t i = 0;
  while (i < k.size()) {
    uint32_t cp = utf8_next(k, i);
    if (cp == '/') cp = '\\';
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7)) cp += 0x20;
    utf8_put(out, cp);
  }
  return out;
#else
  return k;
#endif
}

void Library::clear() {
  albums.clear();
  tracks.clear();
  bands.clear();
  by_path_.clear();
  track_by_id_.clear();
  album_by_id_.clear();
}

bool Library::load(Db& db) {
  clear();
  sqlite3* h = db.raw();
  if (!h) return false;
  std::map<int64_t, int> album_of, band_of;
  sqlite3_stmt* s = nullptr;
  // Las bandas (fase 7: con sus etiquetas, si ya las tienen).
  // Los que el LLM dijo que son el mismo artista escrito distinto van juntos, con el nombre que queda.
  if (sqlite3_prepare_v2(h, "SELECT id, name, genres, country, notes, norm_name FROM artists", -1, &s, nullptr) != SQLITE_OK) return false;
  struct Row {
    int64_t id;
    LibBand b;
    std::string norm;
  };
  std::vector<Row> rows;
  std::map<std::string, size_t> row_of;  // norm_name → rows
  while (sqlite3_step(s) == SQLITE_ROW) {
    row_of[col(s, 5)] = rows.size();
    rows.push_back({sqlite3_column_int64(s, 0), {col(s, 1), col(s, 2), col(s, 3), col(s, 4), {}}, col(s, 5)});
  }
  sqlite3_finalize(s);
  std::map<std::string, std::string> main_of;  // otro nombre → el que queda
  if (sqlite3_prepare_v2(h, "SELECT a, b FROM artist_same WHERE same = 1", -1, &s, nullptr) == SQLITE_OK) {
    while (sqlite3_step(s) == SQLITE_ROW) main_of[col(s, 1)] = col(s, 0);
    sqlite3_finalize(s);
  }
  auto main_row = [&](size_t r) {
    for (int k = 0; k < 8; ++k) {  // en cadena (a → b → c), sin dar vueltas para siempre
      auto m = main_of.find(rows[r].norm);
      if (m == main_of.end()) break;
      auto it = row_of.find(m->second);
      if (it == row_of.end() || it->second == r) break;
      r = it->second;
    }
    return r;
  };
  std::vector<int> index_of(rows.size(), -1);
  for (size_t r = 0; r < rows.size(); ++r)
    if (main_row(r) == r) {
      index_of[r] = (int)bands.size();
      bands.push_back(rows[r].b);
    }
  for (size_t r = 0; r < rows.size(); ++r) {
    size_t m = main_row(r);
    if (index_of[m] < 0) {  // una cadena que da la vuelta: queda solo
      index_of[m] = (int)bands.size();
      bands.push_back(rows[m].b);
    }
    if (m != r) bands[index_of[m]].aliases.push_back(rows[r].b.name);
    band_of[rows[r].id] = index_of[m];
  }
  auto band = [&](int i) {
    if (sqlite3_column_type(s, i) == SQLITE_NULL) return -1;
    auto it = band_of.find(sqlite3_column_int64(s, i));
    return it == band_of.end() ? -1 : it->second;
  };
  if (sqlite3_prepare_v2(h, "SELECT id, root, rel_path, artist, album, genre, year, artist_id, format FROM albums ORDER BY artist, year, album",
                         -1, &s, nullptr) != SQLITE_OK)
    return false;
  while (sqlite3_step(s) == SQLITE_ROW) {
    LibAlbum a;
    a.id = sqlite3_column_int64(s, 0);
    a.root = col(s, 1);
    a.rel_path = col(s, 2);
    a.artist = col(s, 3);
    a.album = col(s, 4);
    a.genre = col(s, 5);
    a.year = sqlite3_column_int(s, 6);
    a.band = band(7);
    a.format = col(s, 8);
    a.norm_artist = norm_name(a.artist);
    a.norm_album = norm_name(a.album);
    album_of[a.id] = (int)albums.size();
    albums.push_back(std::move(a));
  }
  sqlite3_finalize(s);
  if (sqlite3_prepare_v2(h, "SELECT album_id, rel_path, title, artist, disc, tracknum, duration_s, artist_id, id FROM tracks "
                            "ORDER BY album_id, disc, tracknum, rel_path",
                         -1, &s, nullptr) != SQLITE_OK)
    return false;
  while (sqlite3_step(s) == SQLITE_ROW) {
    auto it = album_of.find(sqlite3_column_int64(s, 0));
    if (it == album_of.end()) continue;
    LibTrack t;
    t.album = it->second;
    t.rel_path = rel_from_db(col(s, 1));
    t.title = col(s, 2);
    t.artist = col(s, 3);
    t.disc = sqlite3_column_int(s, 4);
    t.tracknum = sqlite3_column_int(s, 5);
    t.duration_s = sqlite3_column_int(s, 6);
    t.band = band(7);
    if (t.band < 0) t.band = albums[t.album].band;
    t.id = sqlite3_column_int64(s, 8);
    t.norm_title = norm_name(t.title);
    t.norm_artist = norm_name(t.artist);
    albums[t.album].tracks.push_back((int)tracks.size());
    tracks.push_back(std::move(t));
  }
  sqlite3_finalize(s);
  for (size_t i = 0; i < tracks.size(); ++i) {
    by_path_[path_key(track_key((int)i))] = (int)i;
    track_by_id_[tracks[i].id] = (int)i;
  }
  for (size_t i = 0; i < albums.size(); ++i) album_by_id_[albums[i].id] = (int)i;
  return true;
}

const LibBand& Library::band_of_album(int a) const {
  static const LibBand none;
  int b = a >= 0 && a < (int)albums.size() ? albums[a].band : -1;
  return b >= 0 ? bands[b] : none;
}

const LibBand& Library::band_of_track(int t) const {
  static const LibBand none;
  int b = t >= 0 && t < (int)tracks.size() ? tracks[t].band : -1;
  return b >= 0 ? bands[b] : none;
}

bool Library::is_remote(int album) const { return is_remote_root(albums[album].root); }

bool Library::remote_as_mp3(int track) const {
  const LibAlbum& a = albums[tracks[track].album];
  return is_remote_root(a.root) && a.format != "mp3";
}

std::string Library::track_key(int track) const {
  const LibTrack& t = tracks[track];
  const LibAlbum& a = albums[t.album];
  if (is_remote_root(a.root)) return a.root + "#" + t.rel_path;
  return track_path(track);
}

std::string Library::playable(const std::string& key) const {
  if (!is_remote_root(key)) return key;
  int t = find_path(key);
  if (t >= 0) return track_path(t);
  size_t hash = key.rfind('#');
  return hash == std::string::npos ? "" : remote_stream_url(key.substr(0, hash), key.substr(hash + 1), true);
}

std::string Library::album_dir(int album) const {
  const LibAlbum& a = albums[album];
  if (is_remote_root(a.root)) return a.root;
  return a.rel_path.empty() ? a.root : join_path(a.root, rel_from_db(a.rel_path));
}

std::string Library::track_path(int track) const {
  const LibTrack& t = tracks[track];
  const LibAlbum& a = albums[t.album];
  if (is_remote_root(a.root)) return remote_stream_url(a.root, t.rel_path, a.format != "mp3");
  return join_path(album_dir(t.album), t.rel_path);
}

int Library::find_path(const std::string& path) const {
  std::string key = remote_key_of_url(path);
  auto it = by_path_.find(path_key(key.empty() ? path : key));
  return it == by_path_.end() ? -1 : it->second;
}

int Library::track_index(int64_t id) const {
  auto it = track_by_id_.find(id);
  return it == track_by_id_.end() ? -1 : it->second;
}

int Library::album_index(int64_t id) const {
  auto it = album_by_id_.find(id);
  return it == album_by_id_.end() ? -1 : it->second;
}
