#include "web/webdb.h"

#include <sqlite3.h>

#include <cstdio>
#include <set>
#include <unordered_set>
#include <vector>

#include "os/fs.h"
#include "scan/discogs.h"

namespace {

const size_t kMaxProfile = 400;  // de la bio alcanza el principio: quién es, de dónde, qué toca

std::string join(const std::vector<std::string>& v) {
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : "; ") + s;
  return out;
}

// Corta en `max` bytes sin partir una letra de UTF-8.
std::string cut_utf8(const std::string& s, size_t max) {
  if (s.size() <= max) return s;
  size_t n = max;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
  return s.substr(0, n) + "...";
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
  return R"S(SQLite database built from the Discogs data dumps. One row per album (a "master": an album, EP or single with
all its editions grouped), plus singles, demos and small pressings that have no master (negative album ids). Tables:
- artists(id INTEGER PRIMARY KEY, name TEXT, dname TEXT, country TEXT, profile TEXT): name without Discogs' "(3)"
  suffix for namesakes; dname as Discogs writes it. country: where most of the artist's records were released
  ('' if unknown), the best way to find bands from a country. profile: the start of the artist's bio (often says
  where they are from and what they play; may hold Discogs links like [a=Name] or [l=Label]). Indexes on
  name (COLLATE NOCASE) and country.
- albums(id INTEGER PRIMARY KEY, title TEXT, year INTEGER (0 = unknown), artist TEXT (the credit as shown, e.g.
  "Napalm Death" or "Various"), genres TEXT, styles TEXT ("; "-separated, e.g. "Rock; Electronic" and
  "Grindcore; Death Metal"), country TEXT (where this edition was released, '' if unknown), labels TEXT,
  formats TEXT ("; "-separated, e.g. "Relapse Records" and "Vinyl; Cassette")). Indexes on year and country.
- album_artists(album_id, artist_id): who made each album. Indexed both ways.
- album_genres(genre TEXT, album_id), album_styles(style TEXT, album_id), album_labels(label TEXT, album_id): one row
  per genre / style / label, indexed by genre / style / label then album, and by album. Use these to filter (exact,
  case-sensitive Discogs names: "Grindcore", "Euro House", "Cumbia", "Black Metal", "Hip Hop"...). If unsure of the
  exact name, look it up first: SELECT style, COUNT(*) FROM album_styles WHERE style LIKE '%grind%' GROUP BY style.
- videos(yt TEXT, album_id, title TEXT, duration INTEGER seconds, official INTEGER): YouTube videos attached to the
  album. yt is the 11-character video id. title is the video title (usually the song, sometimes "Artist - Song" or a
  full album upload). official = 1 means YouTube's own upload of the label's recording ("Provided to YouTube by"),
  the best choice for a song. duration > 900 is usually a full album or a long mix. Indexed by album_id and yt.
- artist_members(group_id, member_id, member TEXT): the members of a band (group_id = the band's artists.id, member =
  the person's name). Indexed both ways: find a band's members, or every band a person played in.
Discogs genre names: Blues, Brass & Military, Children's, Classical, Electronic, Folk, World, & Country, Funk / Soul,
Hip Hop, Jazz, Latin, Non-Music, Pop, Reggae, Rock, Stage & Screen. Country names as Discogs writes them: 'Argentina',
'US', 'UK', 'Germany', 'Japan', 'Brazil', 'Mexico', 'Chile', 'France'... (also regions like 'Europe', 'Worldwide').)S";
}

bool webdb_build(const WebDbInputs& in, const std::string& db_path, const std::atomic<bool>* cancel,
                 const std::function<void(const char*, int64_t, int64_t, const WebDbStats&)>& progress, WebDbStats* out,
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
  auto give_up = [&](const std::string& e) {
    sqlite3_close(db);
    std::remove(tmp.c_str());
    return fail(e);
  };
  exec("PRAGMA journal_mode = OFF");
  exec("PRAGMA synchronous = OFF");
  exec("PRAGMA page_size = 8192");
  exec("PRAGMA cache_size = -1000000");  // 1 GB: las actualizaciones por id van a lugares salteados
  bool ok = exec("CREATE TABLE artists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, dname TEXT NOT NULL, "
                 "country TEXT NOT NULL DEFAULT '', profile TEXT NOT NULL DEFAULT '')") &&
            exec("CREATE TABLE albums(id INTEGER PRIMARY KEY, title TEXT NOT NULL, year INTEGER NOT NULL, "
                 "artist TEXT NOT NULL, genres TEXT NOT NULL, styles TEXT NOT NULL, country TEXT NOT NULL DEFAULT '', "
                 "labels TEXT NOT NULL DEFAULT '', formats TEXT NOT NULL DEFAULT '')") &&
            exec("CREATE TABLE album_artists(album_id INTEGER NOT NULL, artist_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE album_genres(genre TEXT NOT NULL, album_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE album_styles(style TEXT NOT NULL, album_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE album_labels(label TEXT NOT NULL, album_id INTEGER NOT NULL)") &&
            exec("CREATE TABLE videos(yt TEXT NOT NULL, album_id INTEGER NOT NULL, title TEXT NOT NULL, "
                 "duration INTEGER NOT NULL, official INTEGER NOT NULL)") &&
            exec("CREATE TABLE artist_members(group_id INTEGER NOT NULL, member_id INTEGER NOT NULL, "
                 "member TEXT NOT NULL)") &&
            exec("BEGIN");
  if (!ok) return give_up(sqlite3_errmsg(db));

  WebDbStats st;
  std::unordered_set<int64_t> artists_seen, masters_in;
  {
    Stmt ins_artist(db, "INSERT INTO artists(id, name, dname) VALUES(?1, ?2, ?3)");
    Stmt ins_album(db, "INSERT OR IGNORE INTO albums(id, title, year, artist, genres, styles, country, labels, formats) "
                       "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
    Stmt upd_album(db, "UPDATE albums SET country = ?2, labels = ?3, formats = ?4 WHERE id = ?1");
    Stmt ins_aa(db, "INSERT INTO album_artists(album_id, artist_id) VALUES(?1, ?2)");
    Stmt ins_genre(db, "INSERT INTO album_genres(genre, album_id) VALUES(?1, ?2)");
    Stmt ins_style(db, "INSERT INTO album_styles(style, album_id) VALUES(?1, ?2)");
    Stmt ins_label(db, "INSERT INTO album_labels(label, album_id) VALUES(?1, ?2)");
    Stmt ins_video(db, "INSERT INTO videos(yt, album_id, title, duration, official) VALUES(?1, ?2, ?3, ?4, ?5)");
    Stmt upd_profile(db, "UPDATE artists SET profile = ?2 WHERE id = ?1");
    Stmt ins_member(db, "INSERT INTO artist_members(group_id, member_id, member) VALUES(?1, ?2, ?3)");

    // Lo que comparten un master y un release sin master: el disco, sus artistas, géneros y estilos.
    auto add_album = [&](int64_t id, const std::string& title, int year, const std::vector<std::string>& artists,
                         const std::vector<int64_t>& artist_ids, const std::string& credit,
                         const std::vector<std::string>& genres, const std::vector<std::string>& styles,
                         const std::string& country, const std::vector<std::string>& labels,
                         const std::vector<std::string>& formats) {
      ins_album.i64(1, id);
      ins_album.text(2, title);
      ins_album.i64(3, year);
      ins_album.text(4, !credit.empty() ? credit : discogs_base_name(artists[0]));
      ins_album.text(5, join(genres));
      ins_album.text(6, join(styles));
      ins_album.text(7, country);
      ins_album.text(8, join(labels));
      ins_album.text(9, join(formats));
      ins_album.run();
      ++st.albums;
      std::set<int64_t> mine;
      for (size_t i = 0; i < artists.size(); ++i) {
        int64_t aid = i < artist_ids.size() ? artist_ids[i] : 0;
        if (aid <= 0 || !mine.insert(aid).second) continue;
        if (artists_seen.insert(aid).second) {
          ins_artist.i64(1, aid);
          ins_artist.text(2, discogs_base_name(artists[i]));
          ins_artist.text(3, artists[i]);
          ins_artist.run();
          ++st.artists;
        }
        ins_aa.i64(1, id);
        ins_aa.i64(2, aid);
        ins_aa.run();
      }
      for (const std::string& g : std::set<std::string>(genres.begin(), genres.end())) {
        ins_genre.text(1, g);
        ins_genre.i64(2, id);
        ins_genre.run();
      }
      for (const std::string& s : std::set<std::string>(styles.begin(), styles.end())) {
        ins_style.text(1, s);
        ins_style.i64(2, id);
        ins_style.run();
      }
    };
    auto add_labels = [&](int64_t id, const std::vector<std::string>& labels) {
      for (const std::string& l : labels) {
        ins_label.text(1, l);
        ins_label.i64(2, id);
        ins_label.run();
      }
    };
    // Los repetidos (el mismo video en varias ediciones de un disco) se sacan al final, en SQL.
    auto add_videos = [&](int64_t id, const std::vector<DiscogsVideo>& videos) {
      for (const DiscogsVideo& v : videos) {
        ins_video.text(1, v.yt);
        ins_video.i64(2, id);
        ins_video.text(3, v.title);
        ins_video.i64(4, v.duration);
        ins_video.i64(5, v.official ? 1 : 0);
        ins_video.run();
      }
    };
    auto report = [&](const char* stage) {
      return [&, stage](int64_t bytes, int64_t total) {
        if (progress) progress(stage, bytes, total, st);
      };
    };

    // 1. Masters.
    auto each_master = [&](std::string_view xml) {
      ++st.masters;
      DiscogsMaster m;
      if (!discogs_parse_master(xml, m, true) || m.id <= 0) return;
      add_album(m.id, m.title, m.year, m.artists, m.artist_ids, m.credit, m.genres, m.styles, "", {}, {});
      masters_in.insert(m.id);
      add_videos(m.id, m.videos);
    };
    if (!discogs_each(in.masters, cancel, each_master, report("masters"), err, "master")) return give_up(err ? *err : "");
    if (st.albums == 0) return give_up("no <master> in " + in.masters + ": is it the masters dump?");

    // 2. Releases: la edición principal le da país, sellos y formato a su master; todas, sus videos. Las que no
    // tienen master (o su master no entró) y tienen videos son discos propios, con el id en negativo.
    if (!in.releases.empty()) {
      auto each_release = [&](std::string_view xml) {
        ++st.releases;
        DiscogsRelease r;
        if (!discogs_parse_release(xml, r) || r.id <= 0) return;
        if (r.master_id > 0 && masters_in.count(r.master_id)) {
          if (r.main) {
            upd_album.i64(1, r.master_id);
            upd_album.text(2, r.country);
            upd_album.text(3, join(r.labels));
            upd_album.text(4, join(r.formats));
            upd_album.run();
            add_labels(r.master_id, r.labels);
            ++st.main_releases;
          }
          add_videos(r.master_id, r.videos);
        } else if (!r.videos.empty()) {
          int64_t id = -r.id;
          add_album(id, r.title, r.year, r.artists, r.artist_ids, r.credit, r.genres, r.styles, r.country, r.labels,
                    r.formats);
          add_labels(id, r.labels);
          add_videos(id, r.videos);
          ++st.single_releases;
        }
      };
      if (!discogs_each(in.releases, cancel, each_release, report("releases"), err, "release"))
        return give_up(err ? *err : "");
      if (st.releases == 0) return give_up("no <release> in " + in.releases + ": is it the releases dump?");
    }

    // 3. Artists: la bio y los integrantes, solo de los artistas que entraron.
    if (!in.artists.empty()) {
      int64_t seen = 0;
      auto each_artist = [&](std::string_view xml) {
        ++seen;
        DiscogsArtist a;
        if (!discogs_parse_artist(xml, a) || !artists_seen.count(a.id)) return;
        if (!a.profile.empty()) {
          upd_profile.i64(1, a.id);
          upd_profile.text(2, cut_utf8(a.profile, kMaxProfile));
          upd_profile.run();
          ++st.profiles;
        }
        for (size_t i = 0; i < a.members.size(); ++i) {
          ins_member.i64(1, a.id);
          ins_member.i64(2, a.member_ids[i]);
          ins_member.text(3, discogs_base_name(a.members[i]));
          ins_member.run();
          ++st.members;
        }
      };
      if (!discogs_each(in.artists, cancel, each_artist, report("artists"), err, "artist"))
        return give_up(err ? *err : "");
      if (seen == 0) return give_up("no <artist> in " + in.artists + ": is it the artists dump?");
    }
  }
  if (!exec("COMMIT")) return give_up(sqlite3_errmsg(db));
  if (progress) progress("index", 0, 0, st);

  // Un video por disco: si vino en varias ediciones, queda uno (el oficial, si alguno lo es).
  ok = exec("CREATE TABLE v2(yt TEXT NOT NULL, album_id INTEGER NOT NULL, title TEXT NOT NULL, "
            "duration INTEGER NOT NULL, official INTEGER NOT NULL)") &&
       exec("INSERT INTO v2 SELECT yt, album_id, title, duration, MAX(official) FROM videos GROUP BY album_id, yt") &&
       exec("DROP TABLE videos") && exec("ALTER TABLE v2 RENAME TO videos") &&
       exec("CREATE INDEX artists_name ON artists(name COLLATE NOCASE)") &&
       exec("CREATE INDEX albums_year ON albums(year)") &&
       exec("CREATE INDEX albums_country ON albums(country)") &&
       exec("CREATE INDEX album_artists_album ON album_artists(album_id)") &&
       exec("CREATE INDEX album_artists_artist ON album_artists(artist_id)") &&
       exec("CREATE INDEX album_genres_genre ON album_genres(genre, album_id)") &&
       exec("CREATE INDEX album_genres_album ON album_genres(album_id)") &&
       exec("CREATE INDEX album_styles_style ON album_styles(style, album_id)") &&
       exec("CREATE INDEX album_styles_album ON album_styles(album_id)") &&
       exec("CREATE INDEX album_labels_label ON album_labels(label, album_id)") &&
       exec("CREATE INDEX album_labels_album ON album_labels(album_id)") &&
       exec("CREATE INDEX videos_album ON videos(album_id)") &&
       exec("CREATE INDEX videos_yt ON videos(yt)") &&
       exec("CREATE INDEX artist_members_group ON artist_members(group_id)") &&
       exec("CREATE INDEX artist_members_member ON artist_members(member_id)") &&
       // El país de cada artista: donde salieron más de sus discos.
       exec("UPDATE artists SET country = coalesce((SELECT a.country FROM album_artists aa JOIN albums a ON "
            "a.id = aa.album_id WHERE aa.artist_id = artists.id AND a.country <> '' GROUP BY a.country "
            "ORDER BY COUNT(*) DESC LIMIT 1), '')") &&
       exec("CREATE INDEX artists_country ON artists(country)") &&
       exec("ANALYZE");
  if (!ok) return give_up(sqlite3_errmsg(db));
  sqlite3_stmt* s = nullptr;
  if (sqlite3_prepare_v2(db, "SELECT COUNT(*), SUM(official) FROM videos", -1, &s, nullptr) == SQLITE_OK &&
      sqlite3_step(s) == SQLITE_ROW) {
    st.videos = sqlite3_column_int64(s, 0);
    st.official = sqlite3_column_int64(s, 1);
  }
  sqlite3_finalize(s);
  sqlite3_close(db);
  std::remove(db_path.c_str());
  if (std::rename(tmp.c_str(), db_path.c_str()) != 0) return fail("can't rename " + tmp + " to " + db_path);
  if (out) *out = st;
  return true;
}
