#include "web/webdb.h"

#include <sqlite3.h>

#include <cstdio>
#include <set>
#include <unordered_set>
#include <vector>

#include "os/fs.h"
#include "scan/discogs.h"

namespace {

std::string join(const std::vector<std::string>& v) {
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : "; ") + s;
  return out;
}

struct Stmt {
  sqlite3_stmt* s = nullptr;
  Stmt(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &s, nullptr); }
  ~Stmt() { sqlite3_finalize(s); }
  explicit operator bool() const { return s != nullptr; }
  void i64(int i, int64_t v) { sqlite3_bind_int64(s, i, v); }
  void text(int i, const std::string& v) { sqlite3_bind_text(s, i, v.data(), (int)v.size(), SQLITE_TRANSIENT); }
  bool run() {
    int rc = sqlite3_step(s);
    sqlite3_reset(s);
    return rc == SQLITE_DONE;
  }
};

}  // namespace

const char* webdb_schema_for_llm() {
  return R"S(SQLite database built from the Discogs data dump (one row per "master" release, i.e. an album, EP or single
with all its editions grouped). Tables:
- artists(id INTEGER PRIMARY KEY, name TEXT, dname TEXT): name without Discogs' "(3)" suffix for namesakes; dname as
  Discogs writes it. Index on name (COLLATE NOCASE).
- albums(id INTEGER PRIMARY KEY, title TEXT, year INTEGER (0 = unknown), artist TEXT (the credit as shown, e.g.
  "Napalm Death" or "Various"), genres TEXT, styles TEXT ("; "-separated, e.g. "Rock; Electronic" and
  "Grindcore; Death Metal")). Index on year.
- album_artists(album_id, artist_id): who made each album. Indexed both ways.
- album_genres(genre TEXT, album_id) and album_styles(style TEXT, album_id): one row per genre / style, indexed by
  genre / style then album. Use these to filter (exact, case-sensitive Discogs names: "Grindcore", "Euro House",
  "Cumbia", "Black Metal", "Hip Hop"...). If unsure of the exact name, look it up first:
  SELECT style, COUNT(*) FROM album_styles WHERE style LIKE '%grind%' GROUP BY style.
- videos(yt TEXT, album_id, title TEXT, duration INTEGER seconds, official INTEGER): YouTube videos attached to the
  album. yt is the 11-character video id. title is the video title (usually the song, sometimes "Artist - Song" or a
  full album upload). official = 1 means YouTube's own upload of the label's recording ("Provided to YouTube by"),
  the best choice for a song. duration > 900 is usually a full album or a long mix. Indexed by album_id and yt.
Discogs genre names: Blues, Brass & Military, Children's, Classical, Electronic, Folk, World, & Country, Funk / Soul,
Hip Hop, Jazz, Latin, Non-Music, Pop, Reggae, Rock, Stage & Screen. Countries are not in this database.)S";
}

bool webdb_build(const std::string& gz_path, const std::string& db_path, const std::atomic<bool>* cancel,
                 const std::function<void(int64_t, int64_t, const WebDbStats&)>& progress, WebDbStats* out,
                 std::string* err) {
  auto fail = [&](const std::string& e) {
    if (err) *err = e;
    return false;
  };
  std::string tmp = db_path + ".new";
  std::remove(tmp.c_str());
  sqlite3* db = nullptr;
  if (sqlite3_open(tmp.c_str(), &db) != SQLITE_OK) {
    std::string e = db ? sqlite3_errmsg(db) : "sqlite";
    sqlite3_close(db);
    return fail("can't create " + tmp + ": " + e);
  }
  auto exec = [&](const char* sql) { return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK; };
  exec("PRAGMA journal_mode = OFF");
  exec("PRAGMA synchronous = OFF");
  exec("PRAGMA page_size = 8192");
  bool ok = exec("CREATE TABLE artists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, dname TEXT NOT NULL)") &&
            exec("CREATE TABLE albums(id INTEGER PRIMARY KEY, title TEXT NOT NULL, year INTEGER NOT NULL, "
                 "artist TEXT NOT NULL, genres TEXT NOT NULL, styles TEXT NOT NULL)") &&
            exec("CREATE TABLE album_artists(album_id INTEGER NOT NULL, artist_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE album_genres(genre TEXT NOT NULL, album_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE album_styles(style TEXT NOT NULL, album_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE videos(yt TEXT NOT NULL, album_id INTEGER NOT NULL, title TEXT NOT NULL, "
                 "duration INTEGER NOT NULL, official INTEGER NOT NULL)") &&
            exec("BEGIN");
  if (!ok) {
    std::string e = sqlite3_errmsg(db);
    sqlite3_close(db);
    return fail(e);
  }
  WebDbStats st;
  std::unordered_set<int64_t> artists_seen;
  {
    Stmt ins_artist(db, "INSERT INTO artists(id, name, dname) VALUES(?1, ?2, ?3)");
    Stmt ins_album(db, "INSERT OR IGNORE INTO albums(id, title, year, artist, genres, styles) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    Stmt ins_aa(db, "INSERT INTO album_artists(album_id, artist_id) VALUES(?1, ?2)");
    Stmt ins_genre(db, "INSERT INTO album_genres(genre, album_id) VALUES(?1, ?2)");
    Stmt ins_style(db, "INSERT INTO album_styles(style, album_id) VALUES(?1, ?2)");
    Stmt ins_video(db, "INSERT INTO videos(yt, album_id, title, duration, official) VALUES(?1, ?2, ?3, ?4, ?5)");
    auto each = [&](std::string_view xml) {
      ++st.masters;
      DiscogsMaster m;
      if (!discogs_parse_master(xml, m, true) || m.id <= 0) return;
      std::string credit = !m.credit.empty() ? m.credit : discogs_base_name(m.artists[0]);
      ins_album.i64(1, m.id);
      ins_album.text(2, m.title);
      ins_album.i64(3, m.year);
      ins_album.text(4, credit);
      ins_album.text(5, join(m.genres));
      ins_album.text(6, join(m.styles));
      ins_album.run();
      ++st.albums;
      std::set<int64_t> mine;
      for (size_t i = 0; i < m.artists.size(); ++i) {
        int64_t aid = i < m.artist_ids.size() ? m.artist_ids[i] : 0;
        if (aid <= 0 || !mine.insert(aid).second) continue;
        if (artists_seen.insert(aid).second) {
          ins_artist.i64(1, aid);
          ins_artist.text(2, discogs_base_name(m.artists[i]));
          ins_artist.text(3, m.artists[i]);
          ins_artist.run();
          ++st.artists;
        }
        ins_aa.i64(1, m.id);
        ins_aa.i64(2, aid);
        ins_aa.run();
      }
      for (const std::string& g : std::set<std::string>(m.genres.begin(), m.genres.end())) {
        ins_genre.text(1, g);
        ins_genre.i64(2, m.id);
        ins_genre.run();
      }
      for (const std::string& s : std::set<std::string>(m.styles.begin(), m.styles.end())) {
        ins_style.text(1, s);
        ins_style.i64(2, m.id);
        ins_style.run();
      }
      std::set<std::string> vids;
      for (const DiscogsVideo& v : m.videos) {
        if (!vids.insert(v.yt).second) continue;
        ins_video.text(1, v.yt);
        ins_video.i64(2, m.id);
        ins_video.text(3, v.title);
        ins_video.i64(4, v.duration);
        ins_video.i64(5, v.official ? 1 : 0);
        ins_video.run();
        ++st.videos;
        if (v.official) ++st.official;
      }
    };
    auto report = [&](int64_t bytes, int64_t total) {
      if (progress) progress(bytes, total, st);
    };
    if (!discogs_each(gz_path, cancel, each, report, err)) {
      sqlite3_close(db);
      std::remove(tmp.c_str());
      return false;
    }
  }
  ok = exec("COMMIT") &&
       exec("CREATE INDEX artists_name ON artists(name COLLATE NOCASE)") &&
       exec("CREATE INDEX albums_year ON albums(year)") &&
       exec("CREATE INDEX album_artists_album ON album_artists(album_id)") &&
       exec("CREATE INDEX album_artists_artist ON album_artists(artist_id)") &&
       exec("CREATE INDEX album_genres_genre ON album_genres(genre, album_id)") &&
       exec("CREATE INDEX album_genres_album ON album_genres(album_id)") &&
       exec("CREATE INDEX album_styles_style ON album_styles(style, album_id)") &&
       exec("CREATE INDEX album_styles_album ON album_styles(album_id)") &&
       exec("CREATE INDEX videos_album ON videos(album_id)") &&
       exec("CREATE INDEX videos_yt ON videos(yt)") &&
       exec("ANALYZE");
  if (!ok) {
    std::string e = sqlite3_errmsg(db);
    sqlite3_close(db);
    return fail(e);
  }
  sqlite3_close(db);
  if (st.albums == 0) return fail("no <master> in " + gz_path + ": is it the masters dump?");
  std::remove(db_path.c_str());
  if (std::rename(tmp.c_str(), db_path.c_str()) != 0) return fail("can't rename " + tmp + " to " + db_path);
  if (out) *out = st;
  return true;
}
